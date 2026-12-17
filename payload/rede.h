#pragma once
#include <stddef.h>

/* POST http://host:porta/caminho ; devolve o codigo HTTP (ou -1) e o corpo da resposta em `resp` (terminado em \0) */
/* GET http://host:porta/caminho ; so aceita 200. Devolve o corpo (malloc, com \0 a mais no fim; o chamador liberta)
 * e o tamanho em *n; NULL se falhar ou passar de `max` bytes. Percebe "chunked". */
unsigned char *http_get(const char *api, const char *caminho, size_t max, size_t *n);

int http_post(const char *api, const char *chave, const char *caminho, const char *tipo,
              const void *corpo, size_t n, char *resp, size_t max_resp);
