// Renders the browser page's own compiled engine: every preset, 8 bars at 120 BPM, a kick on every beat.
//   node gerommel_reference.js <gerommel.wasm> <out.f32>      then: test_gerommel <out.f32>
const fs = require('fs'), nop = () => 0;
WebAssembly.instantiate(fs.readFileSync(process.argv[2]), { wasi_snapshot_preview1: { fd_close: nop, fd_seek: nop, fd_write: nop } }).then(({ instance: { exports: x } }) => {
  x._initialize(); const out = [];
  for (let k = 0; k < 8; k++) {
    x.gm_init(48000); x.gm_tempo(120); x.gm_play(0); for (let i = 0; i < 32; i++) x.gm_set(i, x.gm_preset(k, i)); x.gm_init(48000); x.gm_play(1);
    for (let b = 0; b < 6000; b++) { x.gm_process(128); const L = new Float32Array(x.memory.buffer, x.gm_left(), 128), R = new Float32Array(x.memory.buffer, x.gm_right(), 128), y = new Float32Array(256); for (let i = 0; i < 128; i++) { y[2 * i] = L[i]; y[2 * i + 1] = R[i]; } out.push(Buffer.from(y.buffer)); }
  }
  fs.writeFileSync(process.argv[3], Buffer.concat(out));
});
