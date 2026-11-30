import RawWorker from './raw-worker?worker&inline';
import type { RawPreview } from './raw';

export function openOrf(file: File): Promise<RawPreview> {
  return new Promise((resolve, reject) => {
    const worker = new RawWorker();
    worker.onmessage = ({ data }) => {
      worker.terminate();
      if (data.error) reject(new Error(data.error));
      else resolve(data.raw);
    };
    worker.onerror = e => { worker.terminate(); reject(new Error(e.message || 'RAW 解码失败')); };
    worker.postMessage(file);
  });
}
