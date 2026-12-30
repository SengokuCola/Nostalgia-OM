# Spectra: the Nostalgia-OM / Caduceus for OM-3 web & desktop darkroom

Modified by SengokuCola for the Caduceus for OM-3 fork.

The darkroom workbench is the default Spectra page in both the desktop app and local web builds.

## Portable film and Leica X1

Open **所有胶卷 → .sfi 导入导出 · Leica X1**. One selection downloads
one `.sfi` file. Multiple selections download a ZIP of those same files.
Spectra imports both `.sfi` and earlier `.sfilm` files as editable rolls.
The package includes the recipe, its notes, label settings and baked camera
data. Check notes before sharing. The current catalog supports 23 color and
cinema negatives. Slides, instant film and nonphysical presets retain their
existing workflows. OM-3 and E-P1 still use the original card exporters.

For Leica X1 S111, put files named `SF0001.sfi` through `SF0032.sfi` in
the card's `FILM` folder. Extract a multi-roll ZIP at the card root.
Where the system directory picker is supported, **写入 SD 卡 · FILM**
accepts the card root or its FILM folder, writes the selected files and
verifies each by reading it back. Match the numbers including leading zeros.
Choose unused numbers to add rolls. Overwrite to replace and delete to remove.
The camera scans all 32 numbers and skips gaps. Leica Standard and the
resident Gold 200 are always available. A copy of the default Gold file
with the same header is hidden. Custom variants remain selectable.
The app remembers the selection locally. Check existing numbers before writing.
The ZIP contains film data only. Install compatible firmware separately.

### SFILM v1

All integers are little endian. The 512-byte header starts with `SFILM`
and three zeroes. Four u32 words at offset 8 hold version, total size,
section count and X1 payload checksum. Bytes 24–27 hold the stock ID,
artwork ID, disabled-effects flags and paper ID. A u32 at 28 stores ISO.
ASCII name, short tag and print medium start at 32, 56 and 68. Four 16-byte
descriptors at 128 give the FourCC, offset, length and CRC32 of each section.
Sections are X1P7 (249344 bytes), APHF (226304), OM4H (20416) and JSON
(`{schema: "spectra.sfilm/1", look}` in UTF-8). Each has zero padding to
512 bytes. Word 127 checks the preceding header bytes. The word checksum
starts at 2166136261 and iterates `(h XOR word) * 16777619` modulo 2^32.
The X1 reads only the header and X1P7. Spectra validates all four sections
and regenerates them on export from the recipe.

S111 uses absolute paths under `/FILM`. It ignores loose files at the root,
the old `SFLIST.BIN` and copies under DCIM. Move earlier numbered files
into `FILM` to reuse them.
X1 uses the P107 stock templates with print medium, grain and halation
switches and in-camera WB. Other edits remain in the portable recipe.
Adding a new base emulsion requires a matching template and compatible
firmware. Adding another variant of an existing emulsion needs only its `.sfi` file.

### OM-3 RAW 预览

点击「导入图片 / ORF」选择标准单张 Bayer ORF。工作台通过本机 Web Worker 中的 LibRaw 解包感光阵列。它读取有效画幅、方向、逐通道黑白电平、拍摄白平衡、机内固定色温标定和嵌入色彩矩阵。固定色温在文件提供的标定点之间按倒色温插值，超出范围取端点，缺少标定时沿用拍摄白平衡。快门、光圈与 ISO 描述拍摄条件，显影曝光由 RAW 滑杆控制。

「原图」显示拍摄白平衡下的无胶片显影，曝光初始为 0 EV。调节 RAW 曝光会同时更新原图和胶片视图。在原图视图点「保存预览 PNG」可导出当前曝光下的无胶片画面。

对于可识别的机内鲜艳、自然、柔和及人像模式，工作台会读取同一 ORF 内嵌的机内 JPEG，用两幅图的亮度分布估计一条共同作用于红绿蓝的基础影调曲线。图像本身仍从感光点显影。带有已识别的机内胶卷、艺术效果、缺少合适预览或明暗层次不足的照片使用标准 RAW 影调。机内的局部处理、镜头校正和精细颜色仍可能与工作台有差异。

