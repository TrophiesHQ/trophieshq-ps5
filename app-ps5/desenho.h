/* Desenho por software num buffer 0xAABBGGRR (linear), com texto via stb_truetype. */
#pragma once
#include <stdint.h>

#define COR(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

enum { F_NORMAL, F_MEDIO, F_NEGRITO, N_FONTES };

void d_alvo(uint32_t *px, int largura, int altura);
/* so desenha nas linhas [y0, y1) (vale para a thread que chama: cada nucleo desenha a sua faixa) */
void d_faixa(int y0, int y1);
int d_faixa_y0(void);
int d_faixa_y1(void);
void d_gradiente_vertical(uint32_t topo, uint32_t baixo);
void d_retangulo(int x, int y, int l, int a, uint32_t cor, int alfa);
void d_ret_arredondado(float x, float y, float l, float a, float raio, uint32_t cor, int alfa);
void d_contorno_arredondado(float x, float y, float l, float a, float raio, float esp, uint32_t cor, int alfa);
void d_circulo(float cx, float cy, float r, uint32_t cor, int alfa);
/* arco de anel a partir do topo, no sentido dos ponteiros, `frac` de 0 a 1 */
void d_anel(float cx, float cy, float r_ext, float r_int, float frac, uint32_t cor, int alfa);
/* brilho radial suave */
void d_brilho(float cx, float cy, float r, uint32_t cor, int alfa);
void d_linha_grossa(float x0, float y0, float x1, float y1, float esp, uint32_t cor, int alfa);

/* imagem t x t em RGBA a partir de (x, y); `cinza` = sem cor e mais escura;
 * raio > 0 recorta num circulo com esse raio, centrado na imagem */
void d_imagem(const unsigned char *rgba, int t, float x, float y, int alfa, int cinza, float raio);

/* fontes: carrega o primeiro ficheiro que existir da lista (terminada em NULL) */
int d_fonte(int id, const char *const *caminhos);
/* texto numa linha; (x, y) = canto superior esquerdo da linha; devolve a largura */
int d_texto(int fonte, float tam, float x, float y, const char *utf8, uint32_t cor, int alfa);
int d_largura(int fonte, float tam, const char *utf8);
/* texto com quebra de linha; corta com "..." se passar de max_linhas; devolve as linhas usadas */
int d_texto_caixa(int fonte, float tam, float x, float y, float largura, int max_linhas, float entrelinha,
                  const char *utf8, uint32_t cor, int alfa, int centrado);
