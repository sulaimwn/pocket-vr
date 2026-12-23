// Replaces exact text in files of this project; each piece must occur once.
import fs from 'node:fs'; export const root = new URL('..', import.meta.url);
export function patch(file, edits) { const p = new URL(file, root); let s = fs.readFileSync(p, 'utf8').replaceAll('\r\n', '\n');
  for (const [a, b] of edits) { const n = s.split(a).length - 1; if (n !== 1) throw Error(`${n} matches in ${file}: ${a.slice(0, 80)}`); s = s.replace(a, () => b); } fs.writeFileSync(p, s); console.log('patched', file); }
