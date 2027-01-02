#include "watch_data.h"
#include "cJSON.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>

EXT_RAM_BSS_ATTR wd_t g_wd;
static SemaphoreHandle_t s_mx;
extern const char *const WD_QUICK[17];

static char *wd_dup_json(const char *src, size_t len)
{
    if (!src || len == 0) return NULL;
    char *z = heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!z) z = malloc(len + 1);
    if (!z) return NULL;
    memcpy(z, src, len);
    z[len] = '\0';
    return z;
}

void wd_lock(void)   { xSemaphoreTake(s_mx, portMAX_DELAY); }
void wd_unlock(void) { xSemaphoreGive(s_mx); }
static int64_t mono_ms(void) { return esp_timer_get_time() / 1000; }

void wd_init(void)
{
    s_mx = xSemaphoreCreateMutex();
    memset(&g_wd, 0, sizeof g_wd);
    g_wd.shapes = heap_caps_calloc(WD_MAX_SHAPES, sizeof(wd_shape_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g_wd.shapes) g_wd.shapes = calloc(WD_MAX_SHAPES, sizeof(wd_shape_t));
    g_wd.cfg.mport = 8883; g_wd.cfg.quake_min = 5.5f;
    strcpy(g_wd.cfg.ops, "genel");
    g_wd.self.hdg = -1;
}

int64_t wd_now_ms(void)
{
    if (!g_wd.time_valid) return 0;
    return g_wd.sync_epoch_ms + (mono_ms() - g_wd.time_ms_at_sync);
}

/* ---------- yardımcılar ---------- */
static void cpy(char *d, size_t n, const char *s) { if (!s) s = ""; snprintf(d, n, "%s", s); }
static const char *jstr(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static double jnum(const cJSON *o, const char *k, double def) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : def; }
static bool jbool(const cJSON *o, const char *k, bool def) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def; }
static uint32_t hex_rgb(const char *s) { if (!s || s[0] != '#') return 0xFFFFFF; return (uint32_t)strtoul(s + 1, NULL, 16) & 0xFFFFFF; }
static double arr_num(const cJSON *a, int i) { const cJSON *v = cJSON_GetArrayItem(a, i); return cJSON_IsNumber(v) ? v->valuedouble : 0; }

double wd_distance_m(double la1, double lo1, double la2, double lo2)
{
    const double R = 6371000.0, d2r = M_PI / 180.0;
    double dla = (la2 - la1) * d2r, dlo = (lo2 - lo1) * d2r;
    double a = sin(dla / 2) * sin(dla / 2) + cos(la1 * d2r) * cos(la2 * d2r) * sin(dlo / 2) * sin(dlo / 2);
    return 2 * R * asin(sqrt(a));
}
double wd_bearing_deg(double la1, double lo1, double la2, double lo2)
{
    const double d2r = M_PI / 180.0;
    double y = sin((lo2 - lo1) * d2r) * cos(la2 * d2r);
    double x = cos(la1 * d2r) * sin(la2 * d2r) - sin(la1 * d2r) * cos(la2 * d2r) * cos((lo2 - lo1) * d2r);
    double b = atan2(y, x) / d2r;
    return fmod(b + 360.0, 360.0);
}

