#ifndef TRP_H
#define TRP_H
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>

typedef struct {
    FILE *f;
    uint32_t n;            /* numero de entradas */
    uint32_t tam_entrada;  /* stride da tabela de entradas */
} trp_t;

typedef struct {
    char nome[33];
    uint64_t pos;
    uint64_t len;
    uint32_t flag;         /* 0 = PNG, 3 = .ESFM cifrado */
} trp_entrada_t;

int trp_abrir(const char *caminho, trp_t *t);
void trp_fechar(trp_t *t);
int trp_percorrer(trp_t *t, int (*cb)(const trp_entrada_t *, void *), void *ctx);
unsigned char *trp_ler(trp_t *t, const trp_entrada_t *e, size_t *n);
int trp_num_icone(const char *nome); /* TROPnnn.PNG -> nnn; -1 caso contrario */

#endif
