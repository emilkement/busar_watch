#pragma once
#include <stdint.h>
/* Iz kaydi: seyreltilmis (>=15 sn veya >=15 m) noktalar /spiffs/track.csv'ye eklenir;
 * gpx_close() bunlardan /spiffs/track.gpx ve /spiffs/track.kml uretir (kapanista). */
void gpx_init(void);
void gpx_log(double lat, double lon, float alt, int64_t ts_ms);
void gpx_close(void);
