#include "som.h"
#include <math.h>
#include <pthread.h>
#include <string.h>

#define TAXA 48000.0f
#define N_VOZES 12

/* uma voz = um tom que desliza de f0 para f1, com ataque curto e decaimento */
typedef struct { float f0, f1, dur, vol, atraso, t, fase; int ativa; } voz_t;
static voz_t V[N_VOZES];
static pthread_mutex_t M = PTHREAD_MUTEX_INITIALIZER;
static volatile int LIGADO = 1;

void som_ligado(int sim) { LIGADO = sim; }

static void juntar(float f0, float f1, float dur, float vol, float atraso) {
    for (int i = 0; i < N_VOZES; i++)
        if (!V[i].ativa) {
            V[i] = (voz_t){f0, f1, dur, vol, atraso, 0, 0, 1};
            return;
        }
}

void som_tocar(int tipo) {
    if (!LIGADO) return;
    pthread_mutex_lock(&M);
    switch (tipo) {
    case SOM_MOVER: juntar(1650, 1650, 0.030f, 0.045f, 0); break;
    case SOM_ABA: juntar(1100, 1400, 0.045f, 0.055f, 0); break;
    case SOM_ABRIR: juntar(620, 930, 0.080f, 0.080f, 0); break;
    case SOM_VOLTAR: juntar(760, 500, 0.080f, 0.070f, 0); break;
    case SOM_CONQUISTA: { /* arpejo a subir: do, mi, sol, do */
        const float n[] = {1046.5f, 1318.5f, 1568.0f, 2093.0f};
        for (int i = 0; i < 4; i++) juntar(n[i], n[i], 0.55f, 0.075f, i * 0.085f);
        break;
    }
    }
    pthread_mutex_unlock(&M);
}

void som_gerar(int16_t *buf, int frames) {
    pthread_mutex_lock(&M);
    for (int k = 0; k < frames; k++) {
        float s = 0;
        for (int i = 0; i < N_VOZES; i++) {
            voz_t *v = &V[i];
            if (!v->ativa) continue;
            float tt = v->t - v->atraso;
            v->t += 1 / TAXA;
            if (tt < 0) continue;
            if (tt >= v->dur) { v->ativa = 0; continue; }
            float f = v->f0 + (v->f1 - v->f0) * tt / v->dur;
            v->fase += 6.2831853f * f / TAXA;
            if (v->fase > 6.2831853f) v->fase -= 6.2831853f;
            float ataque = tt < 0.004f ? tt / 0.004f : 1;
            float env = ataque * expf(-5.0f * tt / v->dur);
            /* um pouco da oitava por cima: soa a "sino" em vez de apito */
            s += (sinf(v->fase) + 0.25f * sinf(2 * v->fase)) * v->vol * env;
        }
        if (s > 1) s = 1;
        if (s < -1) s = -1;
        int16_t a = (int16_t)(s * 32000);
        buf[2 * k] = buf[2 * k + 1] = a;
    }
    pthread_mutex_unlock(&M);
}
