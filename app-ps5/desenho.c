#include "desenho.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

static uint32_t *PX;
static int L, A;

/* faixa de linhas desta thread: cada nucleo desenha so a sua parte do ecra */
static _Thread_local int YLO = 0, YHI = 1 << 30;

void d_alvo(uint32_t *px, int largura, int altura) {
    PX = px;
    L = largura;
    A = altura;
}

void d_faixa(int y0, int y1) {
    YLO = y0 < 0 ? 0 : y0;
    YHI = y1;
}
int d_faixa_y0(void) { return YLO; }
int d_faixa_y1(void) { return YHI < A ? YHI : A; }

/* corta um intervalo de linhas a faixa e ao ecra */
#define CORTA_Y(a, b) do { if ((a) < YLO) (a) = YLO; if ((b) > YHI) (b) = YHI; if ((b) > A) (b) = A; } while (0)

static inline uint32_t mistura(uint32_t d, uint32_t s, int a) {
    if (a >= 255) return s;
    if (a <= 0) return d;
    uint32_t ia = 255 - (uint32_t)a;
    uint32_t r = ((s & 0xFF) * a + (d & 0xFF) * ia) / 255;
    uint32_t g = (((s >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * ia) / 255;
    uint32_t b = (((s >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * ia) / 255;
    return 0xFF000000u | b << 16 | g << 8 | r;
}

static inline void ponto(int x, int y, uint32_t cor, int a) {
    if ((unsigned)x < (unsigned)L && y >= YLO && y < YHI && (unsigned)y < (unsigned)A) PX[y * L + x] = mistura(PX[y * L + x], cor, a);
}

static inline float limitar(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

void d_gradiente_vertical(uint32_t topo, uint32_t baixo) {
    int ya = 0, yb = A;
    CORTA_Y(ya, yb);
    for (int y = ya; y < yb; y++) {
        int t = y * 255 / (A - 1);
        uint32_t c = mistura(topo, baixo, t);
        uint32_t *l = PX + y * L;
        for (int x = 0; x < L; x++) l[x] = c;
    }
}

void d_retangulo(int x, int y, int l, int a, uint32_t cor, int alfa) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + l > L ? L : x + l, y1 = y + a > A ? A : y + a;
    CORTA_Y(y0, y1);
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) PX[j * L + i] = mistura(PX[j * L + i], cor, alfa);
}

/* distancia (com sinal) a um retangulo arredondado */
static float dist_ret(float px, float py, float x, float y, float l, float a, float r) {
    float cx = x + l / 2, cy = y + a / 2;
    float qx = fabsf(px - cx) - (l / 2 - r), qy = fabsf(py - cy) - (a / 2 - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float fora = sqrtf(ox * ox + oy * oy);
    float dentro = qx > qy ? qx : qy;
    return fora + (dentro < 0 ? dentro : 0) - r;
}

void d_ret_arredondado(float x, float y, float l, float a, float raio, uint32_t cor, int alfa) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + l), y1 = (int)ceilf(y + a);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > L) x1 = L;
    if (y1 > A) y1 = A;
    CORTA_Y(y0, y1);
    for (int j = y0; j < y1; j++) {
        float py = j + 0.5f;
        int canto_y = py < y + raio || py > y + a - raio;
        for (int i = x0; i < x1; i++) {
            float px = i + 0.5f;
            int cob = 255;
            if (canto_y || px < x + raio || px > x + l - raio || px < x + 1 || px > x + l - 1 || py < y + 1 || py > y + a - 1) {
                float d = dist_ret(px, py, x, y, l, a, raio);
                cob = (int)(limitar(0.5f - d, 0, 1) * 255);
            }
            if (cob) PX[j * L + i] = mistura(PX[j * L + i], cor, cob * alfa / 255);
        }
    }
}

void d_contorno_arredondado(float x, float y, float l, float a, float raio, float esp, uint32_t cor, int alfa) {
    int x0 = (int)floorf(x - 1), y0 = (int)floorf(y - 1), x1 = (int)ceilf(x + l + 1), y1 = (int)ceilf(y + a + 1);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > L) x1 = L;
    if (y1 > A) y1 = A;
    CORTA_Y(y0, y1);
    for (int j = y0; j < y1; j++) {
        float py = j + 0.5f;
        for (int i = x0; i < x1; i++) {
            float px = i + 0.5f;
            /* so perto da borda */
            if (px > x + esp + raio && px < x + l - esp - raio && py > y + esp + 1 && py < y + a - esp - 1) {
                int salto = (int)ceilf(x + l - esp - raio); /* salta o interior (sempre para a frente) */
                if (salto > i) {
                    i = salto - 1;
                    continue;
                }
            }
            float d = dist_ret(px, py, x, y, l, a, raio);
            float c = limitar(0.5f - d, 0, 1) * limitar(d + esp + 0.5f, 0, 1);
            if (c > 0) ponto(i, j, cor, (int)(c * alfa));
        }
    }
}

