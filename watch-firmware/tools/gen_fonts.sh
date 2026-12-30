#!/bin/sh
# lv_font_conv ile statik TTF -> LVGL .c (bpp 4). Çalıştır: sh tools/gen_fonts.sh
set -e
cd "$(dirname "$0")/.."
OUT=ui/fonts
CONV="npx --yes lv_font_conv@1.5.3"
TR="0x11E,0x11F,0x130,0x131,0x15E,0x15F,0xD6,0xF6,0xDC,0xFC,0xC7,0xE7"   # Ğ ğ İ ı Ş ş Ö ö Ü ü Ç ç
ASCII="0x20-0x7E"
SYM="0xB0,0x2022,0x2265"                                                   # ° • ≥  (→ ✓ fontta yok: LVGL çizimi)
# Gunplay: sadece sayı/birim/kısa ASCII etiket. Türkçe glif İÇERMEZ (kasıtlı) -> Barlow'a yönlendirilir.
GUN_SET="0x30-0x39,0x3A,0x2E,0x2F,0x2D,0x2B,0x25,0x56,0x4D,0xB0,0x41-0x5A"  # 0-9 : . / - + % V M ° A-Z
GUN_NUM="0x30-0x39,0x3A,0x2E,0x2D"                                          # dev saat: yalnız rakam : . -

gen() { # ad ttf boyut aralık
  $CONV --bpp 4 --no-compress --font "$2" --size "$3" -r "$4" --format lvgl --lv-include lvgl.h \
        --lv-font-name "$1" -o "$OUT/$1.c"
}
gen gunplay_24   fonts/Gunplay-Regular.ttf 24 "$GUN_SET"
gen gunplay_40   fonts/Gunplay-Regular.ttf 40 "$GUN_SET"
gen gunplay_72   fonts/Gunplay-Regular.ttf 72 "$GUN_NUM"
for s in 16 20; do gen barlow_med_$s  fonts/BarlowSemiCondensed-Medium.ttf $s "$ASCII,$TR,$SYM"; done
for s in 16 20 28; do gen barlow_bold_$s fonts/BarlowSemiCondensed-Bold.ttf $s "$ASCII,$TR,$SYM"; done
ls -l $OUT/*.c
