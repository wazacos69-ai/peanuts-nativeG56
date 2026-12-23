// BCn blocks re-encoded as ETC2 / EAC blocks, for GPUs with ETC2 but no BCn (PowerVR, Mali).
// Without this the replay holds every BC texture decoded (vka_bcdec.h): BC1 as RGBA8 is 8 times the memory and texture bandwidth of the game's own blocks,
// BC3 / BC5 / BC7 4 times. An ETC2 / EAC block is the size of the BC block it replaces (BC1, BC4: 8 bytes; BC2, BC3, BC5, BC7: 16), so a level keeps the
// storage's own size and is copied like a native compressed one. The price: the CPU encodes once at upload, and the picture loses a little (it is lossy).
//   BC1 (RGB and RGBA) -> ETC2 RGB8A1 (both, so a view of one as the other stays legal)   BC2, BC3, BC7 -> ETC2 RGBA8 (EAC alpha + colour)
//   BC4 -> EAC R11 (UNORM / SNORM)                                                         BC5 -> EAC RG11 (UNORM / SNORM)
// Pure C: no Vulkan, no globals. Block layouts: Khronos Data Format Specification, sections "ETC1", "ETC2" and "EAC".
#ifndef VKA_ETC2_H
#define VKA_ETC2_H
#include "vka_bcdec.h"

static const int etc_mod_small[8] = {2, 5, 9, 13, 18, 24, 33, 47};
static const int etc_mod_large[8] = {8, 17, 29, 42, 60, 80, 106, 183};
static const int8_t eac_tab[16][8] = {
    {-3, -6, -9, -15, 2, 5, 8, 14}, {-3, -7, -10, -13, 2, 6, 9, 12}, {-2, -5, -8, -13, 1, 4, 7, 12}, {-2, -4, -6, -13, 1, 3, 5, 12},
    {-3, -6, -8, -12, 2, 5, 7, 11}, {-3, -7, -9, -11, 2, 6, 8, 10},  {-4, -7, -8, -11, 3, 6, 7, 10}, {-3, -5, -8, -11, 2, 4, 7, 10},
    {-2, -6, -8, -10, 1, 5, 7, 9},  {-2, -5, -8, -10, 1, 4, 7, 9},   {-2, -4, -8, -10, 1, 3, 7, 9},  {-2, -5, -7, -10, 1, 4, 6, 9},
    {-3, -4, -7, -10, 2, 3, 6, 9},  {-1, -2, -3, -10, 0, 1, 2, 9},   {-4, -6, -8, -9, 3, 5, 7, 8},   {-3, -5, -7, -9, 2, 4, 6, 8}};

static inline int etc_clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline void etc_put64(uint8_t *out, uint64_t v) { for (int i = 0; i < 8; i++) out[i] = (uint8_t)(v >> (56 - 8 * i)); }   // big-endian, as the format stores it

// ---------- Colour ----------
// Planar mode (smooth gradients: skies, road shading): a least-squares plane per channel. Writes the block and returns its squared error
static unsigned etc_planar(const uint8_t *px /* 16 RGBA, row-major */, uint64_t *out) {
    int o[3], h[3], v[3], q[3][3];   // q[channel][O, H, V] in the stored bits (R 6, G 7, B 6)
    for (int c = 0; c < 3; c++) {
        int s = 0, sx = 0, sy = 0;
        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { int p = px[(y * 4 + x) * 4 + c]; s += p; sx += (2 * x - 3) * p; sy += (2 * y - 3) * p; }
        // value = a + b*x + c*y with b = sx / 40, c = sy / 40, a = mean - 1.5 b - 1.5 c (in 1/80 units below)
        int a80 = s * 5 - 3 * sx - 3 * sy, o80 = a80, h80 = a80 + 8 * sx, v80 = a80 + 8 * sy;
        int bits = c == 1 ? 7 : 6, max = (1 << bits) - 1;
        const int in[3] = {o80, h80, v80};
        for (int k = 0; k < 3; k++) q[c][k] = (etc_clamp((in[k] + (in[k] >= 0 ? 40 : -40)) / 80, 0, 255) * max + 127) / 255;
        o[c] = (q[c][0] << (8 - bits)) | (q[c][0] >> (2 * bits - 8));
        h[c] = (q[c][1] << (8 - bits)) | (q[c][1] >> (2 * bits - 8));
        v[c] = (q[c][2] << (8 - bits)) | (q[c][2] >> (2 * bits - 8));
    }
    unsigned err = 0;
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) for (int c = 0; c < 3; c++) {
        int d = etc_clamp((x * (h[c] - o[c]) + y * (v[c] - o[c]) + 4 * o[c] + 2) >> 2, 0, 255) - px[(y * 4 + x) * 4 + c];
        err += (unsigned)(d * d);
    }
    int ro = q[0][0], go = q[1][0], bo = q[2][0], rh = q[0][1], gh = q[1][1], bh = q[2][1], rv = q[0][2], gv = q[1][2], bv = q[2][2];
    uint64_t w = 0;
    w |= (uint64_t)ro << 57 | (uint64_t)(go >> 6) << 56 | (uint64_t)(go & 63) << 49 | (uint64_t)(bo >> 5) << 48;
    w |= (uint64_t)((bo >> 3) & 3) << 43 | (uint64_t)(bo & 7) << 39 | (uint64_t)(rh >> 1) << 34 | (uint64_t)1 << 33 | (uint64_t)(rh & 1) << 32;
    w |= (uint64_t)gh << 25 | (uint64_t)bh << 19 | (uint64_t)rv << 13 | (uint64_t)gv << 6 | (uint64_t)bv;
    // The unused bits are what tells the decoder the mode: the differential R and G must stay in 0..31 and B must leave it
    { int r5 = (int)((w >> 59) & 31), dr = (int)((w >> 56) & 7); if (dr > 3) dr -= 8; if (r5 + dr < 0 || r5 + dr > 31) w ^= (uint64_t)1 << 63; }
    { int g5 = (int)((w >> 51) & 31), dg = (int)((w >> 48) & 7); if (dg > 3) dg -= 8; if (g5 + dg < 0 || g5 + dg > 31) w ^= (uint64_t)1 << 55; }
    if (((bo >> 3) & 3) + ((bo >> 1) & 3) >= 4) w |= (uint64_t)7 << 45;   // B = 28.. plus a positive delta: over 31
    else w |= (uint64_t)1 << 42;                                          // B = 0..3 plus a negative delta: under 0
    *out = w;
    return err;
}

