/* SPDX-License-Identifier: Apache-2.0
 * Writes kt_c3_tables.h: the published weights, unpacked by their own code (engine/kt.c) and put in the order in which kt_c3.c reads them. No value changes.
 * "make tables" in ../test runs it. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "kt.c"
#include "kt_pf.h"
const uint8_t kt_clz8[256] = {
#include "kt_clz8.inc"
};
#define SEP(i) ((i) % 32 ? "," : ",\n")
static void P(const char *n, const float *v, int c) {
    printf("static const pf %s[%d] KT_FLASH = {", n, c); for (int i = 0; i < c; i++) { const pf p = f2p(v[i]); if (p2f(p) != v[i]) { fprintf(stderr, "%s[%d] = %a does not fit\n", n, i, v[i]); exit(1); } printf("%s%d", i ? SEP(i) : "", p); } printf("};\n");
}
static void B(const char *n, const int8_t *v, int c, int sign) { printf("static const %s %s[%d] KT_FLASH = {", sign ? "int8_t" : "uint8_t", n, c); for (int i = 0; i < c; i++) printf("%s%d", i ? SEP(i) : "", sign ? v[i] : (uint8_t)v[i]); printf("};\n"); }
static int8_t W[700 * 700], O[700 * 700];
static void L(const char *n, const kt_lin *l) {      /* s: scale of each row, b: offset of each row, w: weights */
    char t[64]; const int st = P16(l->in), out = l->out; float v[700];
    if (l->s != 0xFFFF) { for (int o = 0; o < out; o++) v[o] = scale(l->s, o) * l->ss; snprintf(t, sizeof t, "%s_s", n); P(t, v, out); } else if (l->ss != 1.0f) exit(2);
    if (l->bs != 0.0f) { for (int o = 0; o < out; o++) v[o] = (float)(int8_t)kt_ram[l->b + o] * l->bs; snprintf(t, sizeof t, "%s_b", n); P(t, v, out); }
    if (l->bits == 8) for (int o = 0; o < out; o++) memcpy(W + o * st, kt_ram + l->w + o * st, (size_t)st); else if (l->bits == 3) planes(kt_ram + l->w, W, (out * st + 127) / 128); else nibbles(kt_ram + l->w, W, (out * st + 31) / 32);
    snprintf(t, sizeof t, "%s_w", n);
    if (l->bits != 3) { for (int o = 0; o < out; o++) memcpy(O + o * l->in, W + o * st, l->in); B(t, O, out * l->in, 1); return; }
    int c = 0;      /* blocks of 32 inputs, in each block 16 bytes for every row; a byte stands for two weights: 4 * (w0 + 4 + 8 * (w1 + 4)) */
    for (int b = 0; b < st; b += 32) for (int o = 0; o < out; o++) for (int i = b; i < b + 32; i += 2) { const int w0 = i < l->in ? W[o * st + i] : 0, w1 = i + 1 < l->in ? W[o * st + i + 1] : 0; O[c++] = (int8_t)(4 * (w0 + 4 + 8 * (w1 + 4))); }
    B(t, O, c, 0);
}
/* what fixed() of kt_c3.c reads: for every row the scale times 2^ks and the offset plus 6 times 2^24, whole numbers. A sum of any inputs (each at most 127) times 2^16 must fit in 32 bits */
static void FX(const char *n, const kt_lin *l) {
    const int st = P16(l->in); double top = 0; planes(kt_ram + l->w, W, (l->out * st + 127) / 128);
    for (int o = 0; o < l->out; o++) { const double v = scale(l->s, o) * l->ss; int a = 0; for (int i = 0; i < l->in; i++) a += 127 * abs(W[o * st + i]); if (v > top) top = v; if (a > 32767) exit(4); }
    int ks = 0; while (top * ldexp(1, ks + 1) < 2147483000.0) ks++;
    if (l->bs * 128.0f >= 32.0f) exit(3);
    printf("#define KS_%s %d\nstatic const int32_t %s_f[%d] KT_FLASH = {", n, ks, n, 2 * l->out);
    for (int o = 0; o < l->out; o++) printf("%s%ld,%ld", o ? "," : "", lrint(ldexp(scale(l->s, o) * l->ss, ks)), lrint(ldexp((l->bs != 0.0f ? (float)(int8_t)kt_ram[l->b + o] * l->bs : 0.0f) + 6.0, 24))); printf("};\n");
}
static void ST(const char *n, const kt_stack *S, int D) {
    char t[64]; float v[4][200];
    for (int i = 0; i < S->n; i++) {
        const kt_pass *p = S->p + i; const uint8_t *q = kt_ram + p->t; const int8_t *g = (const int8_t *)q + D, *bi = g + D, *re = bi + D, *w = re + D;
        for (int k = 0; k < D; k++) { v[0][k] = scale(p->t, k) * p->dss; v[1][k] = (float)g[k] * p->gs; v[2][k] = (float)bi[k] * p->bs; v[3][k] = (float)re[k] * p->rs; }
        for (int k = 0; k < 4; k++) { snprintf(t, sizeof t, "%s%d_%c", n, i, "tgbr"[k]); P(t, v[k], D); }
        snprintf(t, sizeof t, "%s%d_w", n, i); B(t, w, D * p->k, 1);
    }
    for (int k = 0; k < D; k++) v[0][k] = (float)((const int8_t *)kt_ram + S->g)[k] * S->gs;
    snprintf(t, sizeof t, "%s_g", n); P(t, v[0], D);
}
int main(void) {
    static float v[4][2000]; kt_init();
    printf("/* SPDX-License-Identifier: Apache-2.0\n * The weights of engine/kt_weights.h, unpacked. Made by tables.c, do not edit. */\n#define KTC_GAIN %.9ef\n", KT_GAIN);
    for (int i = 0; i < 256; i++) v[0][i] = (float)(int8_t)i;
    /* read all the time, in no order: in RAM */
    printf("#define KT_FLASH KT_HOT\n"); P("T_sin", g_sin, 1025 + 256); P("T_win", g_win, WIN);
    printf("static const int32_t T_tap[256] KT_FLASH = {"); for (int i = 0; i < 256; i++) printf("%s%d", i ? "," : "", (int8_t)i ? f2p((float)(int8_t)i) - 86 : 0); printf("};\n");
    printf("static const int32_t T_gfix[%d] KT_FLASH = {", 2 * GELU_N); for (int i = 0; i < GELU_N; i++) printf("%s%ld,%ld", i ? "," : "", lrint(ldexp(g_gelu[i], 24)), lrint(ldexp((double)g_gelu[i + 1] - g_gelu[i], 24))); printf("};\n");
    /* the rest is read in a row or seldom: in flash */
    printf("#undef KT_FLASH\n#define KT_FLASH\n"); P("T_int8", v[0], 256); P("T_gelu", g_gelu, GELU_N + 1); for (int i = 0; i < GELU_N; i++) v[0][i] = g_gelu[i + 1] - g_gelu[i];
    P("T_geld", v[0], GELU_N); for (int i = 0; i < HOP; i++) v[0][i] = (float)i * (1.0f / HOP);
    P("T_hop", v[0], HOP); { int c = 0; printf("static const uint16_t T_swap[] = {"); for (int i = 0; i < NFFT; i++) { int j = 0; for (int d = 0, v = i; d < 5; d++, v >>= 2) j = j << 2 | (v & 3); if (j > i) printf("%s%d,%d", c++ ? "," : "", i, j); } printf("};\n#define SWAPS %d\n", c); }
    planes(kt_ram + kt_emb_w, W, 53); B("emb_w", W, 53 * KT_DP, 1); for (int i = 0; i < 53; i++) v[0][i] = scale(kt_emb_s, i) * kt_emb_ss; P("emb_s", v[0], 53);
    B("ctx_w", (const int8_t *)kt_ram + kt_cx, 6 * KT_DP, 1); P("ctx_s", kt_cxs, 6);
    for (int i = 0; i < KT_NC; i++) v[0][i] = f_exp((float)((kt_ram + KT_BSCALE)[i] ^ 128) * -0.0288811325f); P("bs_k", v[0], KT_NC); v[0][0] = kt_bss; P("bs_all", v[0], 1);
    const int8_t *mt = (const int8_t *)kt_ram + KT_MEANS;
    for (int b = 0; b < NB; b++) { v[0][b] = (float)mt[b] * kt_mHs; v[1][b] = (float)mt[NB + b] * kt_mNs; v[2][b] = (float)mt[2 * NB + b] * kt_pas; v[3][b] = (float)mt[3 * NB + b] * kt_pbs; }
    P("mean_h", v[0], NB); P("mean_n", v[1], NB); P("ph_a", v[2], NB); P("ph_b", v[3], NB);
    ST("enc", &kt_enc, KT_DP); L("enc_up0", kt_enc_up); L("enc_up1", kt_enc_up + 1); L("enc_dn0", kt_enc_dn); L("enc_dn1", kt_enc_dn + 1);
    FX("enc_up0", kt_enc_up); FX("enc_up1", kt_enc_up + 1); FX("a_up0", kt_a_up); FX("d_up0", kt_d_up);
    ST("a", &kt_a, KT_DA); L("a_up0", kt_a_up); L("a_dn0", kt_a_dn);
    ST("d", &kt_d, KT_DD); L("d_up0", kt_d_up); L("d_dn0", kt_d_dn);
    L("dur", &kt_dur); L("fin", &kt_fin); L("pit", &kt_pit); L("cin", &kt_cin); L("out", &kt_out); L("BH", &kt_BH); L("BN", &kt_BN); L("BP", &kt_BP);
#define N3(n, l) printf("static const kt_l3 l_%s = {%s_w, %s_s, %s, 0, %d, %d, 0};\n", n, n, n, (l)->bs != 0.0f ? n "_b" : "0", (l)->in, (l)->out)
#define NU(n, l) printf("static const kt_l3 l_%s = {%s_w, %s_s, %s, %s_f, %d, %d, KS_%s};\n", n, n, n, (l)->bs != 0.0f ? n "_b" : "0", n, (l)->in, (l)->out, n)
#define N8(n, l) printf("static const kt_l8 l_%s = {%s_w, %s, %s, %d, %d};\n", n, n, (l)->s != 0xFFFF ? n "_s" : "0", (l)->bs != 0.0f ? n "_b" : "0", (l)->in, (l)->out)
    NU("enc_up0", kt_enc_up); NU("enc_up1", kt_enc_up + 1); N3("enc_dn0", kt_enc_dn); N3("enc_dn1", kt_enc_dn + 1); NU("a_up0", kt_a_up); N3("a_dn0", kt_a_dn); NU("d_up0", kt_d_up); N3("d_dn0", kt_d_dn); N3("fin", &kt_fin); N3("cin", &kt_cin); N3("out", &kt_out);
    N8("dur", &kt_dur); N8("pit", &kt_pit); N8("BH", &kt_BH); N8("BN", &kt_BN); N8("BP", &kt_BP);
    const kt_stack *SS[3] = {&kt_enc, &kt_a, &kt_d}; const char *nn[3] = {"enc", "a", "d"}; const int dd[3] = {KT_DP, KT_DA, KT_DD};
    for (int s = 0; s < 3; s++) {
        const kt_stack *S = SS[s]; printf("static const kt_ps p_%s[%d] = {", nn[s], S->n);
        for (int i = 0; i < S->n; i++) { const kt_pass *p = S->p + i; printf("%s{%s%d_t, %s%d_g, %s%d_b, %s%d_r, %s%d_w, &l_%s_up%d, &l_%s_dn%d, %d, %d}", i ? ", " : "", nn[s], i, nn[s], i, nn[s], i, nn[s], i, nn[s], i, nn[s], p->u, nn[s], p->u, p->k, p->d); }
        printf("};\nstatic const kt_st s_%s = {p_%s, %s_g, %d, %d};\n", nn[s], nn[s], nn[s], S->n, dd[s]);
    }
    return 0;
}
