import patch from './data/ep1-patch.json';
import { applyEp1 } from './ep1-engine.mjs';
import { makeZip } from './zip';
import mit from './EP1-MIT.txt?raw';
import ofl from '../../firmware/src/ep1/OFL.txt?raw';

export function mountEp1(root: HTMLElement, busy: (pending: boolean) => void, save?: (bytes: Uint8Array) => Promise<string | null>) {
  root.className = 'fw-inst-container ep1-kit';
  root.innerHTML = `
    <header class="fw-page-head"><h2>Olympus PEN E-P1 · E068</h2>
      <p class="fw-inst-sub">Nostalgia-OM ${patch.version} · Alpha · 基于 pen-ep-mods BODY 2.6</p></header>
    <div class="fw-web-notice">仅限 E-P1。此版的读卡、拍摄、保存与关机记忆仍待真机验证。非官方固件有导致机身无法启动的风险。</div>
    <section class="ep1-step"><h3>1　选择本机固件</h3>
      <p>使用 E-P1 原厂 1.4 或未修改的 pen-ep-mods BODY 2.6 BIN 文件。全程在本机处理，无需上传。</p>
      <input type="file" accept=".bin" aria-label="选择 E-P1 固件">
      <button class="fw-btn primary" type="button" disabled>生成 E-P1 刷机包</button>
      <p role="status" aria-live="polite"></p>
    </section>
    <section class="ep1-step"><h3>2　准备 SD 卡</h3>
      <p>校验通过后，解压生成的 ZIP，合并到卡根目录。确认升级文件为 <code>DCOLYMP/E0689999.BIN</code>。请使用 E-P1 专用升级卡，勿与 OM-3 的 E147 文件混放。</p>
      <p>在 Spectra 胶片暗房选择 E-P1，导出 OM3MOD 胶卷。把 Fn 分配给「影像模式」，重新开机后按 Fn 浏览，按 OK 装卷。</p>
      <a href="https://github.com/SengokuCola/Nostalgia-OM/blob/main/docs/EP1.md" target="_blank" rel="noopener">E-P1 使用指南 ↗</a>
    </section>
    <details><summary>校验值与开源许可</summary><pre></pre></details>`;
  root.querySelector('pre')!.textContent = 'SHA-256\n原厂 1.4  ' + patch.stock + '\nBODY 2.6  ' + patch.base +
    '\nE068 成品  ' + patch.result + '\n\n' + mit + '\n' + ofl;
  const input = root.querySelector('input')!;
  const button = root.querySelector('button')!;
  const status = root.querySelector<HTMLElement>('[role=status]')!;
  input.onchange = () => {
    status.textContent = '';
    button.disabled = !input.files?.length;
  };
  button.onclick = async () => {
    const file = input.files?.[0];
    if (!file) return;
    busy(true);
    input.disabled = button.disabled = true;
    try {
      if (file.size !== patch.size) throw Error('文件大小不符。请选择 E-P1 1.4 或 BODY 2.6 的 BIN 文件。');
      status.textContent = '正在校验底版和生成的固件…';
      const bin = await applyEp1(new Uint8Array(await file.arrayBuffer()),patch);
      const bytes = makeZip([{name:'DCOLYMP/E0689999.BIN',data:bin}]);
      if (save) {
        const path = await save(bytes);
        status.textContent = path ? '校验通过，已保存到 ' + path : '已取消保存';
        return;
      }
      const link = document.createElement('a');
      link.href = URL.createObjectURL(new Blob([bytes as BlobPart],{type:'application/zip'}));
      link.download = 'Nostalgia-EP1-' + patch.version + '-Alpha-SD.zip';
      root.appendChild(link);
      link.click();
      link.remove();
      setTimeout(() => URL.revokeObjectURL(link.href),30000);
      status.textContent = '成品 SHA-256 校验通过。请在下载目录中查看 ' + link.download;
    } catch (e) {
      status.textContent = e instanceof Error ? e.message : String(e);
    } finally {
      input.disabled = button.disabled = false;
      busy(false);
    }
  };
}