// One colour block. a1 = 0: the colour half of ETC2 RGBA8 (bit 33 = differential). a1 = 1: ETC2 RGB8A1 (bit 33 = opaque, always differential; texels with
// alpha < 128 are written as the transparent index)
static void etc_color(const uint8_t *px /* 16 RGBA, row-major */, int a1, uint8_t *out) {
    int trans = 0;
    if (a1) for (int i = 0; i < 16; i++) if (px[4 * i + 3] < 128) { trans = 1; break; }
    // Sums and counts of the four 2x2 quadrants (opaque texels only)
    int sum[4][3] = {{0}}, cnt[4] = {0};
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
        const uint8_t *p = px + (y * 4 + x) * 4; int k = (y >> 1) * 2 + (x >> 1);
        if (trans && p[3] < 128) continue;
        sum[k][0] += p[0]; sum[k][1] += p[1]; sum[k][2] += p[2]; cnt[k]++;
    }
    // The split (flip) whose two halves hold more of the colour in their means leaves less for the modifiers
    static const uint8_t half[2][2][2] = {{{0, 2}, {1, 3}}, {{0, 1}, {2, 3}}};
    int flip = 0; {
        int64_t score[2] = {0, 0};
        for (int f = 0; f < 2; f++) for (int s = 0; s < 2; s++) {
            int a = half[f][s][0], b = half[f][s][1], n = cnt[a] + cnt[b]; if (!n) continue;
            for (int c = 0; c < 3; c++) { int64_t t = sum[a][c] + sum[b][c]; score[f] += t * t / n; }
        }
        flip = score[1] > score[0];
    }
    int avg[2][3];
    for (int s = 0; s < 2; s++) {
        int a = half[flip][s][0], b = half[flip][s][1], n = cnt[a] + cnt[b];
        for (int c = 0; c < 3; c++) avg[s][c] = n ? (sum[a][c] + sum[b][c] + n / 2) / n : 0;
    }
    // Base colours: two 5-bit ones a 3-bit delta apart, else (never for A1) two 4-bit ones
    int q[2][3], diff = 1;
    for (int s = 0; s < 2; s++) for (int c = 0; c < 3; c++) q[s][c] = (avg[s][c] * 31 + 127) / 255;
    for (int c = 0; c < 3; c++) { int d = q[1][c] - q[0][c]; if (d < -4 || d > 3) diff = 0; }
    if (!diff && a1) {   // clamp: the colours meet in the middle
        for (int c = 0; c < 3; c++) {
            int d = q[1][c] - q[0][c];
            if (d > 3) { int e = d - 3; q[0][c] += e / 2; q[1][c] -= e - e / 2; }
            else if (d < -4) { int e = -4 - d; q[0][c] -= e / 2; q[1][c] += e - e / 2; }
        }
        diff = 1;
    }
    int base[2][3];
    if (diff) for (int s = 0; s < 2; s++) for (int c = 0; c < 3; c++) base[s][c] = (q[s][c] << 3) | (q[s][c] >> 2);
    else for (int s = 0; s < 2; s++) for (int c = 0; c < 3; c++) { q[s][c] = (avg[s][c] * 15 + 127) / 255; base[s][c] = q[s][c] * 17; }
    // Per subblock: the table and each texel's index. The modifier is the same on R, G and B, so only the sum of the differences decides (3 x the mean)
    int table[2] = {0, 0}; uint32_t msb = 0, lsb = 0; unsigned err = 0;
    for (int s = 0; s < 2; s++) {
        int d[8], pos[8], rgb[8][3], n = 0, clear[8];
        for (int i = 0; i < 8; i++) {
            int x = flip ? (i & 3) : s * 2 + (i & 1), y = flip ? s * 2 + (i >> 2) : (i >> 1);
            const uint8_t *p = px + (y * 4 + x) * 4;
            pos[i] = x * 4 + y; clear[i] = trans && p[3] < 128;
            for (int c = 0; c < 3; c++) rgb[i][c] = p[c];
            d[i] = (p[0] - base[s][0]) + (p[1] - base[s][1]) + (p[2] - base[s][2]);
            if (!clear[i]) n++;
        }
        unsigned best = ~0u;
        for (int t = 0; t < 8 && n; t++) {
            int a = etc_mod_small[t], b = etc_mod_large[t]; unsigned e = 0;
            for (int i = 0; i < 8; i++) {
                if (clear[i]) continue;
                int m = d[i] < 0 ? -d[i] : d[i];
                int dv = trans ? (m * 2 > 3 * b ? m - 3 * b : m) : (m * 2 > 3 * (a + b) ? m - 3 * b : m - 3 * a);
                e += (unsigned)(dv * dv);
            }
            if (e < best) { best = e; table[s] = t; }
        }
        int a = etc_mod_small[table[s]], b = etc_mod_large[table[s]];
        for (int i = 0; i < 8; i++) {
            int idx, mod;   // idx: msb * 2 + lsb
            int m = d[i] < 0 ? -d[i] : d[i];
            if (clear[i]) { idx = 2; mod = 0; }
            else if (trans) { if (m * 2 > 3 * b) { idx = d[i] < 0 ? 3 : 1; mod = d[i] < 0 ? -b : b; } else { idx = 0; mod = 0; } }
            else { int big = m * 2 > 3 * (a + b); idx = (d[i] < 0 ? 2 : 0) + big; mod = big ? b : a; if (d[i] < 0) mod = -mod; }
            msb |= (uint32_t)(idx >> 1) << pos[i]; lsb |= (uint32_t)(idx & 1) << pos[i];
            if (!clear[i]) for (int c = 0; c < 3; c++) { int e = etc_clamp(base[s][c] + mod, 0, 255) - rgb[i][c]; err += (unsigned)(e * e); }
        }
    }
    uint64_t w = 0;
    if (diff) for (int c = 0; c < 3; c++) w |= (uint64_t)((q[0][c] << 3) | ((q[1][c] - q[0][c]) & 7)) << (56 - 8 * c);
    else for (int c = 0; c < 3; c++) w |= (uint64_t)((q[0][c] << 4) | q[1][c]) << (56 - 8 * c);
    w |= (uint64_t)table[0] << 37 | (uint64_t)table[1] << 34 | (uint64_t)(a1 ? !trans : diff) << 33 | (uint64_t)flip << 32;
    w |= (uint64_t)msb << 16 | lsb;
    if (!trans && err > 48) {   // (under 1 level a channel on average: not worth a second try)
        uint64_t pw; if (etc_planar(px, &pw) < err) w = pw;
    }
    etc_put64(out, w);
}