/* Türkçe -> ASCII, boşluk/ayraç -> '-', en çok 40 (ManagedMqttConfig.clientIdFor + ASCII) */
void wd_norm_callsign(const char *in, char *out, size_t n)
{
    static const struct { const char *u; char a; } M[] = {
        {"\xC4\xB0",'I'},{"\xC5\x9E",'S'},{"\xC4\x9E",'G'},{"\xC3\x9C",'U'},{"\xC3\x96",'O'},{"\xC3\x87",'C'},
        {"\xC4\xB1",'i'},{"\xC5\x9F",'s'},{"\xC4\x9F",'g'},{"\xC3\xBC",'u'},{"\xC3\xB6",'o'},{"\xC3\xA7",'c'} };
    size_t o = 0;
    if (!n) return;
    while (in && *in && o + 1 < n && o < 40) {
        unsigned char c = (unsigned char)*in; char r = 0; int adv = 1;
        if (c >= 0x80) {
            for (unsigned k = 0; k < sizeof M / sizeof M[0]; k++) if (!strncmp(in, M[k].u, 2)) { r = M[k].a; adv = 2; break; }
            if (!r) { in++; continue; }          /* tanınmayan çok baytlı karakter: at */
        } else if (c < 0x20 || c == 0x7F) { in++; continue; }
        else if (c == ' ' || c == '\t' || c == '/' || c == '+' || c == '#') r = '-';
        else r = (char)c;
        out[o++] = r; in += adv;
    }
    out[o] = 0;
}
bool wd_same_user(const char *a, const char *b)
{
    char x[48], y[48]; wd_norm_callsign(a, x, sizeof x); wd_norm_callsign(b, y, sizeof y);
    return x[0] && strcasecmp(x, y) == 0;
}
void wd_make_client_id(char *out, size_t n, const uint8_t mac[6])
{
    wd_norm_callsign(g_wd.cfg.callsign, out, n);
    if (!out[0]) snprintf(out, n, "SAAT-%02X%02X", mac[4], mac[5]);   /* boş çağrı adı: cihaza özgü (çakışma yok) */
}

/* ---------- snapshot ---------- */
static void fill_item(wd_item_t *d, const cJSON *it)
{
    memset(d, 0, sizeof *d);
    cpy(d->id, sizeof d->id, jstr(it, "id")); cpy(d->sender, sizeof d->sender, jstr(it, "sender"));
    cpy(d->target, sizeof d->target, jstr(it, "target")); cpy(d->text, sizeof d->text, jstr(it, "text"));
    const char *k = jstr(it, "kind");
    d->kind = !k ? WI_CHAT : !strcmp(k, "dm") ? WI_DM : !strcmp(k, "alert") ? WI_ALERT : !strcmp(k, "ack") ? WI_ACK : !strcmp(k, "quick") ? WI_QUICK : WI_CHAT;
    d->ts = (int64_t)jnum(it, "ts", 0); d->mine = jbool(it, "mine", false); d->needs_ack = jbool(it, "needsAck", false); d->acked = jbool(it, "acked", false);
    const char *sv = jstr(it, "severity"); d->critical = sv && !strcmp(sv, "CRITICAL");
    const char *t = jstr(it, "tick");
    d->tick = !t ? TK_NONE : !strcmp(t, "pending") ? TK_PENDING : !strcmp(t, "sent") ? TK_SENT : !strcmp(t, "delivered") ? TK_DELIVERED : !strcmp(t, "acked") ? TK_ACKED : TK_NONE;
}

static void parse_items(const cJSON *arr)
{
    g_wd.n_items = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (g_wd.n_items >= WD_MAX_ITEMS) break;
        fill_item(&g_wd.items[g_wd.n_items++], it);
    }
}

