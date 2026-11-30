import binding from '../node_modules/@colorhythm/libraw-wasm/LICENSE?raw';
import copyright from '../node_modules/@colorhythm/libraw-wasm/LibRaw/COPYRIGHT?raw';
import cddl from '../node_modules/@colorhythm/libraw-wasm/LibRaw/LICENSE.CDDL?raw';
import cstruct from '../node_modules/typed-cstruct/LICENSE?raw';

export const licences = [
  '@colorhythm/libraw-wasm 1.1.1\nhttps://github.com/colorhythm/libraw-wasm/tree/9b0f59a5e0f6d3d12a8f6fa594015ef4f30a6e95', binding,
  'typed-cstruct\nhttps://github.com/ssssota/typed-cstruct', cstruct,
  'LibRaw 0.22.1 (CDDL 1.0)\nhttps://github.com/LibRaw/LibRaw/tree/0.22.1', copyright, cddl,
].join('\n\n');
