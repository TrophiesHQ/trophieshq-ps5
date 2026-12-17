/* Versao de testes no PC: em vez de mostrar, guarda imagens (PPM) e le botoes de um "guiao".
 *   FOTOS=30,90       imagens a guardar (numero da imagem)
 *   TECLAS=20:X,60:O  botoes premidos numa imagem (X O T=triangulo Q=quadrado M=options L=L1 R=R1 K=L2 P=R2 C=cima B=baixo E=esq D=dir)
 *   FRAMES=120        termina depois de N imagens
 *   RAIZ=/pasta       pasta que imita a PS5 (fontes, config.ini) */
#include "ps5ecra.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint32_t *PX;
static long FRAME;

int ecra_abrir(char *erro, size_t max) {
    PX = calloc((size_t)ECRA_L * ECRA_A, 4);
    if (!PX) { snprintf(erro, max, "sem memoria"); return -1; }
    return 0;
}
uint32_t *ecra_pixeis(void) { return PX; }
double ecra_tempo(void) { return FRAME / 60.0; }
const char *ecra_raiz(void) { const char *r = getenv("RAIZ"); return r ? r : "."; }
int ecra_lingua_pt(void) { const char *l = getenv("LINGUA"); return l && !strncmp(l, "pt", 2); }

static int na_lista(const char *lista, long n) {
    if (!lista) return 0;
    for (const char *p = lista; *p;) {
        if (atol(p) == n) return 1;
        p = strchr(p, ',');
        if (!p) break;
        p++;
    }
    return 0;
}

void ecra_mostrar(void) {
    if (na_lista(getenv("FOTOS"), FRAME)) {
        char c[600];
        snprintf(c, sizeof c, "%s/foto_%03ld.ppm", ecra_raiz(), FRAME);
        FILE *f = fopen(c, "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", ECRA_L, ECRA_A);
            for (long i = 0; i < (long)ECRA_L * ECRA_A; i++) {
                unsigned char rgb[3] = {(unsigned char)PX[i], (unsigned char)(PX[i] >> 8), (unsigned char)(PX[i] >> 16)};
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
            printf("foto %s\n", c);
        }
    }
    FRAME++;
#ifndef SEM_PAUSA
    usleep(16000); /* ritmo parecido com o da TV, para a thread de rede ter tempo */
#endif
    const char *fr = getenv("FRAMES");
    if (fr && FRAME >= atol(fr)) exit(0);
}
void ecra_fechar(void) { free(PX); }

int comando_abrir(char *erro, size_t max) { return 0; }
int audio_abrir(char *diag, size_t m) { snprintf(diag, m, "PC de testes"); return -1; } /* no PC nao ha som */
void comando_fechar(void) {}

uint32_t comando_botoes(void) {
    const char *t = getenv("TECLAS");
    uint32_t b = 0;
    for (const char *p = t; p && *p;) {
        long n = atol(p);
        const char *dp = strchr(p, ':');
        if (!dp) break;
        if (n == FRAME)
            switch (dp[1]) {
            case 'X': b |= BOTAO_X; break;
            case 'O': b |= BOTAO_CIRCULO; break;
            case 'T': b |= BOTAO_TRIANGULO; break;
            case 'C': b |= BOTAO_CIMA; break;
            case 'B': b |= BOTAO_BAIXO; break;
            case 'E': b |= BOTAO_ESQUERDA; break;
            case 'D': b |= BOTAO_DIREITA; break;
            case 'Q': b |= BOTAO_QUADRADO; break;
            case 'M': b |= BOTAO_OPTIONS; break;
            case 'L': b |= BOTAO_L1; break;
            case 'R': b |= BOTAO_R1; break;
            case 'K': b |= BOTAO_L2; break;
            case 'P': b |= BOTAO_R2; break;
            }
        p = strchr(dp, ',');
        if (!p) break;
        p++;
    }
    return b;
}