static void parse_map(const cJSON *m)
{
    const cJSON *self = cJSON_GetObjectItemCaseSensitive(m, "self");
    if (self && !g_wd.self.rx_ms) {              /* BLE GPS (0x05) varsa onu tercih et */
        g_wd.self.valid = true; g_wd.self.lat = jnum(self, "lat", 0); g_wd.self.lon = jnum(self, "lon", 0); g_wd.self.ts = (int64_t)jnum(self, "ts", 0);
    }
    const cJSON *g = cJSON_GetObjectItemCaseSensitive(m, "geofence");
    memset(&g_wd.geo, 0, sizeof g_wd.geo);
    if (g) {
        g_wd.geo.active = jbool(g, "active", false); g_wd.geo.sector_id = (int)jnum(g, "sectorId", 0);
        cpy(g_wd.geo.title, sizeof g_wd.geo.title, jstr(g, "title"));
        const char *s = jstr(g, "status");
        g_wd.geo.status = !s ? 0 : !strcmp(s, "INSIDE") ? 2 : !strcmp(s, "OUTSIDE") ? 3 : !strcmp(s, "UNKNOWN") ? 1 : 0;
        g_wd.geo.dist_m = (float)jnum(g, "distM", 0); g_wd.geo.return_deg = (float)jnum(g, "returnDeg", 0);
    }
    g_wd.n_shapes = 0;
    const cJSON *it;
    if (g_wd.shapes) {
        cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(m, "sectors")) {
            if (g_wd.n_shapes >= WD_MAX_SHAPES) break;
            wd_shape_t *s = &g_wd.shapes[g_wd.n_shapes++]; memset(s, 0, sizeof *s);
            snprintf(s->id, sizeof s->id, "s%d", (int)jnum(it, "id", 0)); cpy(s->title, sizeof s->title, jstr(it, "title")); s->rgb = hex_rgb(jstr(it, "color")); s->kind = 0;
            const cJSON *p;
            cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(it, "pts")) {
                if (s->n >= WD_SHAPE_PTS) break;
                s->pts[s->n][0] = (float)arr_num(p, 0); s->pts[s->n][1] = (float)arr_num(p, 1); s->n++;
            }
        }
        cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(m, "bearings")) {
            if (g_wd.n_shapes >= WD_MAX_SHAPES) break;
            wd_shape_t *s = &g_wd.shapes[g_wd.n_shapes++]; memset(s, 0, sizeof *s);
            snprintf(s->id, sizeof s->id, "b%d", (int)jnum(it, "id", 0)); cpy(s->title, sizeof s->title, jstr(it, "title")); s->rgb = hex_rgb(jstr(it, "color")); s->kind = 2;
            const cJSON *f = cJSON_GetObjectItemCaseSensitive(it, "from"), *t = cJSON_GetObjectItemCaseSensitive(it, "to");
            if (f && t) { s->pts[0][0] = (float)arr_num(f, 0); s->pts[0][1] = (float)arr_num(f, 1); s->pts[1][0] = (float)arr_num(t, 0); s->pts[1][1] = (float)arr_num(t, 1); s->n = 2; }
        }
    }
    g_wd.n_poi = 0;
    cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(m, "pois")) {
        if (g_wd.n_poi >= WD_MAX_POI) break;
        wd_poi_t *p = &g_wd.poi[g_wd.n_poi++]; memset(p, 0, sizeof *p);
        snprintf(p->id, sizeof p->id, "%d", (int)jnum(it, "id", 0)); cpy(p->title, sizeof p->title, jstr(it, "title")); cpy(p->icon, sizeof p->icon, jstr(it, "icon"));
        cpy(p->sender, sizeof p->sender, jstr(it, "sender")); p->lat = jnum(it, "lat", 0); p->lon = jnum(it, "lon", 0); p->ts = (int64_t)jnum(it, "ts", 0);
    }
    g_wd.n_people = 0;
    cJSON_ArrayForEach(it, cJSON_GetObjectItemCaseSensitive(m, "team")) {
        if (g_wd.n_people >= WD_MAX_PEOPLE) break;
        wd_person_t *p = &g_wd.people[g_wd.n_people++]; memset(p, 0, sizeof *p);
        cpy(p->name, sizeof p->name, jstr(it, "name")); p->lat = jnum(it, "lat", 0); p->lon = jnum(it, "lon", 0); p->ts = (int64_t)jnum(it, "ts", 0);
        p->hdg = -1; p->bat = -1;
    }
}

