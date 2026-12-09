#!/bin/sh
# Builds and runs the PC renderer, leaving PNG screenshots in tools/hostshot/out.
# Needs a host gcc/g++ and python on PATH, and LVGL fetched by PlatformIO (.pio/libdeps).
set -e
cd "$(dirname "$0")"
ROOT=../..; LV=$ROOT/.pio/libdeps/esp32s3/lvgl
INC="-Istub -I$ROOT/src -I$LV -DLV_CONF_INCLUDE_SIMPLE"
mkdir -p build/lv build/app out
if [ ! -f build/liblvgl.a ]; then
  find $LV/src -name '*.c' | xargs -P 8 -I{} sh -c 'gcc -O1 -w '"$INC"' -c "$1" -o build/lv/$(echo "$1" | md5sum | cut -c1-12).o' _ {}
  ar rcs build/liblvgl.a build/lv/*.o
fi
for f in $ROOT/src/ui/fonts/*.c; do gcc -O1 -w $INC -c $f -o build/app/$(basename $f).o; done
for f in $ROOT/src/ui/*.cpp $ROOT/src/telemetry/*.cpp host_main.cpp; do
  g++ -std=gnu++11 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers $INC -c $f -o build/app/$(basename $f).o
done
g++ build/app/*.o build/liblvgl.a -o build/hostshot.exe
rm -f out/*.rgb out/*.png
./build/hostshot.exe
python topng.py out
rm -f out/*.rgb
