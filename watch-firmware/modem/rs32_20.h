#pragma once
#include <stdbool.h>
#include <stdint.h>
/* ReedSolomon.kt portu: RS(32,20), GF(2^8) 0x11D, alfa=2, en çok 6 bayt düzeltme. */
#define RS_BLOCK 32
#define RS_DATA 20
#define RS_PARITY 12
void rs_init(void);
void rs_encode_block(const uint8_t data[RS_DATA], uint8_t out[RS_BLOCK]);
bool rs_decode_block(const uint8_t in[RS_BLOCK], uint8_t out[RS_DATA]);          /* false: düzeltilemedi */
/* blok sayısı n; interleaved uzunluk n*32. n==1: aynen kopyala */
void rs_interleave(const uint8_t *blocks, int n, uint8_t *out);                   /* blocks: n*32 ardışık */
void rs_deinterleave(const uint8_t *in, int n, uint8_t *blocks);
