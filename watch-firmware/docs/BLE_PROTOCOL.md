# BUSAR Watch ↔ Android BLE protokolü (v1) — SÖZLEŞME

Saat = BLE **peripheral / GATT sunucusu**. Telefon (`SarWatchBridgeService`) = **central**, otomatik bağlanır.
Taşıdığı içerik mevcut Apple Watch protokolüyle (`docs/WATCH.md`, `WatchProtocol.kt`, `WatchMapProtocol.kt`,
`WatchSync.kt`) **aynı JSON**'dur: snapshot / event / command / reply. Android tarafı `WatchBridge` arayüzünü
BLE ile uygular, saat aynı JSON'u okur. Yeni mesaj tipleri (gps, nav, wa, media, quake, time, cfg, ptt) bu belgededir.

## GATT
| | UUID |
|---|---|
| Servis | `7f3a0001-5a52-4c4d-b5a4-425553415221` |
| RX (telefon→saat) write / write-no-rsp | `7f3a0002-5a52-4c4d-b5a4-425553415221` |
| TX (saat→telefon) notify | `7f3a0003-5a52-4c4d-b5a4-425553415221` |
| CTRL read | `7f3a0004-5a52-4c4d-b5a4-425553415221` — 4 bayt: `proto_ver u8=1, reserved u8, max_msg u16 LE=32768` |

Reklam adı: `BUSAR-W-XXXX` (MAC son 4 hane) + servis UUID. Bağlantı: bonding + şifreli bağlantı zorunlu
Fragment yükü = MTU-3-8 bayt; MTU öğrenilemezse 23 varsayılır (yük 12 bayt).

## Çerçeve (fragment) — little-endian
```
off len alan
0   1   ver      = 1
1   1   type     (bit7 = 1: mantıksal gövde zlib ile sıkıştırılmış; bit0-6 tip)
2   2   seq      mantıksal mesaj numarası (gönderen artırır, 0'dan başlar, wrap)
4   1   idx      fragment sırası 0..total-1
5   1   total    fragment sayısı 1..255
6   n   payload  bu fragmentin gövde parçası (n = çerçeve uzunluğu - 8)
6+n 2   crc16    CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, refin/refout yok, xorout 0), ilk 6+n bayt üzerinde; LE yazılır
```
- Birleştirme: aynı `seq` + `type` fragmentleri `idx` sırasıyla birleştirilir. CRC bozuk, `ver≠1`, sıra dışı,
  yinelenen `idx` → o fragment atılır. 3 sn içinde tamamlanmayan mesaj düşürülür (sayaç artar).
- Sıkıştırma (bit7): gövde ≥ 256 bayt ve sıkıştırma kazanç sağlıyorsa **zlib** (RFC1950, `java.util.zip.Deflater` varsayılan).
  Açılmış gövde en fazla **32 768** bayt (`MqttPayloadCodec.MAX_PAYLOAD_BYTES`). Aşan mesaj atılır.
- Saat gönderirken ATT notify; telefon yazarken "write without response" (reliable istenirse write).
- Yinelenen `seq` (son 16 mesaj) atılır.

