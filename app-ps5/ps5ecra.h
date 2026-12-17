/* Ecra e comando da PS5 (VideoOut + Pad).
 * Prototipos, estruturas e constantes adaptados do port SDL para PS5
 * (ps5-payload-dev/SDL, src/video/ps5 e src/joystick/ps5; licenca zlib,
 *  Copyright (C) 1997-2024 Sam Lantinga e (C) 2026 John Tornblom). Versao alterada. */
#pragma once
#include <stdint.h>
#include <stddef.h>

#define ECRA_L 1920
#define ECRA_A 1080

#define BOTAO_OPTIONS  0x0008
#define BOTAO_CIMA     0x0010
#define BOTAO_DIREITA  0x0020
#define BOTAO_BAIXO    0x0040
#define BOTAO_ESQUERDA 0x0080
#define BOTAO_L2       0x0100
#define BOTAO_R2       0x0200
#define BOTAO_L1       0x0400
#define BOTAO_R1       0x0800
#define BOTAO_TRIANGULO 0x1000
#define BOTAO_CIRCULO  0x2000
#define BOTAO_X        0x4000
#define BOTAO_QUADRADO 0x8000

/* abre o ecra; devolve 0 se correu bem (e escreve o motivo em `erro` se nao) */
int ecra_abrir(char *erro, size_t max);
/* buffer onde se desenha: ECRA_L x ECRA_A pixeis 0xAABBGGRR (linear) */
uint32_t *ecra_pixeis(void);
/* mostra o que esta no buffer */
void ecra_mostrar(void);
void ecra_fechar(void);
/* segundos desde o arranque (no PC de testes: 1/60 s por imagem) */
double ecra_tempo(void);
/* raiz dos ficheiros: "" na PS5; no PC a variavel RAIZ */
const char *ecra_raiz(void);
/* 1 se a lingua do sistema for portugues (Portugal ou Brasil); no PC vem da variavel LINGUA=pt */
int ecra_lingua_pt(void);

/* comando: botoes premidos agora (mascara BOTAO_*), 0 se nao houver comando */
int comando_abrir(char *erro, size_t max);
uint32_t comando_botoes(void);
void comando_fechar(void);
