/* Prototipo: prova que conseguimos desenhar no ecra da PS5 e ler o comando.
 * Degrade + quadrado que se mexe com as setas. Sai com O, ou ao fim de 30 s. */
#include "ps5ecra.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

int sceKernelSendNotificationRequest(int, void *, size_t, int);
static void avisar(const char *t) {
    struct { char inutil[45]; char m[3075]; } p;
    memset(&p, 0, sizeof p);
    strncpy(p.m, t, sizeof p.m - 1);
    sceKernelSendNotificationRequest(0, &p, sizeof p, 0);
}

static void retangulo(uint32_t *px, int x0, int y0, int l, int a, uint32_t cor) {
    for (int y = y0; y < y0 + a; y++)
        if (y >= 0 && y < ECRA_A)
            for (int x = x0; x < x0 + l; x++)
                if (x >= 0 && x < ECRA_L) px[y * ECRA_L + x] = cor;
}

int main(void) {
    char erro[128] = "";
    if (ecra_abrir(erro, sizeof erro)) {
        char m[200];
        snprintf(m, sizeof m, "Teste ecra falhou: %s", erro);
        avisar(m);
        return 1;
    }
    int tem_comando = comando_abrir(erro, sizeof erro) == 0;
    if (!tem_comando) {
        char m[200];
        snprintf(m, sizeof m, "Ecra OK, comando falhou: %s", erro);
        avisar(m);
    }
    int qx = 900, qy = 480;
    time_t inicio = time(NULL);
    while (time(NULL) - inicio < 60) {
        uint32_t b = tem_comando ? comando_botoes() : 0;
        if (b & BOTAO_CIRCULO) break;
        if (b & BOTAO_ESQUERDA) qx -= 12;
        if (b & BOTAO_DIREITA) qx += 12;
        if (b & BOTAO_CIMA) qy -= 12;
        if (b & BOTAO_BAIXO) qy += 12;
        uint32_t *px = ecra_pixeis();
        for (int y = 0; y < ECRA_A; y++) {
            uint32_t r = 20 + y * 40 / ECRA_A, g = 10, bl = 40 + y * 90 / ECRA_A;
            uint32_t cor = 0xFF000000u | bl << 16 | g << 8 | r; /* 0xAABBGGRR */
            for (int x = 0; x < ECRA_L; x++) px[y * ECRA_L + x] = cor;
        }
        uint32_t corq = (b & BOTAO_X) ? 0xFF3CC8FFu : 0xFFFFB347u;
        retangulo(px, qx, qy, 120, 120, corq);
        retangulo(px, 0, 0, (int)((time(NULL) - inicio) * ECRA_L / 60), 8, 0xFFFFFFFFu);
        ecra_mostrar();
    }
    comando_fechar();
    ecra_fechar();
    avisar("Teste ecra terminado");
    return 0;
}