static void on_snapshot(const cJSON *r)
{
    g_wd.snapshot_valid = true; g_wd.snapshot_ms = mono_ms();
    g_wd.share_location = jbool(r, "shareLocation", false); g_wd.unread = (int)jnum(r, "unread", 0);
    g_wd.online_count = (int)jnum(r, "onlineCount", 0);
    cpy(g_wd.my_name, sizeof g_wd.my_name, jstr(r, "name")); cpy(g_wd.transport, sizeof g_wd.transport, jstr(r, "transport"));
    parse_items(cJSON_GetObjectItemCaseSensitive(r, "items"));
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(r, "map");
    if (m) parse_map(m);
    int64_t now = (int64_t)jnum(r, "nowMs", 0);
    const cJSON *on;
    cJSON_ArrayForEach(on, cJSON_GetObjectItemCaseSensitive(r, "online")) {
        const char *nm = jstr(on, "name"); double ls = jnum(on, "lastSeenMs", 0);
        for (int i = 0; i < g_wd.n_people; i++)
            if (nm && wd_same_user(nm, g_wd.people[i].name)) g_wd.people[i].online = ls > 0 && now - (int64_t)ls < 5 * 60 * 1000;
    }
}

/* ---------- BLE tipleri ---------- */
void wd_on_ble(uint8_t type, const uint8_t *body, size_t len)
{
    if (type == 0x0F || type == 0x04 || type == 0x03) return;   /* heartbeat/reply: bağlantı katmanı işler */
    char *z = wd_dup_json((const char *)body, len); if (!z) return;
    cJSON *r = cJSON_Parse(z); free(z);
    if (!r) return;
    wd_lock();
    switch (type) {
    case 0x01: on_snapshot(r); break;
    case 0x02: {                                              /* tek yeni öğe: listenin başına */
        wd_item_t first; fill_item(&first, r);
        for (int i = 0; i < g_wd.n_items; i++) if (!strcmp(g_wd.items[i].id, first.id)) { g_wd.items[i] = first; goto ev_done; }
        if (g_wd.n_items == WD_MAX_ITEMS) g_wd.n_items--;
        memmove(&g_wd.items[1], &g_wd.items[0], g_wd.n_items * sizeof(wd_item_t));
        g_wd.items[0] = first; g_wd.n_items++; g_wd.unread++;
    ev_done: break; }
    case 0x05:
        g_wd.self.valid = true; g_wd.self.lat = jnum(r, "lat", 0); g_wd.self.lon = jnum(r, "lon", 0); g_wd.self.acc = (float)jnum(r, "acc", 0);
        g_wd.self.spd = (float)jnum(r, "spd", 0); g_wd.self.alt = (float)jnum(r, "alt", 0);
        g_wd.self.has_hdg = cJSON_GetObjectItemCaseSensitive(r, "hdg") != NULL; g_wd.self.hdg = (float)jnum(r, "hdg", -1);
        g_wd.self.ts = (int64_t)jnum(r, "ts", 0); g_wd.self.rx_ms = (uint32_t)mono_ms();
        break;
    case 0x06:
        g_wd.nav.active = jbool(r, "active", false);
        if (g_wd.nav.active) {
            cpy(g_wd.nav.arrow, sizeof g_wd.nav.arrow, jstr(r, "arrow")); cpy(g_wd.nav.dist, sizeof g_wd.nav.dist, jstr(r, "dist"));
            cpy(g_wd.nav.street, sizeof g_wd.nav.street, jstr(r, "street")); cpy(g_wd.nav.eta, sizeof g_wd.nav.eta, jstr(r, "eta"));
            cpy(g_wd.nav.remain, sizeof g_wd.nav.remain, jstr(r, "remain"));
        }
        break;
    case 0x07: {
        const char *id = jstr(r, "id"); if (!id) break;
        int at = -1; for (int i = 0; i < g_wd.n_wa; i++) if (!strcmp(g_wd.wa[i].id, id)) at = i;
        if (jbool(r, "gone", false)) {
            if (at >= 0) { memmove(&g_wd.wa[at], &g_wd.wa[at + 1], (g_wd.n_wa - at - 1) * sizeof(wd_wa_t)); g_wd.n_wa--; }
            break;
        }
        if (at < 0) {
            if (g_wd.n_wa == WD_MAX_WA) g_wd.n_wa--;
            memmove(&g_wd.wa[1], &g_wd.wa[0], g_wd.n_wa * sizeof(wd_wa_t)); g_wd.n_wa++; at = 0;
        }
        wd_wa_t *w = &g_wd.wa[at];
        cpy(w->id, sizeof w->id, id); cpy(w->from, sizeof w->from, jstr(r, "from")); cpy(w->text, sizeof w->text, jstr(r, "text"));
        w->ts = (int64_t)jnum(r, "ts", 0); w->group = jbool(r, "group", false);
        break; }
    case 0x08:
        g_wd.media.active = jbool(r, "active", true); g_wd.media.playing = jbool(r, "playing", false);
        cpy(g_wd.media.title, sizeof g_wd.media.title, jstr(r, "title")); cpy(g_wd.media.artist, sizeof g_wd.media.artist, jstr(r, "artist"));
        cpy(g_wd.media.app, sizeof g_wd.media.app, jstr(r, "app")); g_wd.media.vol = (int)jnum(r, "vol", 0);
        break;
    case 0x09:
        g_wd.quake.pending = true; cpy(g_wd.quake.id, sizeof g_wd.quake.id, jstr(r, "id")); g_wd.quake.mag = (float)jnum(r, "mag", 0);
        cpy(g_wd.quake.place, sizeof g_wd.quake.place, jstr(r, "place")); g_wd.quake.lat = jnum(r, "lat", 0); g_wd.quake.lon = jnum(r, "lon", 0);
        g_wd.quake.depth = (float)jnum(r, "depth", -1); g_wd.quake.ts = (int64_t)jnum(r, "ts", 0); cpy(g_wd.quake.src, sizeof g_wd.quake.src, jstr(r, "src"));
        break;
    case 0x0A: {
        int64_t ms = (int64_t)jnum(r, "ms", 0);
        if (ms > 1735689600000LL) {
            g_wd.sync_epoch_ms = ms; g_wd.time_ms_at_sync = mono_ms(); g_wd.time_valid = true;
            struct timeval tv = { .tv_sec = (time_t)(ms / 1000), .tv_usec = (suseconds_t)((ms % 1000) * 1000) };
            settimeofday(&tv, NULL);
        }
        break; }
    case 0x0B: {
        const char *s;
        if ((s = jstr(r, "callsign"))) cpy(g_wd.cfg.callsign, sizeof g_wd.cfg.callsign, s);
        if ((s = jstr(r, "ops")) && *s) cpy(g_wd.cfg.ops, sizeof g_wd.cfg.ops, s);
        g_wd.cfg.quake_min = (float)jnum(r, "quakeMin", g_wd.cfg.quake_min);
        const cJSON *w = cJSON_GetObjectItemCaseSensitive(r, "wifi"), *q = cJSON_GetObjectItemCaseSensitive(r, "mqtt");
        if (w) { cpy(g_wd.cfg.ssid, sizeof g_wd.cfg.ssid, jstr(w, "ssid")); cpy(g_wd.cfg.wpass, sizeof g_wd.cfg.wpass, jstr(w, "pass")); }
        if (q) {
            cpy(g_wd.cfg.mhost, sizeof g_wd.cfg.mhost, jstr(q, "host")); g_wd.cfg.mport = (int)jnum(q, "port", 8883);
            cpy(g_wd.cfg.muser, sizeof g_wd.cfg.muser, jstr(q, "user")); cpy(g_wd.cfg.mpass, sizeof g_wd.cfg.mpass, jstr(q, "pass"));
        }
        break; }
    case 0x0C: {
        const cJSON *tp = cJSON_GetObjectItemCaseSensitive(r, "temp");
        if (cJSON_IsNumber(tp)) {
            double td = tp->valuedouble * 10.0;
            g_wd.weather.temp_x10 = (int16_t)(td >= 0.0 ? td + 0.5 : td - 0.5);
            g_wd.weather.code = (uint8_t)jnum(r, "code", 0);
            g_wd.weather.is_day = jbool(r, "is_day", true);
            g_wd.weather.ts = (int64_t)jnum(r, "ts", (double)wd_now_ms());
            g_wd.weather.valid = true;
        }
        break; }
    default: break;
    }
    g_wd.rev++;
    wd_unlock();
    cJSON_Delete(r);
}

