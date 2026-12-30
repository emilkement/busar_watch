# BUSAR Watch Firmware (ESP32-S3-Touch-AMOLED-1.32)

Yeni, bağımsız proje. Mevcut `SAR APP` ve `busarweb` dosyalarına dokunmaz.

**Durum: Faz 1 (bring-up) tamam. Faz 2–7 yapılmadı.**

## Yapı
- `bsp/` board_config.h (tek pin kaynağı), pil ADC
- `core/` güç tuşu durum makinesi (`power_fsm`, ESP'siz, host testli) ve donanım katmanı (`power_hw`)
- `ui/` tema, fontlar (`ui/fonts/*.c` üretilmiş), Faz 1 doğrulama ekranı
- `fonts/` kaynak TTF'ler (Gunplay, Barlow Medium/Bold)
- `tools/` `gen_fonts.sh`, `check_glyphs.py`, `host_tests/`
- `docs/` HARDWARE.md, BLE_PROTOCOL.md (taslak), şema

## Derleme
ESP-IDF >= 5.5: `idf.py set-target esp32s3 && idf.py build flash monitor`
(Docker: `docker run --rm -v "$PWD:/project" -w /project espressif/idf:v5.5 idf.py build`)

## Test
`gcc -Ibsp -Icore core/power_fsm.c tools/host_tests/test_power_fsm.c && ./a.out`
