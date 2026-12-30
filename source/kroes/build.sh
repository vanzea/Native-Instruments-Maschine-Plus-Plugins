#!/bin/sh
# Builds out/KROES.vst3, the KROES instrument for Linux x86-64 (glibc 2.17 or newer: any current distribution, and
# the Maschine+), with zig as a cross compiler: pip install ziglang. Needs the VST3 SDK in ./vst3sdk:
#   git clone --depth 1 --branch v3.8.1_build_84 https://github.com/steinbergmedia/vst3sdk.git
#   cd vst3sdk && git submodule update --init --depth 1 base pluginterfaces public.sdk cmake
set -e
cd "$(dirname "$0")"
SDK=vst3sdk
NAME=KROES
CXX="${CXX:-python3 -m ziglang c++ -target x86_64-linux-gnu.2.17 -mcpu=x86_64}"
CC="${CC:-python3 -m ziglang cc -target x86_64-linux-gnu.2.17 -mcpu=x86_64}"
OUT=out/$NAME.vst3/Contents/x86_64-linux
mkdir -p "$OUT" out/obj
# the factory library, built into the plug-in
LIB="$(pwd)/resources/library.json"
cat > out/obj/library_blob.c <<BLOB
__asm__(".section .rodata.kroes_library,\"a\"\n"
        ".global kroes_library_json\n.hidden kroes_library_json\n.balign 16\n"
        "kroes_library_json:\n.incbin \"$LIB\"\n"
        ".global kroes_library_json_end\n.hidden kroes_library_json_end\n"
        "kroes_library_json_end:\n.byte 0\n.previous\n");
BLOB
SRCS="src/kroes_vst3.cpp
src/dso_handle.cpp
$SDK/public.sdk/source/vst/vstsinglecomponenteffect.cpp
$SDK/public.sdk/source/vst/vstparameters.cpp
$SDK/public.sdk/source/vst/vstbus.cpp
$SDK/public.sdk/source/vst/vstcomponentbase.cpp
$SDK/public.sdk/source/vst/vstinitiids.cpp
$SDK/public.sdk/source/main/linuxmain.cpp
$SDK/public.sdk/source/main/moduleinit.cpp
$SDK/public.sdk/source/main/pluginfactory.cpp
$SDK/public.sdk/source/common/commoniids.cpp
$SDK/public.sdk/source/common/pluginview.cpp
$SDK/base/source/baseiids.cpp
$SDK/base/source/fbuffer.cpp
$SDK/base/source/fdebug.cpp
$SDK/base/source/fobject.cpp
$SDK/base/source/fstreamer.cpp
$SDK/base/source/fstring.cpp
$SDK/base/source/updatehandler.cpp
$SDK/base/source/timer.cpp
$SDK/base/thread/source/flock.cpp
$SDK/pluginterfaces/base/conststringtable.cpp
$SDK/pluginterfaces/base/coreiids.cpp
$SDK/pluginterfaces/base/funknown.cpp
$SDK/pluginterfaces/base/ustring.cpp"
FLAGS="-std=c++17 -O2 -fPIC -fvisibility=hidden -fno-math-errno -DRELEASE=1 -DNDEBUG -I$SDK -Isrc -Iengine -Wno-everything"
OBJS=""
for f in $SRCS; do
  o=out/obj/$(echo "$f" | tr '/' '_').o
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ src/kroes_layout.h -nt "$o" ] || [ -n "$(find engine -newer "$o" 2>/dev/null)" ]; then
    $CXX $FLAGS -c "$f" -o "$o"
  fi
  OBJS="$OBJS $o"
done
$CC -O2 -fPIC -c out/obj/library_blob.c -o out/obj/library_blob.o
$CXX -shared -o "out/obj/$NAME.unstripped.so" $OBJS out/obj/library_blob.o -Wl,--no-undefined -Wl,--version-script=src/exports.map -lpthread -ldl -lm
# the bundle gets a stripped copy (written to a new file, so a host that has the old one loaded keeps its copy)
STRIP="${STRIP:-strip}"
rm -f "$OUT/$NAME.so.tmp"
$STRIP --strip-unneeded -o "$OUT/$NAME.so.tmp" "out/obj/$NAME.unstripped.so"
mv -f "$OUT/$NAME.so.tmp" "$OUT/$NAME.so"
echo "built $OUT/$NAME.so"
