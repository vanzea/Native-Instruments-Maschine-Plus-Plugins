// Plays a phrase (hits, slides, releases) with every preset, using the presets and the WebAssembly
// engine taken from the browser page. host_diep.cpp compares the plug-in with it.
//   node diep_reference.js <diep.html> <out.f32>
const fs = require('fs'), h = fs.readFileSync(process.argv[2], 'utf8');
const pick = (a, b) => h.slice(h.indexOf(a), h.indexOf(b, h.indexOf(a)));
const m = new Function(pick('const LIN = 0', 'const GROUPS') + pick('const norm =', 'const plain') + pick('const PRESETS', '/* ---- state') + 'return {D, norm, PRESETS};')();
const wasm = Buffer.from(/WASM_B64 = "([^"]+)"/.exec(h)[1], 'base64');
WebAssembly.instantiate(wasm, {wasi_snapshot_preview1: {fd_close: () => 0, fd_seek: () => 0, fd_write: () => 0}}).then(({instance: {exports: x}}) => {
  const out = []; x._initialize();
  const phrase = {0: [31, 1], 150: [34, .7], 155: [31, 0], 260: [34, 0], 300: [27, .7], 420: [27, 0], 430: [43, 1], 520: [43, 0]};   // block: note, velocity
  Object.keys(m.PRESETS).forEach(k => { x.dp_init(48000); m.D.forEach((d, i) => x.dp_set(i, m.norm(i, i in m.PRESETS[k] ? m.PRESETS[k][i] : d[3])));
    for (let b = 0; b < 750; b++) { if (phrase[b]) x.dp_note(...phrase[b]); out.push(Buffer.from(new Float32Array(new Float32Array(x.memory.buffer, x.dp_process(128), 128)).buffer)); } });
  fs.writeFileSync(process.argv[3], Buffer.concat(out)); console.log(Object.keys(m.PRESETS).length + ' presets');
});