void d_circulo(float cx, float cy, float r, uint32_t cor, int alfa) {
    int x0 = (int)(cx - r - 1), x1 = (int)(cx + r + 2), y0 = (int)(cy - r - 1), y1 = (int)(cy + r + 2);
    CORTA_Y(y0, y1);
    if (x0 < 0) x0 = 0;
    if (x1 > L) x1 = L;
    for (int j = y0; j < y1; j++) {
        if ((unsigned)j >= (unsigned)A) continue;
        float dy = j + 0.5f - cy;
        for (int i = x0; i < x1; i++) {
            float dx = i + 0.5f - cx;
            float c = limitar(r - sqrtf(dx * dx + dy * dy) + 0.5f, 0, 1);
            if (c > 0) ponto(i, j, cor, (int)(c * alfa));
        }
    }
}

void d_anel(float cx, float cy, float re, float ri, float frac, uint32_t cor, int alfa) {
    if (frac <= 0) return;
    const float DOISPI = 6.2831853f;
    int x0 = (int)(cx - re - 1), x1 = (int)(cx + re + 2), y0 = (int)(cy - re - 1), y1 = (int)(cy + re + 2);
    CORTA_Y(y0, y1);
    if (x0 < 0) x0 = 0;
    if (x1 > L) x1 = L;
    for (int j = y0; j < y1; j++) {
        if ((unsigned)j >= (unsigned)A) continue;
        float dy = j + 0.5f - cy;
        for (int i = x0; i < x1; i++) {
            float dx = i + 0.5f - cx, d = sqrtf(dx * dx + dy * dy);
            if (d > re + 1 || d < ri - 1) continue;
            float c = limitar(re - d + 0.5f, 0, 1) * limitar(d - ri + 0.5f, 0, 1);
            if (c <= 0) continue;
            if (frac < 1) {
                float ang = atan2f(dx, -dy);
                if (ang < 0) ang += DOISPI;
                float fim = frac * DOISPI;
                if (ang > fim) continue;
                float borda = (fim - ang) * d; /* suaviza a ponta do arco */
                if (borda < 1) c *= borda;
            }
            ponto(i, j, cor, (int)(c * alfa));
        }
    }
}

void d_brilho(float cx, float cy, float r, uint32_t cor, int alfa) {
    int x0 = (int)(cx - r), x1 = (int)(cx + r + 1), y0 = (int)(cy - r), y1 = (int)(cy + r + 1);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > L) x1 = L;
    if (y1 > A) y1 = A;
    CORTA_Y(y0, y1);
    float r2 = r * r;
    for (int j = y0; j < y1; j++) {
        float dy = j - cy, dy2 = dy * dy;
        for (int i = x0; i < x1; i++) {
            float dx = i - cx, d2 = dx * dx + dy2;
            if (d2 >= r2) continue;
            float t = 1 - d2 / r2;
            int a = (int)(t * t * alfa);
            if (a > 0) PX[j * L + i] = mistura(PX[j * L + i], cor, a);
        }
    }
}

void d_linha_grossa(float x0, float y0, float x1, float y1, float esp, uint32_t cor, int alfa) {
    float minx = fminf(x0, x1) - esp, maxx = fmaxf(x0, x1) + esp, miny = fminf(y0, y1) - esp, maxy = fmaxf(y0, y1) + esp;
    float vx = x1 - x0, vy = y1 - y0, len2 = vx * vx + vy * vy;
    int ja = (int)miny, jb = (int)maxy + 1;
    CORTA_Y(ja, jb);
    for (int j = ja; j < jb; j++)
        for (int i = (int)minx; i <= (int)maxx; i++) {
            float px = i + 0.5f - x0, py = j + 0.5f - y0;
            float t = len2 > 0 ? limitar((px * vx + py * vy) / len2, 0, 1) : 0;
            float dx = px - t * vx, dy = py - t * vy;
            float c = limitar(esp / 2 - sqrtf(dx * dx + dy * dy) + 0.5f, 0, 1);
            if (c > 0) ponto(i, j, cor, (int)(c * alfa));
        }
}

