"""
Local Darkroom Experience Server (Modular 3-Stage Datasheet Engine + Standalone Instant Film).
Thin HTTP wrapper around the modular `core` package.
"""

from __future__ import annotations

import io
import json
import os
import threading
import time
import urllib.parse
import uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any, Dict, Tuple

import numpy as np
from PIL import Image

from core.pipeline_datasheet import DATASHEET_COMBOS, INVERSION_METHODS, DatasheetEngine
from core.pipeline_instant import develop_instant_film
from core.pipeline_rgb import FILM_STOCKS, develop_rgb
from core.raw_io import load_bytes_to_linear_rec2020

APP_DIR = Path(__file__).parent
WEB_DIR = APP_DIR / "web"

LOCK = threading.Lock()
UPLOAD_CACHE: Dict[str, Dict[str, Any]] = {}
RENDER_CACHE: Dict[str, bytes] = {}
ENGINE_CACHE: Dict[str, DatasheetEngine] = {}
LUT_CACHE: Dict[Tuple[str, float, str], np.ndarray] = {}

MAX_UPLOADS = 6
MAX_RENDERS = 30


def get_datasheet_engine(combo_key: str) -> Tuple[DatasheetEngine, str]:
    key = combo_key if combo_key in DATASHEET_COMBOS else "ektar_ultra"
    combo = DATASHEET_COMBOS[key]
    with LOCK:
        eng = ENGINE_CACHE.get(key)
    if eng is None:
        eng = DatasheetEngine(combo.neg_profile, combo.print_profile)
        with LOCK:
            ENGINE_CACHE[key] = eng
    return eng, combo.halation_stock


def get_fast_lut(combo_key: str, dir_scale: float, inversion: str) -> Tuple[DatasheetEngine, np.ndarray, str]:
    key = combo_key if combo_key in DATASHEET_COMBOS else "ektar_ultra"
    inv = inversion if inversion in INVERSION_METHODS else "layer_sep"
    q_dir = round(float(dir_scale), 2)
    eng, hal_k = get_datasheet_engine(key)
    with LOCK:
        lut = LUT_CACHE.get((key, q_dir, inv))
    if lut is None:
        lut = eng.build_lut(lut_size=33, dir_scale=q_dir, inversion_method=inv)
        with LOCK:
            LUT_CACHE[(key, q_dir, inv)] = lut
            if len(LUT_CACHE) > 24:
                del LUT_CACHE[next(iter(LUT_CACHE))]
    return eng, lut, hal_k


def encode_jpeg(arr_u8: np.ndarray, quality: int = 92) -> bytes:
    buf = io.BytesIO()
    Image.fromarray(arr_u8).save(buf, format="JPEG", quality=quality)
    return buf.getvalue()


def store_render(img_bytes: bytes) -> str:
    key = uuid.uuid4().hex[:12]
    with LOCK:
        RENDER_CACHE[key] = img_bytes
        while len(RENDER_CACHE) > MAX_RENDERS:
            del RENDER_CACHE[next(iter(RENDER_CACHE))]
    return key


def run_method(
    lin: np.ndarray,
    method: str,
    stock: str,
    combo: str,
    inversion: str,
    ev: float,
    dir_scale: float,
    auto_exp: bool,
    halation: bool,
    grain: bool,
    mtf: bool,
    adjacency: bool,
    semantic: bool,
) -> np.ndarray:
    inv = inversion if inversion in INVERSION_METHODS else "layer_sep"

    if method in ("rgb", "m2"):
        return develop_rgb(
            lin,
            stock_key=stock if stock in FILM_STOCKS else "gold_200",
            exposure_ev=ev,
            auto_exposure=auto_exp,
            dir_scale=dir_scale,
            enable_halation=halation,
            enable_grain=grain,
        )

    if method in ("instant", "m3"):
        return develop_instant_film(
            lin,
            exposure_ev=ev,
            auto_exposure=auto_exp,
            use_semantic_prior=semantic,
            enable_halation=halation,
            enable_grain=grain,
        )

    if method in ("datasheet_fast", "m6_fast"):
        eng, lut, hal_k = get_fast_lut(combo, dir_scale, inv)
        return eng.develop_sandwich_fast(
            lin,
            lut=lut,
            exposure_ev=ev,
            auto_exposure=auto_exp,
            enable_mtf=mtf,
            enable_halation=halation,
            enable_grain=grain,
            hal_stock_key=hal_k,
        )

    eng, hal_k = get_datasheet_engine(combo)
    return eng.develop(
        lin,
        inversion_method=inv,
        exposure_ev=ev,
        auto_exposure=auto_exp,
        dir_scale=dir_scale,
        enable_halation=halation,
        enable_mtf=mtf,
        enable_adjacency=adjacency,
        enable_grain=grain,
        hal_stock_key=hal_k,
    )