## Tipler (bit0-6)
| Kod | Ad | Yön | Gövde |
|---|---|---|---|
| 0x01 | SNAPSHOT | tel→saat | `WatchProtocol` snapshot JSON (v1/v2 `map` dahil), UTF-8 |
| 0x02 | EVENT | tel→saat | tek yeni öğe JSON (`publishEvent`) |
| 0x03 | COMMAND | saat→tel | komut JSON + `"cid":<int>` (saat artırır) |
| 0x04 | REPLY | tel→saat | cevap JSON + `"cid"` (komuttakiyle aynı) |
| 0x05 | GPS | tel→saat | `{"lat":41.0,"lon":29.0,"acc":5.0,"spd":12.3,"alt":120,"hdg":48,"ts":ms}` `spd` km/h; `hdg` yoksa alan yok; ≤1 sn aralık, hareketsizken 5 sn |
| 0x06 | NAV | tel→saat | `{"active":true,"arrow":"left","dist":"350 m","street":"Atatürk Cd.","eta":"14:32","remain":"12 km","text":"…"}`; bitince `{"active":false}`. `arrow`: `straight,slight_left,left,sharp_left,slight_right,right,sharp_right,uturn,roundabout,arrive,unknown` |
| 0x07 | WA | tel→saat | `{"id":"k1","from":"Ali","text":"…","ts":ms,"group":false}` (yeni mesaj; saat son 10'u tutar). Kaldırıldıysa `{"id":"k1","gone":true}` |
| 0x08 | MEDIA | tel→saat | `{"playing":true,"title":"","artist":"","app":"","vol":0-100}`; oturum yoksa `{"active":false}` |
| 0x09 | QUAKE | tel→saat | `{"id":"..","mag":5.7,"place":"…","lat":..,"lon":..,"depth":10.0,"ts":ms,"src":"AFAD"}` yalnız M≥5.5 (eşik telefonda) |
| 0x0A | TIME | tel→saat | `{"ms":1767000000000,"tzMin":180}` bağlanınca ve saatte bir |
| 0x0B | CFG | tel→saat | `{"callsign":"Onur","ops":"genel","wifi":{"ssid":"","pass":""},"mqtt":{"host":"","port":8883,"user":"","pass":""},"quakeMin":5.5}` — **kimlik bilgileri yalnız burada**, saat NVS'e yazar; kaynakta/logda yok. Alanlar kısmi olabilir |
| 0x0C | PTT_START | saat→tel | `{"cid":n,"mode":"reply|note|cmd","wa":"<wa id>","target":"<çağrı adı veya boş>"}` |
| 0x0D | PTT_DATA | saat→tel | ikili: IMA-ADPCM, 16 kHz mono, blok = 4B başlık (`predictor s16 LE, index u8, 0`) + 256 bayt kod; `seq` ardışık |
| 0x0E | PTT_END | saat→tel | `{"cid":n,"cancel":false}` → telefon STT (tr-TR) yapar; sonuç REPLY: `{"cid":n,"ok":true,"text":"…"}`; `mode=reply` ise telefon WhatsApp'a gönderir, `note` ise sohbet/`chat` olarak yollar (`target`), `cmd` ise yalnız metni döner (saat anahtar kelime eşler) |
| 0x0F | HEARTBEAT | iki yön | `{"bat":87,"up":123}` her 10 sn; 30 sn duyulmazsa bağlantı kopuk sayılır, yeniden bağlan |

## Saat → telefon komutları (type 0x03; hepsi `cid` taşır; cevap 0x04)
Mevcut: `ack`, `alert`, `chat`, `refresh`, `poi`, `shape`, `geofence` (bkz. WATCH.md; aynı cevaplar).
Yeni:
| Komut | Etki |
|---|---|
| `{"cmd":"media","op":"toggle\|play\|pause\|next\|prev\|volup\|voldown"}` | aktif `MediaController` transport/ses |
| `{"cmd":"camera","op":"shutter\|timer\|switch","sec":3}` | Samsung Kamera uzaktan (bkz. Android ajan notları) |
| `{"cmd":"wa_reply","id":"k1","text":"…"}` | `RemoteInput` ile bildirimden cevap |
| `{"cmd":"nav_open"}` | Google Maps'i öne al (yoksa hata) |
| `{"cmd":"quake_ack","id":".."}` | bilgilendirme |
| `{"cmd":"sync"}` | snapshot + gps + media + time yeniden gönder |

Cevap: `{"cid":n,"ok":true,"via":"mqtt|fsk|local"}` veya `{"cid":n,"ok":false,"error":"<Türkçe mesaj>"}`.

## Çağrı adı / Client ID
Telefon `CFG.callsign` yollar. Saat boşsa `SAAT-<MAC son 4>` kullanır. Büyük/küçük harf duyarsız eşleştirme; Client ID'ye
çevirirken Türkçe harfler `İ→I Ş→S Ğ→G Ü→U Ö→O Ç→C ı→i ş→s ğ→g ü→u ö→o ç→c`, boşluk `-`, `/ + #` → `-`, en çok 40 karakter
(Android `ManagedMqttConfig.clientIdFor` ile aynı kural + ASCII çevirisi). Chat metni ≤ 100 karakter.

## Hata davranışı
- Telefon yokken saat son snapshot'ı gösterir, "TELEFON YOK" rozeti; komutlar kuyruğa alınmaz (kullanıcıya hata).
- Saat 5 sn arayla reklam eder; bağlantı koparsa telefon üstel geri çekilmeyle (1→30 sn) yeniden bağlanır.
