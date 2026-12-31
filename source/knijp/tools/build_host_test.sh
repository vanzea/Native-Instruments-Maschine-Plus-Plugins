#!/bin/bash
# Builds out/host_knijp. $1 = folder with the SDK's compiled libraries (its CMake build puts them in lib/Release).
cd "$(dirname "$0")/.."; S=vst3sdk; W="$1"
clang++ -std=c++20 -O2 -w -march=x86-64-v2 -DFCDSP_NO_FMA=1 -DRELEASE=1 -DNDEBUG -fno-math-errno -fno-trapping-math -ffp-contract=off -I$S -Isrc -Ifcompressor -Ifcompressor/generated -o out/host_knijp src/host_knijp.cpp fcompressor/plugin/portable/FactoryData.cpp $(find fcompressor/fcdsp -name '*.cpp') $S/public.sdk/source/vst/hosting/module_linux.cpp $S/public.sdk/source/vst/hosting/module.cpp "$W"/*.a "$W"/*.a $S/public.sdk/source/common/memorystream.cpp -ldl -lpthread -lstdc++fs
