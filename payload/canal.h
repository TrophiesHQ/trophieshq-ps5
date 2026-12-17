#pragma once
/* Ligacao a um site por http:// ou https:// (TLS com a BearSSL, certificado verificado com as raizes
 * de ancoras.h e o nome do site). Usada pelo vigia, pelo instalador e pela app da PS5. */
#include <stddef.h>

typedef struct canal canal_t;

/* liga a "http(s)://host[:porta][/...]". Em host_cab fica o valor para o cabecalho Host
 * (so o nome se a porta for a normal). Devolve NULL e explica em erro (se dado) se falhar. */
canal_t *canal_abrir(const char *api, char *host_cab, size_t mh, int segundos, char *erro, size_t me);

/* envia tudo; 0 = ok */
int canal_escrever(canal_t *c, const void *b, size_t n);

/* le ate n bytes; > 0 = lidos, 0 = fim da resposta, < 0 = erro */
long canal_ler(canal_t *c, void *b, size_t n);

void canal_fechar(canal_t *c);
