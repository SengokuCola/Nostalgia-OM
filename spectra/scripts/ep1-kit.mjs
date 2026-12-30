// Generate a self-contained E-P1 patcher from the very same component used in Spectra.
import {build} from 'esbuild';
import {readFile,writeFile,mkdir,copyFile} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';
import {join,resolve} from 'node:path';

const [version, output] = process.argv.slice(2);
const root = fileURLToPath(new URL('../',import.meta.url));
const patch = JSON.parse(await readFile(join(root,'src/data/ep1-patch.json'),'utf8'));
if (!output || !/^v\d+\.\d+\.\d+$/.test(version) || patch.model !== 'E068' || patch.version !== version)
  throw Error('Rebuild the E068 release patch for this tag first');
const dir = resolve(output,'Nostalgia-EP1-'+version+'-Alpha');
await mkdir(dir,{recursive:true});
const {outputFiles} = await build({
  stdin:{contents:"import {mountEp1} from './src/ep1-installer'; mountEp1(document.querySelector('main'),()=>{});",resolveDir:root},
  bundle:true,write:false,format:'iife',target:'es2022',loader:{'.txt':'text'},minify:true
});
const css = await readFile(join(root,'src/ep1.css'),'utf8');
await writeFile(join(dir,'E-P1.html'),`<!DOCTYPE html><html lang="zh-CN"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'">
<title>Nostalgia E-P1 ${version} Alpha</title><style>body{background:#191b19;margin:5vw}
.ep1-kit{display:grid;gap:18px}${css}</style><main></main><script>${outputFiles[0].text}</script></html>`);
for (const file of ['../LICENSE','../NOTICE','src/EP1-MIT.txt','../firmware/src/ep1/OFL.txt'])
  await copyFile(join(root,file),join(dir,file.split('/').pop()));
await writeFile(join(dir,'README.txt'),`Nostalgia-OM ${version} · Olympus PEN E-P1 (E068) · Alpha
解压后双击 E-P1.html，用现代浏览器打开，选择原厂 1.4 或 pen-ep-mods BODY 2.6。
本工具仅在本机生成刷机包，不包含原厂镜像。请勿把本工具 ZIP 当作 OM-3 套件。
胶卷制作请在 Spectra 选择 E-P1。读卡、拍摄、保存及关机记忆仍待真机确认。
https://github.com/SengokuCola/Nostalgia-OM/blob/${version}/docs/EP1.md
E0689999.BIN SHA-256  ${patch.result}
`);
