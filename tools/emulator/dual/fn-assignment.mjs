// E068 2.6 Fn binding. The caller has verified both block hashes and reached
// the first live-view poll. Use only the active RAM copy of the user setting.
// The guest still owns key scanning, press/release dispatch and menu entry.
const INFO = 71;
const DEFAULT = 362;
const PICTURE_MODE = 174;
const FILM_BOX = 175;
const PRM = 0x8612;
const SLOT = 0x60192114 + 8 * (PRM >>> 4);
const ADDRESS = 0x601da900;
const LIST = 0x6f330f60;
const FB_LIST = 0x6f334200;

export function applyFnAssignment({mem, profile, report, keyInput, fnAssignment}) {
  const gui = report.guiQueue;
  if (profile !== '2.6' || keyInput !== 'late' || ![PICTURE_MODE, FILM_BOX].includes(fnAssignment) ||
      gui.key !== 'fn' || !gui.liveAt || gui.switch || gui.fnAssignment) {
    throw Error('Fn assignment requires the first live poll before the E068 2.6 Fn switch');
  }
  const u32 = a => mem.ld32(a) >>> 0;
  const initial = u32(0x6f49e4c4);
  const list = u32(0x6f4a4804), bytes = mem.ld16(0x6f4a480c);
  const hasFilmBox = list === FB_LIST && bytes === 24;
  const option = list + 2 * (fnAssignment === FILM_BOX ? 10 : 9);
  const validList = hasFilmBox
    ? mem.ld16(list) === DEFAULT && mem.ld16(list + 18) === PICTURE_MODE &&
      mem.ld16(list + 20) === FILM_BOX && mem.ld16(list + 22) === 2000
    : list === LIST && bytes === 22 && fnAssignment === PICTURE_MODE &&
      mem.ld16(list) === DEFAULT && mem.ld16(list + 18) === PICTURE_MODE && mem.ld16(list + 20) === 2000;
  // The Fn key maps to Info 71. Stock 2.6 has 11 entries (174 before 2000);
  // Film Box builds extend this to 12 entries (174, 175 before 2000).
  if (u32(0x6f3e9470) !== 13 || u32(0x6f3e9474) !== INFO ||
      ![DEFAULT, PICTURE_MODE, ...(hasFilmBox ? [FILM_BOX] : [])].includes(initial) ||
      mem.ld16(0x6f4a4800) !== INFO || mem.ld16(0x6f4a480e) !== 2 || !validList) {
    throw Error('Unexpected E068 Fn assignment table');
  }
  const address = u32(SLOT + 4);
  if (u32(SLOT) !== (1 << 16 | PRM) || address !== ADDRESS)
    throw Error('Unexpected E068 Fn parameter mapping');
  const previous = mem.ld16(address);
  if (previous !== initial) throw Error('Unexpected initial E068 Fn assignment');
  // A development build can provide this default in its ROM. In that
  // case the guest must have populated the setting itself.
  if (previous !== fnAssignment) mem.st16(address, fnAssignment);
  if (mem.ld16(address) !== fnAssignment) throw Error('E068 Fn assignment readback failed');
  gui.fnAssignment = {
    instruction: gui.liveAt, info: INFO, prm: '0x8612',
    address: '0x' + address.toString(16), option: '0x' + option.toString(16),
    previous, value: fnAssignment, source:previous === fnAssignment ? 'firmware' : 'fixture',
  };
  if (previous !== fnAssignment)
    report.standIns.push(`temporary 2.6 Fn assignment in simulated RAM (Info 71, ${previous} to ${fnAssignment})`);
}
