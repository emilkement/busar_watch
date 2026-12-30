/*
 * board_config.h — Waveshare ESP32-S3-Touch-AMOLED-1.32 (SKU 32767), HW V1.0
 *
 * TEK doğruluk kaynağı. Her pin Waveshare şemasından (docs/schematic-SKU32767.png,
 * ESP32-S3-Touch-AMOLED-1.32-Schematic.pdf) ve resmi BSP'den
 * (waveshare/esp32_s3_touch_amoled_1_32 v2.0.0) alındı. Ezberden pin yok.
 *
 * [SCH]  = şemadan okundu          [BSP] = resmi BSP ile birebir doğrulandı
 * [HW?]  = şemadan yorumlandı, ilk kartta ölçülerek doğrulanmalı (docs/HARDWARE.md)
 */
#pragma once

#include <stdint.h>

/* ---- Ekran: CO5300 AMOLED, QSPI, 466x466 ---------------------------------- */
#define BOARD_LCD_H_RES        466
#define BOARD_LCD_V_RES        466
#define BOARD_PIN_LCD_CS       10   /* [BSP][SCH] */
#define BOARD_PIN_LCD_CLK      11   /* [BSP][SCH] */
#define BOARD_PIN_LCD_D0       12   /* [BSP][SCH] */
#define BOARD_PIN_LCD_D1       13
#define BOARD_PIN_LCD_D2       14
#define BOARD_PIN_LCD_D3       15
#define BOARD_PIN_LCD_RST       8   /* [BSP][SCH] */
#define BOARD_PIN_LCD_TE        9   /* [SCH] (BSP kullanmıyor) */
/* AMOLED: ayrı arka ışık pini YOK. Parlaklık = CO5300 komut 0x51, uyku = 0x10/0x28. */

/* ---- I2C (dokunmatik + ES8311 ortak hat) ----------------------------------- */
#define BOARD_PIN_I2C_SDA      47   /* [BSP][SCH] ESP_I2C_SDA, 10K pull-up */
#define BOARD_PIN_I2C_SCL      48   /* [BSP][SCH] ESP_I2C_SCL */

/* ---- Dokunmatik: CST820 ----------------------------------------------------- */
#define BOARD_PIN_TP_INT        6   /* [BSP][SCH] */
#define BOARD_PIN_TP_RST        7   /* [BSP][SCH] */

/* ---- Ses: ES8311 + NS4150B (D sınıfı amfi) + analog MEMS mikrofon ---------- */
#define BOARD_PIN_I2S_MCLK     38   /* [BSP][SCH] */
#define BOARD_PIN_I2S_SCLK     39
#define BOARD_PIN_I2S_DIN      40   /* ES8311 ASDOUT -> ESP (mikrofon) */
#define BOARD_PIN_I2S_LRCK     41
#define BOARD_PIN_I2S_DOUT     42   /* ESP -> ES8311 DSDIN (hoparlör) */
#define BOARD_PIN_PA_CTRL      46   /* [BSP][SCH] NS4150B CTRL (amfi aç/kapa) */
#define BOARD_PIN_CODEC_EN     16   /* [SCH] RT9193 (codec 3V3) EN. Kapalıyken codec ~0 akım */

/* ---- Güç / pil / tuşlar (BSP bunları KAPSAMIYOR: BSP_CAPS_BUTTONS=0) ------- */
#define BOARD_PIN_PWR_KEY      17   /* [SCH] Key1 (PWR). Aktif-LOW, 10K pull-up. GİRİŞ */
#define BOARD_PIN_BAT_EN       18   /* [SCH][HW?] Power-latch tutma. HIGH = güç açık kalır */
#define BOARD_PIN_BOOT_KEY      0   /* [SCH] Key2 (BOOT). Aktif-LOW. Çalışırken kullanıcı tuşu */
#define BOARD_PIN_BAT_ADC       4   /* [SCH] VBAT bölücü 200K/200K => Vbat = 2 * Vadc */
#define BOARD_BAT_DIV_NUM       2
#define BOARD_BAT_DIV_DEN       1

/* ---- USB / UART ------------------------------------------------------------- */
#define BOARD_PIN_USB_DN       19   /* [SCH] */
#define BOARD_PIN_USB_DP       20
#define BOARD_PIN_UART0_TX     43
#define BOARD_PIN_UART0_RX     44

/* ---- Kartta OLMAYANLAR (şemada yok) ------------------------------------------
 *  - RTC çipi YOK        -> zaman: ESP32 iç RTC + telefondan/NTP'den senkron
 *  - IMU YOK             -> bilek kaldırma uyandırması ve cihaz pusulası YOK;
 *                           kerteriz/azimut için telefon yönü (BLE) veya GPS hdg
 *  - Yakıt ölçer/PMIC I2C YOK -> pil % = ADC voltajından eğri ile
 *  - Şarj: ETA6098 (I2C yok), STAT LED; şarj akımı R4 ile sabit (82K = 2A sınıfı)
 *  - SD kart YOK; dahili 8MB flash (LittleFS) GPX/KML için
 */
#define BOARD_HAS_RTC          0
#define BOARD_HAS_IMU          0
#define BOARD_HAS_FUEL_GAUGE   0

/* ---- Güç tuşu zamanlamaları (core/power_fsm) -------------------------------- */
#define BOARD_PWR_DEBOUNCE_MS      30
#define BOARD_PWR_BOOT_HOLD_MS   2000   /* kapalıyken açma: 2 sn basılı */
#define BOARD_PWR_OFF_HOLD_MS    2500   /* açıkken kapatma: 2.5 sn basılı */
#define BOARD_PWR_OFF_PROGRESS_FROM_MS 600  /* bu süreden sonra ilerleme halkası */
