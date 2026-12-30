#pragma once
#include <stdint.h>
void     battery_init(void);
uint32_t battery_read_mv(void);           /* VBAT (mV), 8 örnek ortalaması */
uint8_t  battery_percent_from_mv(uint32_t mv);  /* tek hücre LiPo eğrisi, 0..100 */
