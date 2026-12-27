/* Dados do site (/api/app/resumo) */
#pragma once
#include <stddef.h>

typedef struct {
    int trofeu, pontos;
    char grau;          /* P G S B */
    char estado;        /* V verificado, H historico, X ganha mas nao conta, - por desbloquear */
    char quando[20];    /* "2026-12-11 12:47" (UTC) */
    char nome[160];
    char descricao[320];
    char modo;          /* RetroAchievements: H hardcore, S softcore; 0 nos outros */
    float raridade;     /* % de jogadores que a tem; -1 = sem dados (RA ou site antigo) */
    char fonte;         /* P = importada da PSN; 0 = vigia */
} conq_t;

typedef struct {
    char npwr[16];      /* NPWRxxxxx_00, ou RA<id> nos jogos do RetroAchievements */
    char titulo[160];
    int ganhas, total, pontos, pontos_total;
    char plataforma[12]; /* PS5, PS3, PS2, PS1, PSP... (vazio num site antigo) */
    int ra;             /* 1 = vem do RetroAchievements */
    int psn;            /* 1 = so veio da PSN (nenhuma consola o viu) */
    conq_t *c;
    int nc;
} jogo_t;

typedef struct {
    char nome[64];
    int pontos, ganhas, total; /* so o que o vigia verificou */
    int tem_ra;                /* conta do RetroAchievements ligada */
    char ra_nome[64];
    int ra_hc, ra_sc;          /* pontos hardcore / softcore (so jogos Sony) */
    int posicao, jogadores;    /* ranking por pontos (posicao 0 = fora / site antigo) */
    int tem_estado;            /* 1 se o site mandou o estado desta consola: */
    int e_vigia, e_ps5debug;   /*   o vigia esta a dar sinal / consegue ver o jogo aberto */
    int e_desde;               /*   segundos desde o ultimo sinal (-1 = nunca) */
    jogo_t *j;
    int nj;
} resumo_t;

/* le /data/conquistas/config.ini (api= e chave=); 0 se tiver as duas (o que houver fica escrito na mesma) */
int dados_config(const char *raiz, char *api, size_t ma, char *chave, size_t mc);
/* escreve o config.ini (o vigia le-o de novo sozinho); 0 = ok */
int dados_guardar_config(const char *raiz, const char *api, const char *chave);

/* ligar a uma conta com um codigo (o dono escreve-o na pagina da conta do site).
   novo: 0 = ok (codigo e segredo escritos), -1 = erro (motivo em erro)
   estado: 0 = a espera, 1 = confirmado (chave e utilizador escritos), 2 = expirou, -1 = erro de rede */
int dados_emparelhar_novo(const char *api, const char *nome, char *codigo, size_t mc, char *segredo, size_t ms, int *minutos, char *erro, size_t me);
int dados_emparelhar_estado(const char *api, const char *segredo, char *chave, size_t mc, char *utilizador, size_t mu);
/* pede o resumo ao site; 0 = ok, -2 = chave invalida (401), -1 = outro erro (motivo em `erro`) */
int dados_obter(const char *api, const char *chave, resumo_t *r, char *erro, size_t me);
void dados_libertar(resumo_t *r);
/* copia de seguranca: cada resumo recebido fica neste ficheiro (definir uma vez, no arranque) */
void dados_cache(const char *ficheiro);
/* le a ultima copia guardada; 0 = ok (idade em segundos em *idade), -1 = nao ha */
int dados_ler_cache(resumo_t *r, long *idade);

/* imagem t x t em RGBA (malloc): 0 = ok, 1 = ainda nao existe no site, -1 = erro de rede */
int dados_imagem(const char *api, const char *chave, const char *npwr, const char *nome, int t, unsigned char **rgba);

typedef struct {
    int id, trofeu, pontos;
    char grau;
    char npwr[16];
    char jogo[160];
    char nome[160];
} novidade_t;
/* conquistas verificadas com id > desde; escreve o ultimo id. Devolve quantas (ou -1 se falhar) */
int dados_novidades(const char *api, const char *chave, int desde, int *ultimo, novidade_t *out, int max);
