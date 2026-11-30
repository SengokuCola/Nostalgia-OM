import { LibRaw } from '@colorhythm/libraw-wasm';
import wasmUrl from '@colorhythm/libraw-wasm/libraw.wasm?url&inline';
import { decodeOrf } from './raw-decode';
import { omProcessing } from './raw';
import { embeddedCameraTone } from './camera-tone';

// Embed the WASM bytes so the standalone Windows edition works offline on file://.
self.onmessage = async ({ data }: MessageEvent<File>) => {
  try {
    const binary = atob(wasmUrl.slice(wasmUrl.indexOf(',') + 1));
    await LibRaw.initialize(Uint8Array.from(binary, c => c.charCodeAt(0)).buffer);
    const decoder = new LibRaw();
    try {
      await decoder.waitUntilReady();
      const bytes = await data.arrayBuffer(), processing = omProcessing(bytes);
      const raw = decodeOrf(decoder, bytes, 2048, processing);
      if (processing.referenceMode) {
        raw.cameraTone = await embeddedCameraTone(decoder, raw);
        if (raw.cameraTone) raw.cameraToneMode = processing.referenceMode;
      }
      self.postMessage({ raw }, { transfer: raw.highlightLoss ? [raw.cameraRgb.buffer, raw.highlightLoss.buffer] : [raw.cameraRgb.buffer] });
    } finally { decoder.dispose(); }
  } catch (e) {
    self.postMessage({ error: e instanceof Error ? e.message : String(e) });
  }
};
