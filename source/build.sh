#!/bin/bash
# Builds Slagwerk.vst3, Lood.vst3, Storing.vst3 or Zwaar.vst3 for Linux x86-64 against an old glibc so it loads on embedded units.
set -e
cd "$(dirname "$0")"
SDK=vst3sdk
NAME="${1:-Slagwerk}"        # ./build.sh Slagwerk src/plugin.cpp | Lood src/lood_plugin.cpp | Storing src/storing_plugin.cpp | Zwaar src/zwaar_plugin.cpp | Dreun src/dreun_plugin.cpp | Huiver src/huiver_plugin.cpp | Diep src/diep_plugin.cpp | Rondzing src/rondzing_plugin.cpp | Kelder src/kelder_plugin.cpp | Gerommel src/gerommel_plugin.cpp | GerommelFX src/gerommelfx_plugin.cpp | Gloed src/gloed_plugin.cpp
MAIN="${2:-src/plugin.cpp}"   # main source of that plug-in
CXX="${CXX:-python3 -m ziglang c++ -target x86_64-linux-gnu.2.17 -mcpu=x86_64}"
OUT=out/$NAME.vst3/Contents/x86_64-linux
mkdir -p "$OUT" out/obj
SRCS="$MAIN
${EXTRA_SRC-src/dso_handle.cpp}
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
FLAGS="-std=c++17 -O2 -fPIC -fvisibility=hidden -fno-math-errno -DRELEASE=1 -DNDEBUG -I$SDK -Isrc -Wno-everything"
OBJS=""
for f in $SRCS; do
  o=out/obj/$(echo "$f" | tr '/' '_').o
  # recompile when the object is missing or older than its source or any of our own headers
  NEWER=""; for h in src/*.h; do [ "$h" -nt "$o" ] && NEWER=1; done
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ -n "$NEWER" ]; then $CXX $FLAGS -c "$f" -o "$o"; fi
  OBJS="$OBJS $o"
done
$CXX -shared -o "$OUT/$NAME.so" $OBJS -Wl,--no-undefined -lpthread -ldl -lm
echo "built $OUT/$NAME.so"
