// Renders page B ("Fieldwork") offline with its own Field() renderer, for comparison.
//   node fieldwork_render.js <page.html> <scene 0-3> <seconds> <out.raw>
const fs = require('fs');
const html = fs.readFileSync(process.argv[2], 'utf8');
const a = html.indexOf('function Field('), b = html.indexOf('const $=q=>');
const Field = new Function(html.slice(a, b) + '\nreturn Field;')();
const scene = +process.argv[3], secs = +process.argv[4];
const render = Field(scene, 83172), params = [.68, .7, .84, .72];
const out = new Float32Array(44100 * secs * 2);
const l = new Float32Array(4096), r = new Float32Array(4096);
for (let pos = 0; pos < 44100 * secs; pos += 4096) {
  render(l, r, params);
  for (let j = 0; j < 4096 && pos + j < 44100 * secs; j++) { out[2 * (pos + j)] = l[j]; out[2 * (pos + j) + 1] = r[j]; }
}
fs.writeFileSync(process.argv[5], Buffer.from(out.buffer));
