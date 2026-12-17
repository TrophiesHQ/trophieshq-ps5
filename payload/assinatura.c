/*
 * Ed25519: so verificacao. Aritmetica igual a do TweetNaCl (dominio publico, Bernstein et al.).
 * As constantes da curva (d, 2d, sqrt(-1) e o ponto base) sao calculadas no arranque a partir
 * das definicoes, para nao haver numeros escritos a mao; as do SHA-512 vem de sha512_k.h (gerado).
 */
#include "assinatura.h"
#include "sha512_k.h"
#include <string.h>

/* ---------------- SHA-512 ---------------- */
#define ROTR(x, n) (((x) >> (n)) | ((x) << (64 - (n))))

static void sha512_bloco(uint64_t h[8], const uint8_t *b) {
    uint64_t w[80], a, bb, c, d, e, f, g, hh;
    for (int i = 0; i < 16; i++) {
        w[i] = 0;
        for (int k = 0; k < 8; k++) w[i] = (w[i] << 8) | b[i * 8 + k];
    }
    for (int i = 16; i < 80; i++) {
        uint64_t s0 = ROTR(w[i - 15], 1) ^ ROTR(w[i - 15], 8) ^ (w[i - 15] >> 7);
        uint64_t s1 = ROTR(w[i - 2], 19) ^ ROTR(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; bb = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (int i = 0; i < 80; i++) {
        uint64_t S1 = ROTR(e, 14) ^ ROTR(e, 18) ^ ROTR(e, 41);
        uint64_t ch = (e & f) ^ (~e & g);
        uint64_t t1 = hh + S1 + ch + SHA512_K[i] + w[i];
        uint64_t S0 = ROTR(a, 28) ^ ROTR(a, 34) ^ ROTR(a, 39);
        uint64_t maj = (a & bb) ^ (a & c) ^ (bb & c);
        uint64_t t2 = S0 + maj;
        hh = g; g = f; f = e; e = d + t1; d = c; c = bb; bb = a; a = t1 + t2;
    }
    h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void sha512_inicio(sha512_t *c) {
    memcpy(c->h, SHA512_H0, sizeof c->h);
    c->n = 0;
    c->total = 0;
}

void sha512_juntar(sha512_t *c, const void *dados, size_t n) {
    const uint8_t *d = dados;
    while (n) {
        size_t k = 128 - c->n;
        if (k > n) k = n;
        memcpy(c->buf + c->n, d, k);
        c->n += k; d += k; n -= k;
        if (c->n == 128) {
            sha512_bloco(c->h, c->buf);
            c->total += 128;
            c->n = 0;
        }
    }
}

void sha512_fim(sha512_t *c, uint8_t out[64]) {
    uint64_t bits = (c->total + c->n) * 8;
    c->buf[c->n++] = 0x80;
    if (c->n > 112) {
        memset(c->buf + c->n, 0, 128 - c->n);
        sha512_bloco(c->h, c->buf);
        c->n = 0;
    }
    memset(c->buf + c->n, 0, 120 - c->n); /* os 8 bytes altos do comprimento (128 bits) ficam a zero */
    for (int k = 0; k < 8; k++) c->buf[120 + k] = (uint8_t)(bits >> (56 - 8 * k));
    sha512_bloco(c->h, c->buf);
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 8; k++) out[i * 8 + k] = (uint8_t)(c->h[i] >> (56 - 8 * k));
}

/* ---------------- corpo finito GF(2^255-19), 16 membros de 16 bits ---------------- */
typedef int64_t gf[16];
static gf gf0, gf1, D, D2, I;
static gf BASE[4];
static int preparado;

static void set25519(gf r, const gf a) { for (int i = 0; i < 16; i++) r[i] = a[i]; }

static void car25519(gf o) {
    for (int i = 0; i < 16; i++) {
        o[i] += (1LL << 16);
        int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c * 65536; /* = c << 16, sem comportamento indefinido quando c < 0 */
    }
}

static void sel25519(gf p, gf q, int b) {
    int64_t c = ~(b - 1);
    for (int i = 0; i < 16; i++) {
        int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

static void pack25519(uint8_t *o, const gf n) {
    gf m, t;
    set25519(t, n);
    car25519(t); car25519(t); car25519(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) {
        o[2 * i] = (uint8_t)(t[i] & 0xff);
        o[2 * i + 1] = (uint8_t)(t[i] >> 8);
    }
}

static int neq25519(const gf a, const gf b) {
    uint8_t c[32], d[32];
    pack25519(c, a);
    pack25519(d, b);
    return memcmp(c, d, 32) != 0;
}

static uint8_t par25519(const gf a) {
    uint8_t d[32];
    pack25519(d, a);
    return d[0] & 1;
}

static void unpack25519(gf o, const uint8_t *n) {
    for (int i = 0; i < 16; i++) o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
    o[15] &= 0x7fff;
}

static void A(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void Z(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }

static void M(gf o, const gf a, const gf b) {
    int64_t t[31];
    memset(t, 0, sizeof t);
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car25519(o);
    car25519(o);
}

static void S(gf o, const gf a) { M(o, a, a); }

static void inv25519(gf o, const gf i) {
    gf c;
    set25519(c, i);
    for (int a = 253; a >= 0; a--) {
        S(c, c);
        if (a != 2 && a != 4) M(c, c, i);
    }
    set25519(o, c);
}

static void pow2523(gf o, const gf i) {
    gf c;
    set25519(c, i);
    for (int a = 250; a >= 0; a--) {
        S(c, c);
        if (a != 1) M(c, c, i);
    }
    set25519(o, c);
}

/* ---------------- pontos (coordenadas estendidas X, Y, Z, T) ---------------- */
static void somar(gf p[4], gf q[4]) {
    gf a, b, c, d, t, e, f, g, h;
    Z(a, p[1], p[0]); Z(t, q[1], q[0]); M(a, a, t);
    A(b, p[0], p[1]); A(t, q[0], q[1]); M(b, b, t);
    M(c, p[3], q[3]); M(c, c, D2);
    M(d, p[2], q[2]); A(d, d, d);
    Z(e, b, a); Z(f, d, c); A(g, d, c); A(h, b, a);
    M(p[0], e, f); M(p[1], h, g); M(p[2], g, f); M(p[3], e, h);
}

static void cswap(gf p[4], gf q[4], int b) { for (int i = 0; i < 4; i++) sel25519(p[i], q[i], b); }

static void empacotar(uint8_t r[32], gf p[4]) {
    gf tx, ty, zi;
    inv25519(zi, p[2]);
    M(tx, p[0], zi);
    M(ty, p[1], zi);
    pack25519(r, ty);
    r[31] ^= (uint8_t)(par25519(tx) << 7);
}

static void multiplicar(gf p[4], gf q[4], const uint8_t *s) {
    set25519(p[0], gf0); set25519(p[1], gf1); set25519(p[2], gf1); set25519(p[3], gf0);
    for (int i = 255; i >= 0; --i) {
        int b = (s[i / 8] >> (i & 7)) & 1;
        cswap(p, q, b);
        somar(q, p);
        somar(p, p);
        cswap(p, q, b);
    }
}

/* descomprime um ponto e devolve o seu simetrico (-P); -1 se nao estiver na curva */
static int desempacotar_neg(gf r[4], const uint8_t p[32]) {
    gf t, chk, num, den, den2, den4, den6;
    set25519(r[2], gf1);
    unpack25519(r[1], p);
    S(num, r[1]);
    M(den, num, D);
    Z(num, num, r[2]);
    A(den, r[2], den);
    S(den2, den); S(den4, den2); M(den6, den4, den2);
    M(t, den6, num); M(t, t, den);
    pow2523(t, t);
    M(t, t, num); M(t, t, den); M(t, t, den);
    M(r[0], t, den);
    S(chk, r[0]); M(chk, chk, den);
    if (neq25519(chk, num)) M(r[0], r[0], I);
    S(chk, r[0]); M(chk, chk, den);
    if (neq25519(chk, num)) return -1;
    if (par25519(r[0]) == (p[31] >> 7)) Z(r[0], gf0, r[0]);
    M(r[3], r[0], r[1]);
    return 0;
}

/* ---------------- escalares modulo L ---------------- */
static const int64_t L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                              0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};

static void modL(uint8_t *r, int64_t x[64]) {
    int64_t carry;
    int i, j;
    for (i = 63; i >= 32; --i) {
        carry = 0;
        for (j = i - 32; j < i - 12; ++j) {
            x[j] += carry - 16 * x[i] * L[j - (i - 32)];
            carry = (x[j] + 128) >> 8;
            x[j] -= carry * 256;
        }
        x[j] += carry;
        x[i] = 0;
    }
    carry = 0;
    for (j = 0; j < 32; j++) {
        x[j] += carry - (x[31] >> 4) * L[j];
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (j = 0; j < 32; j++) x[j] -= carry * L[j];
    for (i = 0; i < 32; i++) {
        x[i + 1] += x[i] >> 8;
        r[i] = (uint8_t)(x[i] & 255);
    }
}

static void reduzir(uint8_t r[64]) {
    int64_t x[64];
    for (int i = 0; i < 64; i++) x[i] = r[i];
    memset(r, 0, 64);
    modL(r, x);
}

/* s < L ? (rejeita assinaturas maleaveis) */
static int menor_que_L(const uint8_t s[32]) {
    for (int i = 31; i >= 0; i--) {
        if (s[i] < L[i]) return 1;
        if (s[i] > L[i]) return 0;
    }
    return 0;
}

/* d = -121665/121666, 2d, sqrt(-1) = 2^((p-1)/4), e o ponto base (y = 4/5, x par) */
static void preparar(void) {
    if (preparado) return;
    memset(gf0, 0, sizeof gf0);
    memset(gf1, 0, sizeof gf1);
    gf1[0] = 1;
    gf a = {0xDB41, 1}, b = {0xDB42, 1}, dois = {2}, t;
    inv25519(t, b);
    M(t, a, t);
    Z(D, gf0, t);
    A(D2, D, D);
    pow2523(t, dois); /* 2^((p-5)/8) */
    S(t, t);
    M(I, t, dois);    /* 2^((p-1)/4) */
    uint8_t base[32];
    base[0] = 0x58;
    memset(base + 1, 0x66, 31);
    desempacotar_neg(BASE, base);
    Z(BASE[0], gf0, BASE[0]);
    Z(BASE[3], gf0, BASE[3]);
    preparado = 1;
}

int ed25519_verificar(const uint8_t sig[64], const uint8_t chave[32],
                      const void *cab, size_t ncab, const void *corpo, size_t ncorpo) {
    preparar();
    gf p[4], q[4], b[4];
    uint8_t h[64], t[32];
    if (!menor_que_L(sig + 32)) return 0;
    if (desempacotar_neg(q, chave)) return 0;

    sha512_t c;
    sha512_inicio(&c);
    sha512_juntar(&c, sig, 32);
    sha512_juntar(&c, chave, 32);
    if (ncab) sha512_juntar(&c, cab, ncab);
    if (ncorpo) sha512_juntar(&c, corpo, ncorpo);
    sha512_fim(&c, h);
    reduzir(h);

    multiplicar(p, q, h); /* -hA */
    for (int i = 0; i < 4; i++) set25519(b[i], BASE[i]);
    multiplicar(q, b, sig + 32); /* sB */
    somar(p, q);
    empacotar(t, p);
    return memcmp(t, sig, 32) == 0;
}