/* ---------- MQTT (bağımsız Wi-Fi) ---------- */
static wd_person_t *person_slot(const char *name)
{
    for (int i = 0; i < g_wd.n_people; i++) if (wd_same_user(g_wd.people[i].name, name)) return &g_wd.people[i];
    if (g_wd.n_people < WD_MAX_PEOPLE) {
        wd_person_t *p = &g_wd.people[g_wd.n_people++]; memset(p, 0, sizeof *p);
        cpy(p->name, sizeof p->name, name); p->hdg = -1; p->bat = -1; return p;
    }
    return NULL;
}
static void push_item(const wd_item_t *src)
{
    for (int i = 0; i < g_wd.n_items; i++) if (!strcmp(g_wd.items[i].id, src->id)) return;     /* tekilleştirme */
    if (g_wd.n_items == WD_MAX_ITEMS) g_wd.n_items--;
    memmove(&g_wd.items[1], &g_wd.items[0], g_wd.n_items * sizeof(wd_item_t));
    g_wd.items[0] = *src; g_wd.n_items++; g_wd.unread++;
}

void wd_on_mqtt(const char *topic, const char *json, size_t len)
{
    (void)topic;
    char *z = wd_dup_json(json, len); if (!z) return;
    cJSON *r = cJSON_Parse(z); free(z);
    if (!r) return;
    if ((int)jnum(r, "v", 0) != 1) { cJSON_Delete(r); return; }
    const char *type = jstr(r, "type"), *sender = jstr(r, "sender"), *id = jstr(r, "id");
    if (!type || !sender || !id) { cJSON_Delete(r); return; }
    wd_lock();
    bool mine = g_wd.cfg.callsign[0] && wd_same_user(sender, g_wd.cfg.callsign);
    if (!strcmp(type, "pos")) {
        wd_person_t *p = person_slot(sender);
        if (p && !mine) {
            p->lat = jnum(r, "lat", 0); p->lon = jnum(r, "lon", 0); p->ts = (int64_t)jnum(r, "ts", 0);
            p->spd = (float)(jnum(r, "spd", 0) * 3.6); p->alt = (float)jnum(r, "alt", 0); p->hdg = (float)jnum(r, "hdg", -1);
            p->bat = (int8_t)jnum(r, "bat", -1); p->online = true;
        }
    } else if (!strcmp(type, "poi")) {
        int at = -1; for (int i = 0; i < g_wd.n_poi; i++) if (!strcmp(g_wd.poi[i].id, id)) at = i;
        if (at < 0 && g_wd.n_poi < WD_MAX_POI) at = g_wd.n_poi++;
        if (at >= 0) {
            wd_poi_t *p = &g_wd.poi[at];
            cpy(p->id, sizeof p->id, id); cpy(p->icon, sizeof p->icon, jstr(r, "icon")); cpy(p->title, sizeof p->title, jstr(r, "title"));
            cpy(p->note, sizeof p->note, jstr(r, "note")); cpy(p->sender, sizeof p->sender, sender);
            p->lat = jnum(r, "lat", 0); p->lon = jnum(r, "lon", 0); p->ts = (int64_t)jnum(r, "ts", 0);
        }
    } else if (!strcmp(type, "shape")) {
        if (!g_wd.shapes) goto mqtt_done;
        int at = -1; for (int i = 0; i < g_wd.n_shapes; i++) if (!strcmp(g_wd.shapes[i].id, id)) at = i;
        if (at < 0 && g_wd.n_shapes < WD_MAX_SHAPES) at = g_wd.n_shapes++;
        if (at >= 0) {
            wd_shape_t *s = &g_wd.shapes[at]; memset(s, 0, sizeof *s);
            cpy(s->id, sizeof s->id, id); cpy(s->title, sizeof s->title, jstr(r, "title"));
            const char *k = jstr(r, "kind");
            s->kind = (k && !strcmp(k, "POLYGON")) ? 0 : (k && !strcmp(k, "BEARING_ARROW")) ? 2 : 1;
            s->rgb = (uint32_t)(int64_t)jnum(r, "color", 0xFFFFFF) & 0xFFFFFF;
            const cJSON *p;
            cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(r, "pts")) {
                if (s->n >= WD_SHAPE_PTS) break;
                s->pts[s->n][0] = (float)arr_num(p, 0); s->pts[s->n][1] = (float)arr_num(p, 1); s->n++;
            }
        }
    } else if (!strcmp(type, "alert") || !strcmp(type, "ack") || !strcmp(type, "msg") || !strcmp(type, "chat")) {
        wd_item_t it; memset(&it, 0, sizeof it);
        snprintf(it.id, sizeof it.id, "r:%.4s:%.20s", type, id);
        cpy(it.sender, sizeof it.sender, sender); cpy(it.target, sizeof it.target, jstr(r, "target"));
        it.ts = (int64_t)jnum(r, "ts", 0); it.mine = mine;
        if (!strcmp(type, "alert")) {
            it.kind = WI_ALERT; cpy(it.text, sizeof it.text, jstr(r, "msg"));
            const char *sv = jstr(r, "severity"); it.critical = sv && !strcmp(sv, "CRITICAL"); it.needs_ack = !mine;
        } else if (!strcmp(type, "ack")) { it.kind = WI_ACK; cpy(it.text, sizeof it.text, "Uyar\xC4\xB1 al\xC4\xB1nd\xC4\xB1"); }
        else if (!strcmp(type, "msg")) { it.kind = WI_QUICK; int m = (int)jnum(r, "msgId", 0); cpy(it.text, sizeof it.text, (m >= 0 && m < 17) ? WD_QUICK[m] : ""); }
        else { it.kind = it.target[0] ? WI_DM : WI_CHAT; cpy(it.text, sizeof it.text, jstr(r, "text")); }
        bool foreign_dm = it.target[0] && !mine && g_wd.cfg.callsign[0] && !wd_same_user(it.target, g_wd.cfg.callsign);
        if (!foreign_dm) push_item(&it);            /* başkasına giden özel mesajı gösterme */
    }
    g_wd.rev++;
