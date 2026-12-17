/* Verificacao de assinaturas Ed25519 (RFC 8032) para as atualizacoes do vigia e da app. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t h[8];
    uint8_t buf[128];
    size_t n;       /* bytes em buf */
    uint64_t total; /* bytes ja processados */
} sha512_t;

void sha512_inicio(sha512_t *c);
void sha512_juntar(sha512_t *c, const void *d, size_t n);
void sha512_fim(sha512_t *c, uint8_t out[64]);

/* Verifica `assinatura` (64 bytes) da mensagem cabecalho||corpo com a chave publica `chave` (32 bytes).
 * Devolve 1 se for valida, 0 se nao. */
int ed25519_verificar(const uint8_t assinatura[64], const uint8_t chave[32],
                      const void *cabecalho, size_t ncab, const void *corpo, size_t ncorpo);