class FilmHandler(BaseHTTPRequestHandler):
    def log_message(self, format: str, *args: Any) -> None:
        pass

    def _send_json(self, obj: Dict[str, Any], status: int = 200) -> None:
        data = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def _send_bytes(self, data: bytes, content_type: str, status: int = 200, filename: str | None = None) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        if filename:
            self.send_header("Content-Disposition", f'attachment; filename="{filename}"')
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self) -> None:
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path

        if path in ("/", "/index.html"):
            self._send_bytes((WEB_DIR / "index.html").read_bytes(), "text/html; charset=utf-8")
            return

        if path.startswith("/api/image/"):
            key = path.split("/api/image/", 1)[1].split("?")[0]
            qs = urllib.parse.parse_qs(parsed.query)
            dl_name = qs.get("download", [None])[0]
            with LOCK:
                img_bytes = RENDER_CACHE.get(key)
            if img_bytes is None:
                self._send_json({"error": "Image expired"}, 404)
                return
            self._send_bytes(img_bytes, "image/jpeg", filename=dl_name)
            return

        if path == "/api/health":
            self._send_json({"status": "ok"})
            return

        self._send_json({"error": "Not found"}, 404)

    def do_POST(self) -> None:
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length) if length > 0 else b""

        if path == "/api/upload":
            qs = urllib.parse.parse_qs(parsed.query)
            filename = urllib.parse.unquote(qs.get("filename", ["photo.jpg"])[0])
            max_edge = int(qs.get("max_edge", ["1200"])[0])
            t0 = time.time()
            try:
                lin, ref = load_bytes_to_linear_rec2020(body, filename, max_long_edge=max_edge or None)
            except Exception as e:
                self._send_json({"error": f"解码失败: {e}"}, 400)
                return

            image_id = uuid.uuid4().hex[:10]
            ref_key = store_render(encode_jpeg(ref, quality=92))
            with LOCK:
                UPLOAD_CACHE[image_id] = {"lin": lin, "ref": ref, "ref_key": ref_key, "filename": filename}
                while len(UPLOAD_CACHE) > MAX_UPLOADS:
                    del UPLOAD_CACHE[next(iter(UPLOAD_CACHE))]

            self._send_json({
                "image_id": image_id,
                "filename": filename,
                "width": int(ref.shape[1]),
                "height": int(ref.shape[0]),
                "ref_url": f"/api/image/{ref_key}",
                "decode_ms": int((time.time() - t0) * 1000),
            })
            return

        if path == "/api/render":
            try:
                req = json.loads(body.decode("utf-8"))
            except Exception:
                self._send_json({"error": "Invalid JSON"}, 400)
                return

            with LOCK:
                item = UPLOAD_CACHE.get(req.get("image_id", ""))
            if item is None:
                self._send_json({"error": "请先上传照片"}, 404)
                return

            lin = item["lin"]
            mode = req.get("mode", "single")
            kw = dict(
                stock=str(req.get("stock", "gold_200")),
                combo=str(req.get("combo", "ektar_ultra")),
                inversion=str(req.get("inversion", "layer_sep")),
                ev=float(req.get("ev", 0.0)),
                dir_scale=float(req.get("dir_scale", 1.0)),
                auto_exp=bool(req.get("auto_exposure", True)),
                halation=bool(req.get("halation", True)),
                grain=bool(req.get("grain", True)),
                mtf=bool(req.get("mtf", True)),
                adjacency=bool(req.get("adjacency", True)),
                semantic=bool(req.get("semantic", False)),
            )

            t0 = time.time()
            try:
                compute_mode = str(req.get("compute_mode", "full"))
                if mode == "compare_all":
                    ds_key = "datasheet_fast" if compute_mode == "lut_fast" else "datasheet"
                    k_rgb = store_render(encode_jpeg(run_method(lin, "rgb", **kw)))
                    k_inst = store_render(encode_jpeg(run_method(lin, "instant", **kw)))
                    k_ds = store_render(encode_jpeg(run_method(lin, ds_key, **kw)))
                    self._send_json({
                        "mode": "compare_all",
                        "elapsed_ms": int((time.time() - t0) * 1000),
                        "images": {
                            "ref": f"/api/image/{item['ref_key']}",
                            "rgb": f"/api/image/{k_rgb}",
                            "instant": f"/api/image/{k_inst}",
                            "datasheet": f"/api/image/{k_ds}",
                        },
                    })
                else:
                    method = str(req.get("method", "datasheet"))
                    eff_method = "datasheet_fast" if (method == "datasheet" and compute_mode == "lut_fast") else method
                    k = store_render(encode_jpeg(run_method(lin, eff_method, **kw), quality=94))
                    self._send_json({
                        "mode": "single",
                        "method": method,
                        "compute_mode": compute_mode,
                        "elapsed_ms": int((time.time() - t0) * 1000),
                        "url": f"/api/image/{k}",
                        "ref_url": f"/api/image/{item['ref_key']}",
                    })
            except Exception as e:
                self._send_json({"error": f"渲染失败: {e}"}, 500)
            return

        self._send_json({"error": "Not found"}, 404)


def main() -> None:
    port = int(os.environ.get("FILM_LAB_PORT", "8765"))
    t0 = time.time()
    get_fast_lut("ektar_ultra", 1.0, "layer_sep")
    print(f"Darkroom server ready in {time.time() - t0:.2f}s -> http://127.0.0.1:{port}")
    server = ThreadingHTTPServer(("127.0.0.1", port), FilmHandler)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down...")


if __name__ == "__main__":
    main()