mqtt_done:
    wd_unlock();
    cJSON_Delete(r);
}

/* PacketCodec.QUICK_MESSAGES ile birebir (indeks = id) */
const char *const WD_QUICK[17] = {
    "Anla\xC5\x9F\xC4\xB1ld\xC4\xB1", "Olumsuz", "\xC4\xB0yiyim", "Son mesaj iptal", "Yan\xC4\xB1ma gel", "Toplan\xC4\xB1yoruz",
    "Sekt\xC3\xB6r sonunda bekle", "BoO'ya d\xC3\xB6n", "Ara\xC3\xA7 ba\xC5\x9F\xC4\xB1na d\xC3\xB6n", "Yolu kaybettim", "Geri d\xC3\xB6n\xC3\xBCyorum",
        "Telsiz \xC3\xA7" "ekmiyor", "Seni duyuyorum", "Anonsum geliyor mu?", "\xC4\xB0pucu/Kan\xC4\xB1t bulundu", "Kay\xC4\xB1p ki\xC5\x9Fi bulundu", "Yaral\xC4\xB1 var!" };

/* 24 saatten eski mesaj/kayit temizligi (saat senkron degilse atla) */
void wd_cleanup_24h(void)
{
    int64_t now = wd_now_ms(); if (!now) return;
    int64_t lim = now - 24LL * 3600 * 1000;
    wd_lock();
    int k = 0;
    for (int i = 0; i < g_wd.n_items; i++) if (g_wd.items[i].ts == 0 || g_wd.items[i].ts >= lim) g_wd.items[k++] = g_wd.items[i];
    if (k != g_wd.n_items) { g_wd.n_items = k; g_wd.rev++; }
    wd_unlock();
}
