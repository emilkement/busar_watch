#pragma once
#include <stddef.h>
#include <stdint.h>
/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, refin/refout yok, xorout 0 (PacketCodec.kt ile aynı) */
uint16_t crc16_ccitt_false(const uint8_t *d, size_t n);
