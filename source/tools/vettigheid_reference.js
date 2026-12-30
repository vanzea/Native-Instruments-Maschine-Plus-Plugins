// Runs the generate() function taken straight from the HTML page and prints the pattern in the
// format of the page's "Copy pattern" button, for comparison with the C++ port.
//   node vettigheid_reference.js <page.html> <seed> <density> <sync> <lock> <vary> <fill>
const fs = require('fs');
const html = fs.readFileSync(process.argv[2], 'utf8');
const a = html.indexOf('var VOICES='), b = html.indexOf('/* ---------- synthesis');
const code = html.slice(a, b) + '\nreturn {generate: generate, VOICES: VOICES};';
const m = new Function(code)();
const P = {seed: +process.argv[3], density: +process.argv[4], sync: +process.argv[5], lock: +process.argv[6], vary: +process.argv[7], fill: +process.argv[8]};
const G = m.generate(P);
m.VOICES.forEach(function (v) {
  let l = (v + '      ').slice(0, 6) + '|';
  for (let s = 0; s < 64; s++) { const x = G.pat[v][s]; l += x ? String(Math.max(1, Math.min(9, Math.round(x * 9)))) : '.'; if (s % 16 === 15) l += '|'; }
  console.log(l);
});
if (process.argv[9] === 'full') console.log(JSON.stringify({pat: G.pat, aux: G.aux}));
