#pragma once
#include <stdbool.h>
/* Akustik modem: Android AcousticModem.kt ile bit uyumlu 4-FSK (116.7 baud) ve 2-FSK (60 baud).
 * TX sırasında mikrofon kapatılır (kendi sesini dinlemesin). Varsayılan: dinleme KAPALI. */
typedef enum { FSK_4 = 0, FSK_2 = 1 } fsk_mode_t;
void        fsk_init(void);                 /* RX görevini başlatır (g_set.fsk_listen + ekran açıkken dinler) */
void        fsk_set_mode(fsk_mode_t m);
fsk_mode_t  fsk_mode(void);
bool        fsk_send_quick(int msg_id);     /* 0..16; kayıtlı hoparlörden çalar (blok) — ayrı görevde çalışır */
bool        fsk_send_chat(const char *text);
const char *fsk_status(void);
