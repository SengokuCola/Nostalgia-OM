// SPDX-License-Identifier: Apache-2.0
// Generate card/standard/ from LookLab's current default 20-roll bank:
//   - LOOKS.BIN (1,632 B, physical darkroom slots neutralized so TruePic X never double-applies ISP grades)
//   - CURVES.BIN (432 B, CRC-bound to LOOKS.BIN)
//   - PHYS.BIN (1,312 B, CRC-bound to LOOKS.BIN, Pxx.PHF, and Pxx.Y33)
//   - P{jj}.PHF (v2 226,304 B A53 81-band physical film packs)
//   - P{jj}.Y33 (20,416 B hardware-ISP bundles)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import libraryJson from '../src/data/library.json';
import { parsePack } from '../src/pack';
import { fromLibrary } from '../src/reset';
import { blankProfile, defaultBank, profilesBin, type Bank } from '../src/om3';
import { curvesBin } from '../src/curvesbin';
import { isPhysicalActive } from '../src/physical/types';
import { buildPhysicalCardFiles } from '../src/physical/physbin';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(here, '..', '..');
const outDir = path.join(repoRoot, 'card', 'standard');

const library = parsePack(libraryJson);
const bank = defaultBank(library, fromLibrary);

const cardBank: Bank = bank.map((row) =>
  row.map((look) => {
    if (!look) return null;
    if (isPhysicalActive(look)) {
      const neutral = blankProfile(look.name);
      if (look.boxLabel) neutral.boxLabel = look.boxLabel;
      if (look.notes) neutral.notes = look.notes;
      return neutral;
    }
    return { ...look };
  }),
);

// Use 1,632 B LOOKS.BIN without OM3L tail so the firmware uses its built-in high-res Film Box art
// for all 20 standard rolls (OM3L pixel rasterization requires a browser Canvas).
const looks = profilesBin(cardBank, 28, false);
const curves = curvesBin(looks, cardBank);
const physFiles = buildPhysicalCardFiles(looks, bank);

fs.mkdirSync(outDir, { recursive: true });
for (const entry of fs.readdirSync(outDir)) {
  if (/^(LOOKS|CURVES|PHYS)\.BIN$|^P\d{2}\.(PHF|Y33)$/i.test(entry)) {
    fs.unlinkSync(path.join(outDir, entry));
  }
}

const outputs = [
  { name: 'LOOKS.BIN', data: looks },
  { name: 'CURVES.BIN', data: curves },
  ...physFiles,
];

for (const file of outputs) {
  fs.writeFileSync(path.join(outDir, file.name), file.data);
}

const phfCount = physFiles.filter((f) => f.name.endsWith('.PHF')).length;
const totalBytes = outputs.reduce((sum, f) => sum + f.data.length, 0);
console.log(
  `Generated ${outputs.length} standard LookLab card files (${phfCount} physical rolls, ${(totalBytes / (1024 * 1024)).toFixed(2)} MiB) in ${outDir}`,
);
