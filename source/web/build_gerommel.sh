#!/bin/sh
# Compile the engine to WebAssembly and put it in the page: gerommel.html
cd "$(dirname "$0")" && python3 -m ziglang c++ -target wasm32-wasi -O2 -std=c++17 -fno-exceptions -mexec-model=reactor -Wl,--strip-all -o gerommel.wasm gerommel_wasm.cpp && python3 - <<'PY'
import base64
h = open('gerommel.src.html').read().replace('__WASM_B64__', base64.b64encode(open('gerommel.wasm', 'rb').read()).decode())
assert all(ord(c) < 128 for c in h); open('gerommel.html', 'w').write(h); print(len(h), 'bytes')
PY