胶片视图在浮点数据上应用胶卷白平衡、混色和曝光，压缩高光并映射基础影调后再应用胶卷曲线、分色及质感。显影器在缩图前逐个检查 Bayer 单元里的红、蓝和两个绿色感光点。单个颜色通道饱和时，从附近仍有读数的样本估计色比。两个以上颜色通道接近饱和时，逐渐按拍摄光源的白平衡估算缺失颜色，同时保留未饱和感光点测得的亮度变化。完全饱和的反光中心只能估算颜色，原始细节已经丢失。

在 ORF 上选中 Gold 200，曝光旁的「Gold 200 · 日光实验版」可切换普通版与实验版。实验版另从浮点 RAW 预测底片的透光程度，用固定的转正方式得到颜色，再与普通 Gold 有限混合。参数来自一卷 Gold 200 的三个日光场景；两个以上原始颜色通道接近饱和时，逐渐减小实验版在该处的影响。该选项用于网页预览和保存预览 PNG。

ORF 保存在本机图库。打开已导入的照片会用原始 ORF 重新显影并更新旧缩略图。「移除当前照片」可删除图库中的副本。预览合并 Bayer 单元，长边最多 2048 像素，支持保存当前画幅的 PNG。全尺寸 16 位导出见[本地显影工具](../tools/raw_film/README.md)。

A static web app for making, previewing and sharing the films of
[Caduceus for OM-3](https://github.com/androidfanman/caduceus-om3) (the creative profiles the camera lists as FILM
1–20). Everything runs locally: there is no backend, and no photo or look is ever uploaded.

