/* Trabalho dividido em faixas horizontais do ecra, por varios nucleos. */
#pragma once

/* fn(y0, y1, arg) e chamada uma vez por faixa [y0, y1), em paralelo; volta quando todas acabam */
void paralelo_faixas(int altura, void (*fn)(int y0, int y1, void *arg), void *arg);
/* quantas faixas (= threads) se usam */
int paralelo_n(void);
