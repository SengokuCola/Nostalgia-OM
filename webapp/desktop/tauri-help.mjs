import { readFile, writeFile } from 'node:fs/promises';
import { desktopHelp } from './help.mjs';

const index = new URL('../dist-tauri/index.html', import.meta.url);
const page = await readFile(index, 'utf8');
const links = /<nav class="reference-links"[\s\S]*?<\/nav>/;
if (!links.test(page)) throw new Error('Offline help navigation is missing.');
const help = await desktopHelp();
// Allow Tauri v2 binary IPC custom protocol (`http://ipc.localhost`) and blob/data WASM loads in desktop WebView2.
const withCsp = page.replace(
  /connect-src 'self'/,
  "connect-src 'self' ipc: http://ipc.localhost https://ipc.localhost blob: data:",
);
if (withCsp === page) throw new Error('CSP connect-src directive is missing.');
await writeFile(index, withCsp.replace(links, nav => nav + help));
