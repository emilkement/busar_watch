/*
 * power_fsm — fiziksel PWR tuşu durum makinesi. Saf C, ESP-IDF'siz (host'ta test edilir).
 *
 * Donanım modeli (şema, [HW?]):
 *   Key1 basılıyken VSYS doğrudan açık. Firmware GP18'i (BAT_EN) HIGH yapınca güç,
 *   tuş bırakılsa da tutulur (power-latch). GP18 LOW + tuş bırakık => pil üzerinde
 *   VSYS kesilir. USB (VBUS) takılıyken VSYS diyotla beslenir, latch kesemez =>
 *   "tam kapalı" yerine Deep Sleep.
 *
 * Kurallar:
 *   - Açılış: tuş >= BOARD_PWR_BOOT_HOLD_MS basılı değilse latch ASLA tutulmaz.
 *   - Kapatma yalnız ON durumunda UZUN basışla. Kısa basış asla kapatmaz.
 *   - Kısa basış: ekran kapalıysa aç, açıksa karart/kilitle.
 *   - Kapatma bittikten sonra tuş bırakılana kadar beklenir (hemen yeniden açılmasın).
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PWR_ST_BOOT_HOLD,      /* açılışta 2 sn basış doğrulanıyor */
    PWR_ST_ON_SCREEN_ON,
    PWR_ST_ON_SCREEN_OFF,  /* ekran uykuda, cihaz çalışıyor (BLE/alarm aktif) */
    PWR_ST_SHUTTING_DOWN,  /* temiz kapanış çalışıyor */
    PWR_ST_WAIT_RELEASE,   /* kapanış bitti, tuşun bırakılması bekleniyor */
    PWR_ST_OFF_PENDING,    /* artık kesme/deep-sleep uygulanmalı */
} power_state_t;

typedef enum {
    PWR_ACT_NONE = 0,
    PWR_ACT_LATCH_ON,        /* GP18 = 1 */
    PWR_ACT_ABORT_BOOT,      /* erken bırakıldı: latch yok, kapalıya dön */
    PWR_ACT_SCREEN_ON,
    PWR_ACT_SCREEN_OFF,      /* karart / kilitle */
    PWR_ACT_SHOW_OFF_PROGRESS, /* arg: 0..100 */
    PWR_ACT_HIDE_OFF_PROGRESS,
    PWR_ACT_BEGIN_SHUTDOWN,  /* NVS/GPX kaydet, MQTT/BLE temiz kapat, çevre birimleri kapat */
    PWR_ACT_CUT_POWER,       /* USB yoksa: GP18=0 ; USB varsa: deep sleep (wake: GP17 low) */
} power_action_t;

typedef struct {
    power_action_t action;
    uint8_t        arg;      /* PWR_ACT_SHOW_OFF_PROGRESS için yüzde */
} power_event_t;

typedef struct {
    power_state_t state;
    bool     key_raw_prev;   /* ham seviye (true = basılı) */
    bool     key_stable;     /* debounce sonrası */
    uint32_t key_change_ms;  /* ham değişim zamanı */
    uint32_t press_start_ms; /* stabil basış başlangıcı */
    bool     progress_shown;
    bool     press_consumed; /* bu basış zaten bir eylem üretti (ör. uzun basış) */
} power_fsm_t;

/* Boot'ta tuş basılı mı okunduktan sonra çağır. */
void power_fsm_init(power_fsm_t *f, uint32_t now_ms, bool key_pressed);

/* Her ~10 ms çağır. key_pressed: GP17 LOW ise true. */
power_event_t power_fsm_tick(power_fsm_t *f, uint32_t now_ms, bool key_pressed);

/* Kapanış rutini bitince çağır. */
void power_fsm_shutdown_done(power_fsm_t *f);

/* Kapanıştan dönüşte kesme yöntemi. */
static inline bool power_fsm_use_deep_sleep(bool usb_present) { return usb_present; }