void d_imagem(const unsigned char *rgba, int t, float x, float y, int alfa, int cinza, float raio) {
    int x0 = (int)x, y0 = (int)y;
    float c = t / 2.0f;
    for (int j = 0; j < t; j++) {
        int py = y0 + j;
        if ((unsigned)py >= (unsigned)A || py < YLO || py >= YHI) continue;
        for (int i = 0; i < t; i++) {
            int px = x0 + i;
            if ((unsigned)px >= (unsigned)L) continue;
            const unsigned char *s = rgba + (j * t + i) * 4;
            int a = s[3] * alfa / 255;
            if (raio > 0) { /* recorte redondo */
                float dx = i + 0.5f - c, dy = j + 0.5f - c;
                a = (int)(a * limitar(raio - sqrtf(dx * dx + dy * dy) + 0.5f, 0, 1));
            } else if (raio < 0) { /* quadrado com cantos de raio -raio (a imagem toda, sem cortar) */
                float r = -raio;
                float qx = fmaxf(fabsf(i + 0.5f - c) - (c - r), 0), qy = fmaxf(fabsf(j + 0.5f - c) - (c - r), 0);
                a = (int)(a * limitar(r - sqrtf(qx * qx + qy * qy) + 0.5f, 0, 1));
            }
            if (a <= 0) continue;
            uint32_t r = s[0], g = s[1], b = s[2];
            if (cinza) { uint32_t m = (r * 77 + g * 150 + b * 29) >> 8; r = g = b = m * 6 / 10; }
            PX[py * L + px] = mistura(PX[py * L + px], 0xFF000000u | b << 16 | g << 8 | r, a);
        }
    }
}

/* ---------------- texto ---------------- */
typedef struct {
    stbtt_fontinfo info;
    unsigned char *dados;
    int ok;
} fonte_t;
static fonte_t F[N_FONTES];

int d_fonte(int id, const char *const *caminhos) {
    for (; *caminhos; caminhos++) {
        FILE *f = fopen(*caminhos, "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        unsigned char *b = malloc((size_t)n);
        if (b && fread(b, 1, (size_t)n, f) == (size_t)n &&
            stbtt_InitFont(&F[id].info, b, stbtt_GetFontOffsetForIndex(b, 0))) {
            fclose(f);
            F[id].dados = b;
            F[id].ok = 1;
            return 0;
        }
        free(b);
        fclose(f);
    }
    /* sem fonte propria: usa a normal (se houver) */
    if (id != F_NORMAL && F[F_NORMAL].ok) {
        F[id] = F[F_NORMAL];
        return 0;
    }
    return -1;
}

/* cache de glifos */
typedef struct {
    uint32_t cp;
    uint16_t tam;
    uint8_t fonte, usado;
    int l, a, xo, yo, avanco;
    unsigned char *bmp;
} glifo_t;
#define N_CACHE 8192
static glifo_t CACHE[N_CACHE];

static pthread_mutex_t MX_GLIFO = PTHREAD_MUTEX_INITIALIZER;
static glifo_t *glifo_(int fonte, float tam, uint32_t cp);
static glifo_t *glifo(int fonte, float tam, uint32_t cp) {
    pthread_mutex_lock(&MX_GLIFO);
    glifo_t *g = glifo_(fonte, tam, cp);
    pthread_mutex_unlock(&MX_GLIFO);
    return g;
}
static glifo_t *glifo_(int fonte, float tam, uint32_t cp) {
    uint16_t t = (uint16_t)(tam + 0.5f);
    uint32_t h = (cp * 2654435761u ^ (uint32_t)t * 40503u ^ (uint32_t)fonte * 977u) % N_CACHE;
    for (int k = 0; k < N_CACHE; k++) {
        glifo_t *g = &CACHE[(h + k) % N_CACHE];
        if (g->usado && g->cp == cp && g->tam == t && g->fonte == fonte) return g;
        if (!g->usado) {
            stbtt_fontinfo *fi = &F[fonte].info;
            float esc = stbtt_ScaleForPixelHeight(fi, t);
            int av, lsb;
            stbtt_GetCodepointHMetrics(fi, (int)cp, &av, &lsb);
            g->usado = 1;
            g->cp = cp;
            g->tam = t;
            g->fonte = (uint8_t)fonte;
            g->avanco = (int)(av * esc + 0.5f);
            g->bmp = stbtt_GetCodepointBitmap(fi, 0, esc, (int)cp, &g->l, &g->a, &g->xo, &g->yo);
            return g;
        }
    }
    return NULL; /* cache cheia: nao desenha */
}

static uint32_t utf8(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t c = *p++;
    if (c >= 0xF0 && p[0] && p[1] && p[2]) { c = (c & 7) << 18 | (p[0] & 63u) << 12 | (p[1] & 63u) << 6 | (p[2] & 63u); p += 3; }
    else if (c >= 0xE0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63u) << 6 | (p[1] & 63u); p += 2; }
    else if (c >= 0xC0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63u); p += 1; }
    *s = (const char *)p;
    return c;
}

