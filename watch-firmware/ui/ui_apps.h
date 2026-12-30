#pragma once
#include "lvgl.h"
/* Her uygulama ekranı kurucusu: yeni ekran döndürür (ui_nav yükler). */
lv_obj_t *ui_radar_build(void);          /* 2D taktik radar (konvoy modu bayrağıyla araç simgeleri) */
lv_obj_t *ui_list_build(void);           /* ekip / POI / sektör listesi */
lv_obj_t *ui_msgs_build(void);           /* mesaj listesi + yazma */
lv_obj_t *ui_drive_build(void);          /* sürüş / araç konsolu: yön oku + hız + konvoy/uyarı şeridi */
lv_obj_t *ui_media_build(void);
lv_obj_t *ui_camera_build(void);
lv_obj_t *ui_wa_build(void);
lv_obj_t *ui_quake_list_build(void);
lv_obj_t *ui_fsk_build(void);
lv_obj_t *ui_ptt_build(const char *mode, const char *wa_id, const char *target);   /* bas-konuş ekranı */
void ui_radar_center_on(double lat, double lon);       /* listeden seçilen nesneyi radarda merkezle */
/* tam ekran öncelikli uyarılar (kendi ekranları üzerine çıkar) */
void ui_overlay_poll(void);              /* 500 ms'de bir, LVGL bağlamında */
/* mesaj gönderim yardımcıları (BLE komutu veya Wi-Fi MQTT) */
void app_send_quick(const char *target, int preset_id);
void app_send_chat(const char *target, const char *text);
void app_send_ack(const char *alert_id);
void app_toast(const char *text, bool error);          /* 5 sn bilgi / 8 sn hata (kuyruklu) */
lv_obj_t *ui_msgs_dispatch(int id);      /* 20 PTT-not, 21 hazır mesaj, 22 detay, 23 alıcı seçimi */
void ptt_start(const char *mode, const char *wa_id, const char *target);
void ptt_stop(bool cancel);
const char *ptt_status(void);            /* kullanıcıya gösterilecek kısa durum metni */
void ptt_handle_text(const char *mode, const char *text);   /* STT sonucu (REPLY) */

lv_obj_t *ui_wa_detail_build(void);
lv_obj_t *ui_wa_voice_build(void);
