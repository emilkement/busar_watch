#pragma once
#include <stdint.h>
#include <stdbool.h>
void     battery_init(void);
uint32_t battery_read_mv(void);           /* VBAT (mV), 8 örnek ortalaması */
uint8_t  battery_percent_from_mv(uint32_t mv);  /* tek hücre LiPo eğrisi, 0..100 */
bool     battery_usb_connected(void);     /* USB SOF çerçeve sayacı ilerliyorsa true */
bool     battery_is_charging(void);       /* USB aktif veya voltaj yükselme / >=4215 mV */
