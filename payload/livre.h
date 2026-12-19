#pragma once
#include <stddef.h>

/*
 * "Modo livre" (como o softcore do RetroAchievements): ajudas do etaHEN ligadas para o jogo aberto.
 * Os troféus ganhos com elas nao contam no site. Escreve em `out` codigos separados por '|', ja prontos
 * para o URL (livre=...): "cheats" e "patch:<nome>" (so patches que nao sao de graficos/desempenho).
 * Devolve quantos encontrou (0 = jogo limpo; `out` fica "").
 */
int modo_livre(const char *titleid, char *out, size_t max);

/* djb2 (hash * 33 ^ c), o mesmo do etaHEN para o nome do ficheiro de definicoes de cada patch */
unsigned long long livre_djb2(const char *s);