It started as the Caduceus Control Panel of [Caduceus for the E-P7](https://github.com/cakelesscoder/caduceus-ep7)
by cakelesscoder (Apache-2.0), which also gave it its tone model, preview and starter looks. Since 2026-11-09 it is
OM-3 only: the E-P7 side (its packs, `EP7MOD/LOOKS.BIN`, look codes and export targets) was removed. Use
cakelesscoder's own tool for the E-P7.

- **The list**: FILM 1–20 in camera order (positions in a bank of 4 × 5, `src/om3.ts`). Drag, ↑ ↓ or Alt+↑/↓ move a
  film; × empties a place. An empty place offers a blank look, a film sim, a library look or a pasted link.
- **Editor**: Hue / Lightness / Saturation ±5 per colour, Tone (Highlights / Shadows / Midtones ±7, Blacks / Whites
  ±5), the camera's Contrast, Sharpness and Shading, a WB shift (±5), split toning (v0.26, `src/split.ts`) and the
  Extras: Noise Filter, Glow / Clarity, lens vignette correction and Grain. Names are up to 15 characters.
- **Roll library and film boxes**: the left shelf holds reusable rolls and their labels. The top bar selects a box
  of up to 20 rolls for the camera. A box preset keeps its own slot order and shares its rolls with the library.
  Edits to a roll appear in every box using it. Saved lists migrate to `caduceus.om3.cabinet.v1` when opened.
- **Film sims**: our own film looks (`src/data/om3films.json`, made by `scripts/films.py` from hand-written recipes),
  the 20 defaults first.
- **Preview**: turns hue the OM-3 way (+ toward the clockwise neighbour) and includes Contrast, Sharpness, Shading,
  split toning and the grain (`research/grain/model.py`). Drag the line on the photo to compare before and after.
- **Open**: the card's `OM3MOD/LOOKS.BIN` (to keep looks made on the camera) or a looks file (`*.om3.json`).
- **Export**: `LOOKS.BIN` + `NAMES.BIN` (the names as pictures in the camera's label style) straight to the card
  (Chrome / Edge), as a card zip, or singly; a looks file; RapidRAW presets. "Firmware on the camera" picks the file
  layout (v0.26 adds split toning at record +53..+56).
- **Share**: a link to all films (`ob1_…`) or one (`op1_…`): base64url of the deflated JSON, in the URL fragment
  (never sent to the server). Opening such a link imports it.
- **Look format** (2026-11-09): every look in a link or a looks file starts with `"schema": "caduceus-om3-look/1"` and
  `"min_fw"` (the oldest Caduceus firmware that carries all its settings, e.g. `"0.26"` for split toning, `"0.26.1"`
  for a WB shift past ±5; the bank / file gets the newest of its looks'). `min_fw` is worked out from the settings when
  written and ignored when read (worked out again), so a hand-edited value can't mislead. Looks without the fields
  (older links and files) read as format 1. The number goes up only if a setting's meaning changes; a new setting is
  a new field, read as off / 0 from older looks. A higher format is refused with "reload the page to update".

| File | What |
|---|---|
| `src/main.ts`, `src/style.css` | UI |
| `src/om3.ts` | The bank, `LOOKS.BIN` read / write, converting looks, checks |
| `src/om3names.ts` | `NAMES.BIN` |
| `src/om3films.ts` | Film sims |
| `src/split.ts` | Split toning (same table as the firmware) |
| `src/pack.ts` | The look model and parsing |
| `src/preview.ts`, `src/tone.ts` | Approximate preview and its tone LUT |
| `src/reset.ts` | Reset a look to its library or film values |
| `src/rapidraw.ts`, `src/zip.ts`, `src/format.ts` | RapidRAW presets, zip, CRC-32 |
| `tests/` | `om3.test.ts` checks `LOOKS.BIN` byte for byte against `card/mkprofiles.py` of this repo |
| `public/samples/raw/` | Bundled OM-3 `.ORF` RAW demo samples and preview thumbnails |

## Run it locally

Node 20+:

```bash
cd spectra
npm ci
npm run dev        # http://localhost:5173
npm test
VITE_DEFAULT_CAMERA=om3 npx vite build   # static site in dist/
```

Before publishing Spectra, sync
`public/LICENSE` and `public/NOTICE` from the repository root. Vite includes these files in the static
build alongside the existing font licences and sample-photo credits.

## 选择印相材料

在物理暗房的「阶段三 · 印相」中，彩色负片和电影负片可以选择 6 种彩色相纸或 3 种电影正片。标有「默认」的选项恢复原配。切换印相材料只改变印相光谱和曲线，保留当前乳剂、曝光、颗粒和辉光设置。更换乳剂时按新卷的默认材料开始。要并排保留两种搭配，可以用「另存为新卷」。反转片和一次成像沿用各自的成像方式。

<a id="spectra-reference"></a>

## 供独立相机项目生成参考图

Spectra 维护一份 [物理胶片引擎](src/physical/engine.ts) 和 [离线参考图生成器](scripts/physical-reference.ts)。相机项目管理画幅、胶卷顺序和自己的照片。Leica X1 通过这个命令行接口使用 Spectra Real。网页和桌面端的机型、固件安装和写卡入口保持不变。构建 Spectra 应用无需检出任何相机项目。

在 `spectra/` 安装过依赖后，可从这里为外部项目构建独立的 Node 工具。路径可含空格。

~~~sh
npm run build:reference -- /path/to/camera.json /path/to/project/build/reference.cjs
~~~

配置为 JSON，包含整数 `width`、`height` 和按卷号排列的 `stocks`。每个元素都是 [物理胶卷 ID](src/physical/types.ts)，需同时有负片和相纸数据。卷号从 1 开始。X1 在自己的仓库提供配置和构建脚本。

可选的 `papers` 数组与 `stocks` 一一对应。省略数组或填入 `null` 会使用各卷默认材料。下面两档用同一款 Gold 200 乳剂，第一档默认 Ultra Endura，第二档换用 Portra Endura。可用 ID 见 [PHYSICAL_PAPERS](src/physical/types.ts)。

~~~json
{
  "width": 4272, "height": 2856,
  "stocks": ["gold_ultra", "gold_ultra"],
  "papers": [null, "kodak_portra_endura"]
}
~~~

在相机项目根目录运行 `node build/reference.cjs tables` 生成 `ref/tableN.json`、`ref/tableN-spectra.json` 和 `ref/tableN.f32`。运行 `node build/reference.cjs 1977 3 real` 可读取 `raw/1977/` 下的线性 RGB16 小端文件 `camera16.bin` 及 `source.json`，将 RGB 和元数据写入 `ref/`。元数据输入包含 `camera16` 和 `dng` 的 SHA-256、`WB` 增益以及按行排列的 3 × 3 `matrix`。用 `clean` 替换 `real` 可关闭颗粒。运行会更新同名参考文件，比较不同版本时请使用独立输出目录。生成的工具可离线运行，更新引擎或胶卷配置后需重新构建。

## Portable desktop apps

Prepare the [verified OM-3 payload](../releases/README.md#fork-release-builds) before packaging. Both builds require src-tauri/target/om3.zip and the matching E-P1 patch. Run npm ci from spectra/ on each host.

- Windows x64 uses WebView2, Rust MSVC, Visual Studio C++ Build Tools and the Windows SDK. Run npm run package:win and collect src-tauri/target/release/spectra.exe.
- On macOS with Xcode and Rust, run the following to produce a single ZIP for Intel and Apple silicon. The app uses ad hoc signing and has no Apple notarization.

~~~sh
rustup target add aarch64-apple-darwin x86_64-apple-darwin
npm run package:mac
bash scripts/archive-mac.sh "$PWD/Spectra-v0.9.0-macOS-Universal.zip"
~~~

To run a development window with Vite, use `npx tauri dev`.

On first launch, Spectra copies the previous desktop library and its storage
settings if the new library is empty. The original files remain in place.
The browser edition reuses existing directory permissions and gallery references
on the same origin. Browsers may ask you to grant access again.

## Self-host on a NAS (Docker)

The image is a two-stage build: Node builds the site, then plain `nginx:alpine` serves it on port **8080** as the
unprivileged `nginx` user. The same files are served at `/` and at `/caduceus/`. A health check is at `/healthz`.

```bash
cd spectra
docker compose up -d --build          # or: docker build -t spectra . && docker run -d -p 8080:8080 spectra
curl -fsS http://localhost:8080/healthz
```

`docker-compose.yml` runs the container read-only, with a tmpfs `/tmp`, all capabilities dropped and
`no-new-privileges`.

### Behind a tunnel at your own domain (e.g. Cloudflare Tunnel)

You don't need to open any port on the NAS:

1. In Cloudflare Zero Trust → Networks → Tunnels, create a tunnel and copy its token.
2. Add a public hostname for it. For the app on its own subdomain: `spectra.example.com` → `http://spectra:8080`.
   For a sub-path: hostname `example.com`, path `caduceus*` → `http://spectra:8080`. The tunnel forwards
   `/caduceus/...` unchanged and the container serves the app there, so no rewrite is needed.
3. Uncomment the `cloudflared` service in `docker-compose.yml`, put `TUNNEL_TOKEN=...` in a `.env` file next to it,
   then run `docker compose up -d`. You can then remove the `ports:` mapping if only the tunnel should reach the app.

Any other reverse proxy (Caddy, Traefik, nginx, Tailscale Funnel) works the same way. Proxy to port 8080, and either
keep the `/caduceus/` prefix or strip it: both paths serve the app. The build uses relative URLs, so it also works
under any other sub-path if you serve `dist/` yourself. Share links are made from the page's own address
(`https://example.com/caduceus/#...`).

## Limits of the preview

The sample gallery and imported JPEGs start from display-encoded pixels. Imported standard Bayer ORFs with compatible sensor and calibration data use the sensor
data and camera calibration described above. Both previews approximate the camera's film rendering. The grain is drawn a
little stronger than the full-size grain would look when scaled down, so you can still see it. Vignette and Art
Effects are not previewed. The tone is applied to luminance only, as a display-domain LUT after the base curve:
each display value goes through the camera's contrast-0 LUT -> the same LUT with the look's tone, which is a
bit-exact port of the firmware model from Caduceus for the E-P7 (`tools/ep7_tone_model.py` for H/S/M, `tools/ep7_tone.py` for Blacks/Whites;
`npm run gen-library` copies its data to `src/data/tone_hsm.json`).
