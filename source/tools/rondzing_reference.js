// Plays every preset and a number of random settings with the engine taken straight from the HTML
// page, for comparison with the C++ port (src/test_rondzing.cpp).
//   node rondzing_reference.js <page.html> <out folder> <random settings> <sample rate> [same_math.wasm]
// Bow and tank magnify the smallest rounding difference, and browsers round sin, exp and so on a
// little differently from C libraries. With same_math.wasm the page uses the C library's functions:
//   python3 -m ziglang c++ -target wasm32-wasi -O2 -mexec-model=reactor -o same_math.wasm same_math.cpp
//   python3 -m ziglang c++ -target x86_64-linux-musl -O2 -std=c++17 -o test_rondzing_musl test_rondzing.cpp
// (add -fno-builtin to both: otherwise pow(2, x) becomes exp2(x) in one of them)
// Note on Filter: the page uses its output filter up to 7 samples before it is first tuned, which gives
// NaN and a gap of a few samples. The port does not copy that; here the page's filter gets start values.
// Then test_rondzing_musl must find every sample equal.
const fs = require('fs'), h = fs.readFileSync(process.argv[2], 'utf8'), out = process.argv[3], N = +process.argv[4], SR = +process.argv[5];
const cut = (a, b) => { const i = h.indexOf(a); return h.slice(i, h.indexOf(b, i)); };
const eng = h.slice(h.indexOf('<script id="eng">') + 17, h.indexOf('</script>', h.indexOf('<script id="eng">')));
const m = new Function(eng + cut('const pc = v', 'const S = [') + h.slice(h.search(/const PRESETS ?=/), h.indexOf("$('panel').innerHTML")) + '; const val = (k, x) => { const [, a, b, st, s] = P[k]; return Math.min(b, Math.max(a, a + Math.round((b - a) * Math.pow(x, 1 / s) / st) * st)); }; return { Engine, DEFAULTS, P, PRESETS, val };')();
if (process.argv[6]) { const x = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[6])), { wasi_snapshot_preview1: { fd_close: () => 0, fd_seek: () => 0, fd_write: () => 0, proc_exit: () => 0 } }).exports; if (x._initialize) x._initialize(); for (const k of ['sin', 'cos', 'tan', 'exp', 'tanh', 'pow']) Math[k] = x['m_' + k]; }
const ids = ['mode', 'force', 'decay', 'tone', 'node', 'body', 'pitch', 'stiff', 'ring', 'drop', 'mix', 'tension', 'feedback', 'organic', 'contact', 'grit', 'chamber', 'size', 'filter', 'output', 'mono', 'track'];
let s = 777; const R = () => (s = (s * 1103515245 + 12345) % 2147483648) / 2147483648;
const list = { mode: 4, body: 2, mono: 2, track: 2 }, cases = m.PRESETS.map(p => [p[0].replace(/ /g, '_'), { ...m.DEFAULTS, ...p[1] }, 0, 0]);
for (let i = 0; i < N; i++) { const p = { ...m.DEFAULTS }; ids.forEach(k => { p[k] = list[k] ? Math.floor(R() * list[k]) : k === 'filter' && R() < .5 ? 0 : m.val(k, R()); }); p.mode = i % 4; cases.push(['random_' + i, p, i % 3 === 2 ? .2 + .8 * R() : 0, i % 5 === 4 ? R() : 0]); }
fs.writeFileSync(out + '/params.txt', ids.map(k => [k, ...(m.P[k] ? [m.P[k][1], m.P[k][2], m.DEFAULTS[k], m.P[k][3], m.P[k][4]] : [0, list[k] - 1, m.DEFAULTS[k], 1, 1])].join(' ')).join('\n') + '\n');
const fd = fs.openSync(out + '/ref.f32', 'w'), lines = [];
// block: events. note on, off, pedal, bend, wheel, kill
const ev = { 0: [['on', 48, .8]], 60: [['off', 48]], 90: [['on', 55, .5], ['on', 43, 1]], 200: [['bend', 1.3], ['off', 55]], 260: [['pedal', true], ['off', 43], ['on', 36, .9]], 300: [['off', 36]], 380: [['pedal', false], ['bend', 0]], 420: [['on', 60, .7], ['on', 64, .7], ['on', 67, .7], ['on', 70, .7], ['on', 72, .7]], 500: [['off', 60], ['off', 64], ['off', 67], ['off', 70], ['off', 72]], 900: [['kill']], 940: [['on', 50, 1]], 1000: [['off', 50]] };
for (const [name, p, rub, wheel] of cases) {
  const e = new m.Engine(SR); for (const f of [e.fL, e.fR]) { f.k = f.a = 1; f.b = f.c = 0; }   // see the note on Filter above
  const L = new Float32Array(128), Rr = new Float32Array(128), a = new Float32Array(1100 * 256); e.handle({ t: 'p', p }); e.handle({ t: 'wheel', v: wheel });
  for (let b = 0; b < 1100; b++) {
    for (const x of ev[b] || []) e.handle(x[0] === 'on' ? { t: 'on', n: x[1], v: x[2] } : x[0] === 'off' ? { t: 'off', n: x[1] } : { t: x[0], v: x[1] });
    if (rub) for (const v of e.v) if (v.on && v.gate) { v.touch = true; v.speedTo = rub * 1.5; v.grip = .7; }      // what dragging does to a voice
    e.process(L, Rr, 128); for (let i = 0; i < 128; i++) { a[b * 256 + 2 * i] = L[i]; a[b * 256 + 2 * i + 1] = Rr[i]; }
  }
  fs.writeSync(fd, Buffer.from(a.buffer)); lines.push([name, rub, wheel, ...ids.map(k => p[k])].join(' '));
}
fs.writeFileSync(out + '/cases.txt', cases.length + '\n' + lines.join('\n') + '\n'); console.log(cases.length + ' cases at ' + SR + ' Hz');
