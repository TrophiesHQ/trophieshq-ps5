#include "paralelo.h"
#include <pthread.h>
#include <stdlib.h>

/* a PS5 da a uma app 6-7 nucleos; o principal tambem trabalha */
#ifndef N_FAIXAS
#define N_FAIXAS 6
#endif

static pthread_mutex_t MX = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t COMECA = PTHREAD_COND_INITIALIZER, ACABOU = PTHREAD_COND_INITIALIZER;
static void (*FN)(int, int, void *);
static void *ARG;
static int ALTURA, GERACAO, FALTAM, NT = 1, INICIADO;

static void faixa(int k) {
    int y0 = ALTURA * k / NT, y1 = ALTURA * (k + 1) / NT;
    FN(y0, y1, ARG);
}

static void *trabalhador(void *p) {
    int k = (int)(long)p, vista = 0;
    for (;;) {
        pthread_mutex_lock(&MX);
        while (GERACAO == vista) pthread_cond_wait(&COMECA, &MX);
        vista = GERACAO;
        pthread_mutex_unlock(&MX);
        faixa(k);
        pthread_mutex_lock(&MX);
        if (--FALTAM == 0) pthread_cond_signal(&ACABOU);
        pthread_mutex_unlock(&MX);
    }
    return NULL;
}

int paralelo_n(void) { return NT; }

void paralelo_faixas(int altura, void (*fn)(int, int, void *), void *arg) {
    if (!INICIADO) {
        INICIADO = 1;
        /* so conta as threads que arrancaram (se falharem, faz-se com menos) */
        for (long k = 1; k < N_FAIXAS; k++) {
            pthread_t t;
            if (pthread_create(&t, NULL, trabalhador, (void *)(long)NT) != 0) break;
            pthread_detach(t);
            NT++;
        }
    }
    pthread_mutex_lock(&MX);
    FN = fn;
    ARG = arg;
    ALTURA = altura;
    FALTAM = NT - 1;
    GERACAO++;
    pthread_cond_broadcast(&COMECA);
    pthread_mutex_unlock(&MX);
    faixa(0); /* a faixa 0 e feita por quem chama */
    pthread_mutex_lock(&MX);
    while (FALTAM > 0) pthread_cond_wait(&ACABOU, &MX);
    pthread_mutex_unlock(&MX);
}