static int linha(int fonte, float tam, float x, float y, const char *s, const char *fim, uint32_t cor, int alfa, int desenhar) {
    if (!F[fonte].ok) return 0;
    stbtt_fontinfo *fi = &F[fonte].info;
    float esc = stbtt_ScaleForPixelHeight(fi, (float)(int)(tam + 0.5f));
    int asc, desc, gap;
    stbtt_GetFontVMetrics(fi, &asc, &desc, &gap);
    int base = (int)(y + asc * esc + 0.5f);
    float cx = x;
    while (*s && (!fim || s < fim)) {
        uint32_t cp = utf8(&s);
        glifo_t *g = glifo(fonte, tam, cp);
        if (!g) break;
        if (desenhar && g->bmp)
            for (int j = 0; j < g->a; j++) {
                int yy = base + g->yo + j;
                if (yy < YLO || yy >= YHI) continue;
                for (int i = 0; i < g->l; i++) {
                    int c = g->bmp[j * g->l + i];
                    if (c) ponto((int)cx + g->xo + i, yy, cor, c * alfa / 255);
                }
            }
        cx += g->avanco;
    }
    return (int)(cx - x);
}

int d_texto(int fonte, float tam, float x, float y, const char *s, uint32_t cor, int alfa) {
    return linha(fonte, tam, x, y, s, NULL, cor, alfa, 1);
}

int d_largura(int fonte, float tam, const char *s) { return linha(fonte, tam, 0, 0, s, NULL, 0, 0, 0); }

int d_texto_caixa(int fonte, float tam, float x, float y, float largura, int max_linhas, float entrelinha,
                  const char *s, uint32_t cor, int alfa, int centrado) {
    int n = 0;
    while (*s && n < max_linhas) {
        while (*s == ' ') s++;
        /* junta palavras enquanto couberem */
        const char *ini = s, *corte = NULL, *p = s;
        while (*p) {
            const char *q = p;
            while (*q && *q != ' ') q++;
            if (corte && linha(fonte, tam, 0, 0, ini, q, 0, 0, 0) > largura) break; /* esta palavra ja nao cabe */
            corte = q;
            p = q;
            while (*p == ' ') p++;
        }
        if (!corte) break;
        /* ultima linha permitida e ainda sobra texto (ou a palavra nao cabe): corta com "..." */
        int ultima = n == max_linhas - 1 && (*p || linha(fonte, tam, 0, 0, ini, corte, 0, 0, 0) > largura);
        char buf[512];
        size_t k = (size_t)(corte - ini);
        if (k > sizeof buf - 8) k = sizeof buf - 8;
        memcpy(buf, ini, k);
        buf[k] = 0;
        if (ultima) {
            /* tira letras ate caber com "..." */
            while (k > 0 && linha(fonte, tam, 0, 0, buf, NULL, 0, 0, 0) + d_largura(fonte, tam, "\xE2\x80\xA6") > largura) {
                k--;
                while (k > 0 && ((unsigned char)buf[k] & 0xC0) == 0x80) k--;
                buf[k] = 0;
            }
            while (k > 0 && buf[k - 1] == ' ') buf[--k] = 0;
            strcat(buf, "\xE2\x80\xA6");
        }
        float lx = x;
        if (centrado) lx = x + (largura - d_largura(fonte, tam, buf)) / 2;
        d_texto(fonte, tam, lx, y + n * entrelinha, buf, cor, alfa);
        n++;
        s = corte;
        if (ultima) break;
    }
    return n;
}
