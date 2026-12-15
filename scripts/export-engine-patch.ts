// Writes a factory preset as engine JSON for the Qt prototype: the EnginePatch the engine plays, plus `layout`
// (module id, type, label, colour, position, size, jacks). Usage: npx vite-node scripts/export-engine-patch.ts [genre] [out.json]
import { writeFileSync } from 'node:fs';
import { patchView } from '../src/logic/view';
import { factoryPatch } from '../src/state/actions';

const genre = process.argv[2] ?? 'detroit';
const out = process.argv[3] ?? `native/qt-proto/data/${genre}.json`;
const p = factoryPatch(genre);
writeFileSync(out, JSON.stringify(patchView(p)));
console.log(`wrote ${out}: ${p.modules.length} modules, ${p.cables.length} cables`);
