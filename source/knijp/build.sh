#!/bin/bash
# Builds out/Knijp.vst3 for Linux x86-64, for processors without AVX and FMA (such as the Atom in the
# Maschine+) and against an old glibc. Needs: ./vst3sdk (github.com/steinbergmedia/vst3sdk, v3.8.1_build_84,
# with submodules) and zig (pip install ziglang).
set -e
cd "$(dirname "$0")"
SDK=vst3sdk
CXX="${CXX:-python3 -m ziglang c++ -target x86_64-linux-gnu.2.17 -mcpu=x86_64_v2}"
# -ffp-contract=off and the two "no" flags are FCompressor's own settings.
FLAGS="-std=c++20 -O3 -fPIC -fvisibility=hidden -fno-math-errno -fno-trapping-math -ffp-contract=off -DFCDSP_NO_FMA=1 -DRELEASE=1 -DNDEBUG -I$SDK -Isrc -Ifcompressor -Ifcompressor/generated -Wno-everything"
OUT=out/Knijp.vst3/Contents/x86_64-linux
mkdir -p "$OUT" out/obj
P=$SDK/public.sdk/source; B=$SDK/base; I=$SDK/pluginterfaces/base
SRCS="src/knijp_plugin.cpp src/dso_handle.cpp fcompressor/plugin/portable/FactoryData.cpp $(find fcompressor/fcdsp -name '*.cpp' | sort)
$P/vst/vstsinglecomponenteffect.cpp $P/vst/vstparameters.cpp $P/vst/vstbus.cpp $P/vst/vstcomponentbase.cpp $P/vst/vstinitiids.cpp
$P/main/linuxmain.cpp $P/main/moduleinit.cpp $P/main/pluginfactory.cpp $P/common/commoniids.cpp $P/common/pluginview.cpp
$B/source/baseiids.cpp $B/source/fbuffer.cpp $B/source/fdebug.cpp $B/source/fobject.cpp $B/source/fstreamer.cpp $B/source/fstring.cpp
$B/source/updatehandler.cpp $B/source/timer.cpp $B/thread/source/flock.cpp $I/conststringtable.cpp $I/coreiids.cpp $I/funknown.cpp $I/ustring.cpp"
OBJS=""
for f in $SRCS; do
  o=out/obj/$(echo "$f" | tr '/' '_').o; OBJS="$OBJS $o"
  NEWER=""; for h in src/*.h; do [ "$h" -nt "$o" ] && NEWER=1; done
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || { [ -n "$NEWER" ] && [[ "$f" == src/* ]]; }; then echo "$f $o"; fi
done | xargs -r -P "$(nproc)" -L 1 sh -c "$CXX $FLAGS -c \"\$0\" -o \"\$1\""
for f in $SRCS; do OBJS="$OBJS out/obj/$(echo "$f" | tr '/' '_').o"; done
$CXX -shared -o "$OUT/Knijp.so" $OBJS -Wl,--no-undefined -lpthread -ldl -lm
strip --strip-unneeded "$OUT/Knijp.so"
echo "built $OUT/Knijp.so"
