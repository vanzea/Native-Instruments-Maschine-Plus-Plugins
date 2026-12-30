// Renders kicks with the renderKick() function taken straight from the HTML page, for comparison with
// the C++ port (src/test_dreun.cpp), and checks that the port's parameter table equals the page's.
//   node dreun_reference.js <page.html> <out folder> <number of random patches> <sample rate>
// Writes cases.txt (one line per kick: velocity, note, then all parameter values) and ref.f32.
const fs = require('fs'), path = require('path');
const html = fs.readFileSync(process.argv[2], 'utf8'), out = process.argv[3], count = +process.argv[4], SR = +process.argv[5];
const a = html.indexOf('<script id="dsp">') + 17, b = html.indexOf('</script>', a);
const m = new Function(html.slice(a, b) + '\nreturn {renderKick, SECTIONS, DEFS, PRESETS, fromNorm};')();
const ids = []; m.SECTIONS.forEach(s => s.params.forEach(p => { if (p.id !== 'meas_on' && !p.id.startsWith('res_')) ids.push(p.id); }));
let seed = 12345; const rnd = () => (seed = (seed * 1103515245 + 12345) % 2147483648) / 2147483648;
const cases = [];
const base = () => { const P = {}; Object.keys(m.DEFS).forEach(k => P[k] = m.DEFS[k].def); return P; };
Object.keys(m.PRESETS).forEach(n => cases.push([n, Object.assign(base(), m.PRESETS[n]), 1, 60]));
for (let c = 0; c < count; c++) {
  const P = base(), share = [0.15, 0.4, 1][c % 3];     // few, many or all knobs moved
  ids.forEach(id => { if (rnd() > share) return; const p = m.DEFS[id];
    P[id] = p.type === 'slider' ? m.fromNorm(p, rnd()) : Math.floor(rnd() * (p.options ? p.options.length : 2)); });
  cases.push(['random ' + c, P, Math.max(1, Math.round(rnd() * 127)) / 127, 24 + Math.floor(rnd() * 73)]);
}
fs.writeFileSync(path.join(out, 'params.txt'), ids.map(id => { const p = m.DEFS[id]; return [id, p.type === 'slider' ? p.min : 0, p.type === 'slider' ? p.max : (p.options ? p.options.length : 2) - 1, p.def, p.type === 'slider' ? p.skew : 1, p.type === 'slider' ? 0 : (p.options ? p.options.length : 2)].join(' '); }).join('\n') + '\n');
const fd = fs.openSync(path.join(out, 'ref.f32'), 'w'), lines = [];
cases.forEach(([name, P, v, note]) => { P.note = note; const r = m.renderKick(P, v, SR, {}).data;
  fs.writeSync(fd, Buffer.from(r.buffer, r.byteOffset, r.byteLength));
  lines.push([name.replace(/ /g, '_'), r.length, v, note].concat(ids.map(id => P[id])).join(' ')); });
fs.writeFileSync(path.join(out, 'cases.txt'), ids.length + ' ' + cases.length + '\n' + lines.join('\n') + '\n');
console.log(ids.length + ' parameters, ' + cases.length + ' kicks');
