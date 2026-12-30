#include "rs32_20.h"
#include <string.h>

static int expt[512], logt[256], gen[RS_PARITY + 1];
static bool s_ready;

static int mul(int a, int b) { return (a == 0 || b == 0) ? 0 : expt[logt[a] + logt[b]]; }
static int dvv(int a, int b) { return a == 0 ? 0 : expt[(logt[a] - logt[b] + 255) % 255]; }

void rs_init(void)
{
    if (s_ready) return;
    int x = 1;
    for (int i = 0; i < 255; i++) { expt[i] = x; logt[x] = i; x <<= 1; if (x & 0x100) x ^= 0x11D; }
    for (int i = 255; i < 512; i++) expt[i] = expt[i - 255];
    /* generator = Π (x + α^i), i=0..11; gen[] artan derece sırası (gen[0] sabit terim) */
    memset(gen, 0, sizeof gen); gen[0] = 1; int deg = 0;
    for (int i = 0; i < RS_PARITY; i++) {
        int root = expt[i], next[RS_PARITY + 1] = { 0 };
        for (int k = 0; k <= deg; k++) { next[k + 1] ^= gen[k]; next[k] ^= mul(gen[k], root); }
        deg++; memcpy(gen, next, sizeof gen);
    }
    s_ready = true;
}

void rs_encode_block(const uint8_t data[RS_DATA], uint8_t out[RS_BLOCK])
{
    memcpy(out, data, RS_DATA);
    int rem[RS_PARITY] = { 0 };
    for (int i = 0; i < RS_DATA; i++) {
        int fb = data[i] ^ rem[RS_PARITY - 1];
        for (int j = RS_PARITY - 1; j >= 1; j--) rem[j] = rem[j - 1] ^ mul(gen[j], fb);
        rem[0] = mul(gen[0], fb);
    }
    for (int j = 0; j < RS_PARITY; j++) out[RS_DATA + j] = (uint8_t)rem[RS_PARITY - 1 - j];
}

static void syndromes(const uint8_t *cw, int *s)
{
    for (int j = 0; j < RS_PARITY; j++) { int acc = 0, root = expt[j]; for (int p = 0; p < RS_BLOCK; p++) acc = mul(acc, root) ^ cw[p]; s[j] = acc; }
}
static int peval(const int *poly, int n, int x) { int acc = 0; for (int i = n - 1; i >= 0; i--) acc = mul(acc, x) ^ poly[i]; return acc; }
static int pdeg(const int *p, int n) { for (int i = n - 1; i >= 0; i--) if (p[i]) return i; return 0; }

bool rs_decode_block(const uint8_t in[RS_BLOCK], uint8_t out[RS_DATA])
{
    int syn[RS_PARITY]; syndromes(in, syn);
    bool clean = true; for (int i = 0; i < RS_PARITY; i++) if (syn[i]) clean = false;
    if (clean) { memcpy(out, in, RS_DATA); return true; }

    int errloc[RS_PARITY + 2] = { 1 }, oldloc[RS_PARITY + 2] = { 1 };
    int nerr = 1, nold = 1, l = 0, m = 1, b = 1;
    for (int n = 0; n < RS_PARITY; n++) {
        int disc = syn[n];
        for (int i = 1; i <= l; i++) if (i < nerr) disc ^= mul(errloc[i], syn[n - i]);
        if (disc == 0) { m++; continue; }
        int scale = dvv(disc, b), shifted[RS_PARITY + 2] = { 0 }, nsh = nold + m;
        if (nsh > RS_PARITY + 2) return false;
        for (int i = 0; i < nold; i++) shifted[i + m] = mul(oldloc[i], scale);
        int newloc[RS_PARITY + 2] = { 0 }, nn = nerr > nsh ? nerr : nsh;
        for (int i = 0; i < nerr; i++) newloc[i] ^= errloc[i];
        for (int i = 0; i < nsh; i++) newloc[i] ^= shifted[i];
        if (2 * l <= n) { l = n + 1 - l; memcpy(oldloc, errloc, sizeof oldloc); nold = nerr; b = disc; m = 1; } else m++;
        memcpy(errloc, newloc, sizeof errloc); nerr = nn;
    }
    int ne = pdeg(errloc, RS_PARITY + 2);
    if (ne != l || ne == 0 || ne > RS_PARITY / 2) return false;

    int pos[RS_PARITY / 2], found = 0;
    for (int p = 0; p < RS_BLOCK; p++) {
        int power = RS_BLOCK - 1 - p, xinv = power == 0 ? 1 : expt[255 - power];
        if (peval(errloc, RS_PARITY + 2, xinv) == 0) { if (found >= ne) return false; pos[found++] = p; }
    }
    if (found != ne) return false;

    int eval_full[2 * RS_PARITY + 2] = { 0 };       /* syndromes * errloc */
    for (int i = 0; i < RS_PARITY; i++) { if (!syn[i]) continue; for (int j = 0; j < RS_PARITY + 2; j++) eval_full[i + j] ^= mul(syn[i], errloc[j]); }
    int eval[RS_PARITY]; for (int i = 0; i < RS_PARITY; i++) eval[i] = eval_full[i];
    int deriv[RS_PARITY / 2 * 2 + 2] = { 0 };
    for (int i = 1; i <= ne; i += 2) deriv[i - 1] = errloc[i];

    uint8_t cor[RS_BLOCK]; memcpy(cor, in, RS_BLOCK);
    for (int i = 0; i < ne; i++) {
        int p = pos[i], power = RS_BLOCK - 1 - p, x = expt[power], xinv = power == 0 ? 1 : expt[255 - power];
        int den = peval(deriv, ne > 0 ? ne : 1, xinv); if (den == 0) return false;
        int num = mul(x, peval(eval, RS_PARITY, xinv));
        cor[p] ^= (uint8_t)dvv(num, den);
    }
    int v[RS_PARITY]; syndromes(cor, v);
    for (int i = 0; i < RS_PARITY; i++) if (v[i]) return false;
    memcpy(out, cor, RS_DATA); return true;
}

void rs_interleave(const uint8_t *blocks, int n, uint8_t *out)
{
    if (n == 1) { memcpy(out, blocks, RS_BLOCK); return; }
    int idx = 0;
    for (int col = 0; col < RS_BLOCK; col++) for (int b = 0; b < n; b++) out[idx++] = blocks[b * RS_BLOCK + col];
}
void rs_deinterleave(const uint8_t *in, int n, uint8_t *blocks)
{
    if (n == 1) { memcpy(blocks, in, RS_BLOCK); return; }
    int idx = 0;
    for (int col = 0; col < RS_BLOCK; col++) for (int b = 0; b < n; b++) blocks[b * RS_BLOCK + col] = in[idx++];
}
