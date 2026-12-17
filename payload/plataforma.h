/* Tudo o que depende da PS5 fica aqui, para o resto do codigo compilar e ser testado no PC (Linux/WSL). */
#pragma once
#include <stddef.h>

typedef struct {
    char titleid[16];  /* ex.: PPSA01325 (vazio = nenhum jogo em primeiro plano) */
    int ok;            /* 1 = conseguiu perguntar ao sistema; 0 = nao sabe (os trofeus ficam em pausa) */
} primeiro_plano_t;

/* jogo/app em primeiro plano */
primeiro_plano_t plat_primeiro_plano(void);

/* notificacao no canto do ecra da PS5 */
void plat_notificar(const char *texto);

/* raiz dos caminhos: "" na PS5; no PC de testes vem da variavel RAIZ (pasta com copias dos ficheiros) */
const char *plat_raiz(void);
