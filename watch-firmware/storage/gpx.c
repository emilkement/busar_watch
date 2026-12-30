#include "gpx.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_spiffs.h"
#include "watch_data.h"

static const char *TAG = "gpx";
#define SPIFFS_BASE_PATH       "/spiffs"
#define SPIFFS_PARTITION_LABEL "storage"
#define SPIFFS_MAX_FILES       5
#define CSV SPIFFS_BASE_PATH "/track.csv"
static bool s_ok; static double s_la, s_lo; static int64_t s_ts; static int s_n;
#define MAX_PTS 6000

static bool gpx_mount_spiffs(void)
{
    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, SPIFFS_PARTITION_LABEL);
    if (!part) {
        ESP_LOGW(TAG, "SPIFFS partition '%s' bulunamadi; baglama atlandi", SPIFFS_PARTITION_LABEL);
        return false;
    }

    esp_vfs_spiffs_conf_t conf = {
        .base_path = SPIFFS_BASE_PATH,
        .partition_label = SPIFFS_PARTITION_LABEL,
        .max_files = SPIFFS_MAX_FILES,
        .format_if_mount_failed = true,
    };
    esp_err_t err = esp_vfs_spiffs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS baglanamadi (%s); iz kaydi devre disi", esp_err_to_name(err));
        return false;
    }
    return true;
}

void gpx_init(void) { s_ok = gpx_mount_spiffs(); if (!s_ok) ESP_LOGW(TAG, "SPIFFS yok"); }

void gpx_log(double lat, double lon, float alt, int64_t ts)
{
    if (!s_ok || s_n >= MAX_PTS) return;
    if (s_ts && ts - s_ts < 15000 && wd_distance_m(s_la, s_lo, lat, lon) < 15) return;
    FILE *f = fopen(CSV, "a"); if (!f) return;
    fprintf(f, "%.6f,%.6f,%.0f,%lld\n", lat, lon, alt, (long long)ts); fclose(f);
    s_la = lat; s_lo = lon; s_ts = ts ? ts : 1; s_n++;
}

static void iso(int64_t ms, char *o, size_t n) { time_t t = (time_t)(ms / 1000); struct tm tm; gmtime_r(&t, &tm); strftime(o, n, "%Y-%m-%dT%H:%M:%SZ", &tm); }

void gpx_close(void)
{
    if (!s_ok) return;
    FILE *in = fopen(CSV, "r"); if (!in) return;
    FILE *g = fopen("/spiffs/track.gpx", "w"), *k = fopen("/spiffs/track.kml", "w");
    if (g) fputs("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<gpx version=\"1.1\" creator=\"BUSAR Watch\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><name>BUSAR</name><trkseg>\n", g);
    if (k) fputs("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document><Placemark><name>BUSAR</name><LineString><coordinates>\n", k);
    char line[96]; double la, lo, al; long long ts;
    while (fgets(line, sizeof line, in)) {
        if (sscanf(line, "%lf,%lf,%lf,%lld", &la, &lo, &al, &ts) != 4) continue;
        char t[24]; iso(ts, t, sizeof t);
        if (g) fprintf(g, "<trkpt lat=\"%.6f\" lon=\"%.6f\"><ele>%.0f</ele><time>%s</time></trkpt>\n", la, lo, al, t);
        if (k) fprintf(k, "%.6f,%.6f,%.0f\n", lo, la, al);
    }
    if (g) { fputs("</trkseg></trk></gpx>\n", g); fclose(g); }
    if (k) { fputs("</coordinates></LineString></Placemark></Document></kml>\n", k); fclose(k); }
    fclose(in);
}
