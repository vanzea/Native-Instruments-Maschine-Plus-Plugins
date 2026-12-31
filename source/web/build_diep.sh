#!/bin/sh
# Compile the engine to WebAssembly and put it in the page: diep.html
cd "$(dirname "$0")" && python3 -m ziglang c++ -target wasm32-wasi -O2 -std=c++17 -fno-exceptions -mexec-model=reactor -Wl,--strip-all -o diep.wasm diep_wasm.cpp && python3 - <<'PY'
import base64
h = open('diep.src.html').read().replace('__WASM_B64__', base64.b64encode(open('diep.wasm', 'rb').read()).decode())
assert all(ord(c) < 128 for c in h); open('diep.html', 'w').write(h); print(len(h), 'bytes')
PY
