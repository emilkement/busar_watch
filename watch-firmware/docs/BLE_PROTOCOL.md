# BLE Köprü Protokolü (TASLAK — Faz 3'te uygulanır)

GATT servisi (128-bit UUID Faz 3'te üretilecek): `RX` (telefon→saat, write w/o response), `TX` (saat→telefon, notify), `CTRL` (read/notify: sürüm, MTU, durum).
MTU hedefi 247 (ATT yükü 244). MTU müzakere edilemezse 20 bayt parça boyutu.

## Çerçeve (little-endian)
`[0] ver=1 | [1] type | [2..3] seq | [4] frag_idx | [5] frag_total | [6..] payload | CRC16`
- CRC: CRC-16/CCITT-FALSE (0x1021, init 0xFFFF), çerçevenin tamamı (CRC hariç) üzerinde — `PacketCodec.kt` ile aynı.
- Parçalar aynı `seq` taşır; eksik/bozuk/yinelenen parça atılır, 2 sn içinde tamamlanmayan mesaj düşer.
- Mantıksal mesaj üst sınırı 32 768 bayt (`MqttPayloadCodec.MAX_PAYLOAD_BYTES`).

## Tipler
Telefon→saat: `pos poi shape alert ack msg chat rcpt status` (MQTT JSON gövdesi aynen, UTF-8; `MqttDedupCache` telefonda uygulanır), `gps`, `nav` (Google Maps), `wa` (WhatsApp), `media`, `quake` (M≥5.5), `time`, `cfg`.
Saat→telefon: `pos/alert/ack/msg/chat/rcpt` (MQTT'ye köprülenir), `cmd` (medya, kamera, nav aç), `wa_reply`, `ptt_audio` (Opus/ADPCM parçaları).
Çağrı adı: boş ise `SAAT-<MAC son 4>`; Türkçe karakter ASCII'ye çevrilerek Client ID üretilir (`İ→I, Ş→S, Ğ→G, Ü→U, Ö→O, Ç→C, ı→i`), eşleştirme büyük/küçük harf duyarsız.
Chat metni en fazla 100 karakter. Parola/kimlik bilgisi BLE'den geçmez ve kaynakta tutulmaz.