// ---------- EAC (alpha of ETC2 RGBA8, R11, RG11) ----------
// t: 16 targets, row-major, in the decoder's own range. mode 0: 8-bit alpha; 1: R11 UNORM (0..2047); 2: R11 SNORM (-1023..1023)
static void eac_block(const int *t, int mode, uint8_t *out) {
    const int step = mode == 0 ? 1 : 8, off = mode == 1 ? 4 : 0, lo_v = mode == 2 ? -1023 : 0, hi_v = mode == 0 ? 255 : mode == 1 ? 2047 : 1023;
    const int bmin = mode == 2 ? -127 : 0, bmax = mode == 2 ? 127 : 255;
    int lo = t[0], hi = t[0];
    for (int i = 1; i < 16; i++) { if (t[i] < lo) lo = t[i]; if (t[i] > hi) hi = t[i]; }
    int best_base = 0, best_mult = 1, best_tab = 13; unsigned best = ~0u; uint64_t best_idx = 0;
    if (lo == hi) {   // flat: table 13 has a 0 modifier (index 4)
        best_base = etc_clamp((lo - off + (lo - off >= 0 ? step / 2 : -step / 2)) / step, bmin, bmax);
        for (int i = 0; i < 16; i++) best_idx = best_idx << 3 | 4;
    } else {
        static const uint8_t tries[6] = {13, 9, 0, 2, 7, 14};
        for (int k = 0; k < 6 && best; k++) {
            int tab = tries[k], tmin = eac_tab[tab][3], tmax = eac_tab[tab][7], span = (tmax - tmin) * step;
            int m0 = (hi - lo + span / 2) / span;
            int mult = etc_clamp(m0, 1, 15);
            if (mode && m0 == 0) mult = 0;   // R11: multiplier 0 steps by 1, for a range under one 8-bit level or two
            int ms = mode && !mult ? 1 : mult * step;
            int base = etc_clamp(((lo + hi) / 2 - (tmax + tmin) * ms / 2 - off + step / 2) / step, bmin, bmax);
            int val[8]; for (int j = 0; j < 8; j++) val[j] = etc_clamp(base * step + off + eac_tab[tab][j] * ms, lo_v, hi_v);
            unsigned err = 0; uint64_t idx = 0;
            for (int x = 0; x < 4; x++) for (int y = 0; y < 4; y++) {   // the indices are stored column by column
                int want = t[y * 4 + x], bj = 0, bd = 1 << 30;
                for (int j = 0; j < 8; j++) { int dv = val[j] - want; if (dv < 0) dv = -dv; if (dv < bd) { bd = dv; bj = j; } }
                err += (unsigned)(bd * bd); idx = idx << 3 | (unsigned)bj;
            }
            if (err < best) { best = err; best_base = base; best_mult = mult; best_tab = tab; best_idx = idx; }
        }
    }
    uint64_t w = (uint64_t)(uint8_t)best_base << 56 | (uint64_t)best_mult << 52 | (uint64_t)best_tab << 48 | best_idx;
    etc_put64(out, w);
}

