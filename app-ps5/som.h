/* Sons curtos gerados no momento (sem ficheiros): navegar, abrir, voltar, conquista. */
#pragma once
#include <stdint.h>

enum { SOM_MOVER, SOM_ABRIR, SOM_VOLTAR, SOM_ABA, SOM_CONQUISTA };

void som_tocar(int tipo);
void som_ligado(int sim);
/* enche `buf` com `frames` amostras estereo de 16 bits a 48 kHz (chamado pela thread de audio) */
void som_gerar(int16_t *buf, int frames);

/* plataforma (ps5ecra.c / pc_ecra.c): abre a saida de audio e comeca a tocar; 0 = ok.
 * Em diag fica o que aconteceu (codigos), para o registo app.txt. */
#include <stddef.h>
int audio_abrir(char *diag, size_t m);
