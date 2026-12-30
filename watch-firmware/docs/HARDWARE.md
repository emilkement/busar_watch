# Donanım Doğrulama — Waveshare ESP32-S3-Touch-AMOLED-1.32 (SKU 32767)

Kaynaklar: Waveshare resmi şema PDF'i (`docs/schematic-SKU32767.png`) ve Espressif registry'deki resmi BSP
`waveshare/esp32_s3_touch_amoled_1_32` v2.0.0. Tüm pinler `bsp/board_config.h` içinde.

## Doğrulananlar (şema + BSP birebir)
| Birim | Detay |
|---|---|
| MCU | ESP32-S3-PICO-1-N8R8 (8 MB flash, 8 MB PSRAM) |
| Ekran | CO5300, QSPI: CS10 CLK11 D0-3=12-15 RST8 TE9. Ayrı arka ışık pini yok, parlaklık komut 0x51 |
| Dokunmatik | CST820, I2C (SDA47/SCL48), INT6, RST7 |
| Ses | ES8311 (I2C ortak hat), I2S: MCLK38 SCLK39 DIN40 LRCK41 DOUT42; NS4150B amfi CTRL=GP46; codec LDO EN=GP16; analog MEMS mikrofon |
| Pil ölçümü | GP4, 200K/200K bölücü: Vbat = 2 x Vadc |
| Şarj | ETA6098 (I2C yok), STAT LED, akım R4 ile sabit |
| Tuşlar | Key1=PWR → GP17 (aktif-LOW); Key2=BOOT → GP0 |

## Kartta OLMAYANLAR (şemada yok)
RTC çipi, IMU, yakıt ölçer/PMIC. Sonuçlar:
- Saat: ESP32 iç RTC; telefondan (BLE) / NTP ile senkron. Güç kesilince saat kaybolur, açılışta senkron beklenir.
- **Bilek kaldırma uyandırması yok.** Uyandırma: PWR tuşu ve çift dokunma.
- **Cihaz pusulası yok.** Kerteriz/yön telefondan (BLE) veya GPS `hdg` alanından gelir.
- Pil %: ADC voltajından LiPo eğrisi (`bsp/battery.c`). Şarj sırasında yanıltıcı olabilir.

## PWR tuşu / power-latch (şemadan yorum, **[HW?] ilk kartta ölçülmeli**)
Devre: Key1 → D2/D3 → Q1/Q2 (AO3401 P-MOSFET) VBAT→VSYS yolu; `BAT_EN` (GP18) → T1 (8050 NPN) Q1 kapısını çeker.
- Tuş basılıyken sistem beslenir. Firmware GP18=HIGH yaparsa tuş bırakılsa da güç **tutulur** (latch).
- GP18=LOW ve tuş bırakık → pilde VSYS kesilir = **gerçek kapatma**.
- USB takılıyken VBUS, D1 diyotuyla VSYS'i besler → latch kesemez. Firmware GP18'i bırakır, 400 ms sonra hâlâ
  çalışıyorsa USB olduğunu anlar ve **Deep Sleep**'e girer (wake: GP17 LOW). VBUS algılama pini şemada yok; bu yöntem pinsiz çalışır.
- Açılışta tuş basılıyken güç tuş yolundan gelir; firmware 2 sn basış doğrulanana kadar latch tutmaz.
  Erken bırakılırsa güç kendiliğinden kesilir.

### Ölçüm listesi (ilk kart)
1. 2 sn basarak aç → ekran gelir, tuşu bırak → cihaz **açık kalmalı** (latch çalışıyor).
2. 1 sn basıp bırak → cihaz hiç açılmamalı.
3. Açıkken 2.5 sn bas → ilerleme halkası → bırakınca **tamamen** kapanmalı (pilde, USB yok). Kapalı akımı ölç.
4. USB takılıyken aynısı → Deep Sleep; akımı ölç.
5. Kapalıyken USB takmak cihazı **açmamalı**.
Latch beklenmedik davranırsa tek dokunuşluk düzeltme: `power_hw_latch()` polaritesi (`core/power_hw.c`).

## Açık riskler
- Waveshare ESP-IDF kılavuzu ESP-IDF ≥ 5.5.0 istiyor. Demo bağlantısı yanlış repoya gidiyor, BSP registry paketini kullandık.
- AMOLED burn-in: AOD'de piksel kaydırma ve düşük parlaklık ileri fazda.