// ---------- One BC block of kind k (BCD_*) into the ETC2 / EAC block of the same size ----------
static void etc_from_bc(int k, const uint8_t *src, uint8_t *dst) {
    uint8_t px[64]; int t[16];
    switch (k) {
    case BCD_BC1_RGB: case BCD_BC1_RGBA:
        bcd_block(k, src, px); etc_color(px, 1, dst); break;
    case BCD_BC2: case BCD_BC3: case BCD_BC7:
        bcd_block(k, src, px);
        for (int i = 0; i < 16; i++) t[i] = px[4 * i + 3];
        eac_block(t, 0, dst); etc_color(px, 0, dst + 8); break;
    case BCD_BC4U: case BCD_BC5U:
        for (int h = 0; h < (k == BCD_BC5U ? 2 : 1); h++) {
            uint8_t v[16]; bcd_chan_u(src + 8 * h, v);
            for (int i = 0; i < 16; i++) t[i] = (v[i] * 2047 + 127) / 255;
            eac_block(t, 1, dst + 8 * h);
        }
        break;
    case BCD_BC4S: case BCD_BC5S:
        for (int h = 0; h < (k == BCD_BC5S ? 2 : 1); h++) {
            uint8_t v[16]; bcd_chan_s(src + 8 * h, v);
            for (int i = 0; i < 16; i++) { int s = (int8_t)v[i]; t[i] = (s * 1023 + (s >= 0 ? 63 : -63)) / 127; }
            eac_block(t, 2, dst + 8 * h);
        }
        break;
    default: break;
    }
}
// Rows of blocks: src and dst both hold bx blocks a row, src_pitch / dst_pitch bytes apart
static void etc_blocks(int k, const uint8_t *src, size_t src_pitch, uint32_t bx, uint32_t rows, uint8_t *dst, size_t dst_pitch) {
    unsigned bb = bcd_block_bytes(k);
    if (!bb) return;
    for (uint32_t y = 0; y < rows; y++) {
        const uint8_t *s = src + (size_t)y * src_pitch; uint8_t *d = dst + (size_t)y * dst_pitch;
        const uint8_t *prev = NULL; uint8_t pout[16];   // runs of one block (flat areas, empty atlas space) are encoded once; dst is not read back (it may be uncached)
        for (uint32_t x = 0; x < bx; x++) {
            const uint8_t *b = s + (size_t)x * bb;
            if (!prev || memcmp(prev, b, bb)) { etc_from_bc(k, b, pout); prev = b; }
            memcpy(d + (size_t)x * bb, pout, bb);
        }
    }
}
#endif
