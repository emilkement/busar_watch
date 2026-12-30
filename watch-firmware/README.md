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


## Durum (Faz 1-7 kod tamam, DERLENMEDI / DONANIMDA TEST EDILMEDI)
- Tum moduller yazildi: guc FSM, LVGL arayuz (5 kadran, uygulamalar, radar, mesajlar, konvoy, deprem, medya, kamera, WhatsApp, FSK, PTT), NimBLE kopru, Wi-Fi+MQTT(TLS), 4-FSK/2-FSK modem (RS 32,20), GPX/KML.
- Yalnizca `power_fsm` host testinden gecti (tools/host_tests). Digerleri hic derlenmedi: ilk derlemede hata cikmasi beklenir.
- Derleme: ESP-IDF 5.4.x onerilir (5.5'te bilesen yoneticisi `LV_USE_FREETYPE` hatasi gorulmustu). `idf.py set-target esp32s3 && idf.py build flash monitor`.
- Faz 7 (olcum/profil/guc akimi) yapilmadi. Power-latch davranisi [HW?] ilk kartta olculmeli.
- MQTT/Wi-Fi kimlik bilgileri kaynakta YOK; telefon BLE `CFG` mesajiyla NVS'ye yazilir.
- GPX/KML yalnizca YAZILIR (track.gpx/track.kml, SPIFFS); iceri aktarma yok.
- FSK RX: ince hizalama/esikler Kotlin ile ayni ama gercek ses ile ayarlanmadi; paket tamsayi endian (buyuk) varsayimi dogrulanmali.
