#pragma once
#include <stddef.h>

#define MAX_NPWR_JOGO 8

/* le um ficheiro inteiro (malloc; o chamador liberta). NULL se falhar ou for maior que `max` */
unsigned char *ler_ficheiro(const char *caminho, size_t max, size_t *n);

/* NPWR de um jogo, a partir do npbind.dat em /system_data/priv/appmeta/<TITLE>/ ; devolve quantos */
int npwr_do_jogo(const char *titleid, char npwr[][13], int max);

/* pacote com o tropconf.json e os tropmeta_*.json do TROPHY.UCP (nome\0 | u32 BE | bytes) para /api/vigia/catalogo */
unsigned char *pacote_catalogo(const char *npwr, size_t *n);

/* uma entrada do TROPHY.UCP (ex.: "trop0011.png"); malloc, o chamador liberta */
unsigned char *ucp_extrair(const char *npwr, const char *nome, size_t *n);

/* nome do jogo (param.json); escreve "" se nao souber */
void titulo_do_jogo(const char *titleid, char *out, size_t max);

/* copia `s` para `out` escapado para JSON */
void json_escapar(const char *s, char *out, size_t max);
