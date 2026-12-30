// The same script as script_native.cpp, through the WebAssembly build.
const fs = require('fs');
const bytes = fs.readFileSync(__dirname + '/veldwerk.wasm');
const stub = {fd_close: () => 0, fd_seek: () => 0, fd_write: () => 0};
const instance = new WebAssembly.Instance(new WebAssembly.Module(bytes), {wasi_snapshot_preview1: stub});
const x = instance.exports; x._initialize();
const [scene, seconds, out] = [+process.argv[2], +process.argv[3], process.argv[4]];
x.vw_init(48000); x.vw_set(0, scene / 5);
const chunks = [];
for (let b = 0; b < seconds * 375; b++) {
  if (b === 375 * 3) x.vw_note(36 + (scene % 8), 0.9, 17);
  if (b === 375 * 6) x.vw_set(1, 0.8);
  if (b === 375 * 9) x.vw_set(12, 0.7);
  x.vw_process(128, 1);
  chunks.push(Buffer.from(new Float32Array(x.memory.buffer, x.vw_left(), 128).slice().buffer));
  chunks.push(Buffer.from(new Float32Array(x.memory.buffer, x.vw_right(), 128).slice().buffer));
}
fs.writeFileSync(out, Buffer.concat(chunks));
