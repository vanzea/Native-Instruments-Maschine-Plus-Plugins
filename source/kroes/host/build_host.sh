#!/bin/sh
# Builds out/kroes_host with the plug-in's compiler and flags (so the engine it plays directly matches the plug-in's).
set -e
cd "$(dirname "$0")/.."
SDK=vst3sdk
CXX="${CXX:-python3 -m ziglang c++ -target x86_64-linux-gnu.2.17 -mcpu=x86_64}"
FLAGS="-std=c++17 -O2 -fno-math-errno -DRELEASE=1 -DNDEBUG -I$SDK -Isrc -Iengine -Wno-everything"
mkdir -p out/hobj
OBJS=""
for f in host/kroes_host.cpp $SDK/public.sdk/source/vst/hosting/parameterchanges.cpp $SDK/public.sdk/source/vst/hosting/eventlist.cpp \
         $SDK/public.sdk/source/common/memorystream.cpp $SDK/public.sdk/source/vst/vstinitiids.cpp $SDK/pluginterfaces/base/funknown.cpp \
         $SDK/pluginterfaces/base/coreiids.cpp; do
  o=out/hobj/$(echo "$f" | tr '/' '_').o
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ src/kroes_layout.h -nt "$o" ]; then $CXX $FLAGS -c "$f" -o "$o"; fi
  OBJS="$OBJS $o"
done
$CXX -o out/kroes_host $OBJS -lpthread -ldl -lm
echo "built out/kroes_host"
