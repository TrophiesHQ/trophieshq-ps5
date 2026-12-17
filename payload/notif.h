#ifndef NOTIF_H
#define NOTIF_H
#include <stddef.h>

typedef struct {
    char npwr[16];      /* NPWRxxxxx_00 */
    int  trofeu;        /* numero do trofeu */
    char grau;          /* 'B' 'S' 'G' 'P' */
    char jogo[128];     /* trophySetName */
    char nome[128];     /* nome do trofeu */
    char descricao[256];/* secondaryText */
    char quando[32];    /* updatedDateTime ISO */
} notif_trofeu_t;

int notif_varrer(const unsigned char *buf, size_t n,
                 void (*cb)(const notif_trofeu_t *, void *), void *ctx);
int notif_ler(const char *caminho, void (*cb)(const notif_trofeu_t *, void *), void *ctx);

#endif
