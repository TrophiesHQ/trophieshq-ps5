/* Cliente HTTP minimo: http:// ou https:// (TLS em canal.c). */
#include "rede.h"
#include "canal.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>

unsigned char *http_get(const char *api, const char *caminho, size_t max, size_t *n) {
    char host[160], cab[1024];
    *n = 0;
    canal_t *s = canal_abrir(api, host, sizeof host, 10, NULL, 0);
    if (!s) return NULL;
    int nc = snprintf(cab, sizeof cab, "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: TrophiesHQ-PS5\r\nConnection: close\r\n\r\n", caminho, host);
    size_t cap = 64 * 1024, f = 0, limite = max + 16 * 1024; /* folga para os cabecalhos e o "chunked" */
    unsigned char *buf = NULL;
    if (nc <= 0 || (size_t)nc >= sizeof cab || canal_escrever(s, cab, (size_t)nc) != 0 || !(buf = malloc(cap + 1))) {
        canal_fechar(s);
        free(buf);
        return NULL;
    }
    for (;;) {
        if (f == cap) {
            if (cap >= limite) { free(buf); canal_fechar(s); return NULL; }
            cap = cap * 2 > limite ? limite : cap * 2;
            unsigned char *b2 = realloc(buf, cap + 1);
            if (!b2) { free(buf); canal_fechar(s); return NULL; }
            buf = b2;
        }
        long r = canal_ler(s, buf + f, cap - f);
        if (r < 0) { free(buf); canal_fechar(s); return NULL; }
        if (r == 0) break;
        f += (size_t)r;
    }
    canal_fechar(s);
    buf[f] = 0;
    int codigo = 0;
    char *corpo = strstr((char *)buf, "\r\n\r\n");
    if (sscanf((char *)buf, "HTTP/1.%*d %d", &codigo) != 1 || codigo != 200 || !corpo) { free(buf); return NULL; }
    *corpo = 0; /* os cabecalhos passam a ser uma string */
    corpo += 4;
    size_t tam = f - (size_t)((unsigned char *)corpo - buf);
    /* cabecalhos em minusculas (ja terminados em \0) para procurar sem ligar a maiusculas */
    for (unsigned char *c = buf; *c; c++) *c = (unsigned char)tolower(*c);
    int chunked = strstr((char *)buf, "\r\ntransfer-encoding: chunked") != NULL;
    long declarado = -1;
    char *cl = strstr((char *)buf, "\r\ncontent-length:");
    if (cl) declarado = atol(cl + 17);
    size_t saida = 0;
    if (chunked) {
        /* junta os pedacos no proprio buffer (a saida nunca passa a frente da leitura) */
        char *p = corpo, *fim = corpo + tam;
        for (;;) {
            char *eol = strstr(p, "\r\n");
            if (!eol || eol >= fim) { free(buf); return NULL; }
            size_t k = strtoul(p, NULL, 16);
            p = eol + 2;
            if (k == 0) break;
            if (k > (size_t)(fim - p)) { free(buf); return NULL; }
            memmove(corpo + saida, p, k);
            saida += k;
            p += k + 2;
        }
    } else {
        if (declarado >= 0 && (size_t)declarado != tam) { free(buf); return NULL; } /* ligacao cortada a meio */
        saida = tam;
        memmove(buf, corpo, tam);
        corpo = (char *)buf;
    }
    if (saida > max) { free(buf); return NULL; }
    if (corpo != (char *)buf) memmove(buf, corpo, saida);
    buf[saida] = 0;
    *n = saida;
    return buf;
}

int http_post(const char *api, const char *chave, const char *caminho, const char *tipo,
              const void *corpo, size_t n, char *resp, size_t max_resp) {
    char host[160], cab[1024];
    if (resp && max_resp) resp[0] = 0;
    canal_t *s = canal_abrir(api, host, sizeof host, 10, NULL, 0);
    if (!s) return -1;

    int nc = snprintf(cab, sizeof cab,
                      "POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: TrophiesHQ-PS5\r\nAuthorization: Bearer %s\r\n"
                      "Content-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                      caminho, host, chave, tipo, n);
    int codigo = -1;
    if (nc > 0 && (size_t)nc < sizeof cab && canal_escrever(s, cab, (size_t)nc) == 0 && canal_escrever(s, corpo, n) == 0) {
        /* le a resposta toda (Connection: close) */
        static char buf[64 * 1024];
        size_t f = 0;
        long r;
        while (f < sizeof buf - 1 && (r = canal_ler(s, buf + f, sizeof buf - 1 - f)) > 0) f += (size_t)r;
        buf[f] = 0;
        if (sscanf(buf, "HTTP/1.%*d %d", &codigo) != 1) codigo = -1;
        char *c = strstr(buf, "\r\n\r\n");
        if (c && resp && max_resp) {
            c += 4;
            /* o Next pode responder em "chunked": aproveita so o 1.o pedaco (as respostas sao pequenas) */
            if (strstr(buf, "chunked") && strchr(c, '\n')) c = strchr(c, '\n') + 1;
            strncpy(resp, c, max_resp - 1);
            resp[max_resp - 1] = 0;
            char *t = strstr(resp, "\r\n0\r\n"); /* fim do "chunked" */
            if (t) *t = 0;
            size_t k = strlen(resp);
            while (k && (resp[k - 1] == '\r' || resp[k - 1] == '\n')) resp[--k] = 0;
        }
    }
    canal_fechar(s);
    return codigo;
}
