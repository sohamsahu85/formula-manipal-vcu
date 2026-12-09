#!/bin/sh
# Regenerates src/ui/fonts from Barlow Condensed. Run from vcu_dash/tools.
set -e
B=fonts/BarlowCondensed-Bold.ttf; R=fonts/BarlowCondensed-Regular.ttf; O=../src/ui/fonts
C="./node_modules/.bin/lv_font_conv --bpp 4 --format lvgl --lv-include lvgl.h --no-compress --no-kerning"
$C --font $B --size 250 --lv-font-name font_n250 -o $O/font_n250.c --symbols 0123456789
$C --font $B --size 120 --lv-font-name font_n120 -o $O/font_n120.c -r 0x20 --symbols "0123456789.-ABCDEFGHIJKLMNOPQRSTUVWXYZ"
$C --font $B --size 56  --lv-font-name font_n56  -o $O/font_n56.c  -r 0x20-0x5F
$C --font $B --size 24  --lv-font-name font_b24  -o $O/font_b24.c  -r 0x20-0x7E,0xB0,0xB1,0xB7
$C --font $R --size 24  --lv-font-name font_r24  -o $O/font_r24.c  -r 0x20-0x7E,0xB0,0xB1,0xB7
$C --font $R --size 16  --lv-font-name font_cap  -o $O/font_cap.c  -r 0x20-0x7E,0xB0,0xB1,0xB7
