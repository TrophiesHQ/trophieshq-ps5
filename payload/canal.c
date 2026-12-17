/* Ligacao http:// ou https:// por cima dos sockets normais. O TLS e da BearSSL (bearssl/, MIT):
 * o libSceHttp do sistema nao resolve nomes dentro de um payload e nao conhece a raiz ISRG Root X2. */
#include "canal.h"
#include "ancoras.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>

struct canal {
    int s;
    int tls;
    br_ssl_client_context sc;
    br_x509_minimal_context xc;
    br_sslio_context io;
    unsigned char buf[BR_SSL_BUFSIZE_BIDI];
};

static int sock_ler(void *ctx, unsigned char *b, size_t n) {
    for (;;) {
        ssize_t r = recv(*(int *)ctx, b, n, 0);
        if (r > 0) return (int)r;
        if (r < 0 && errno == EINTR) continue;
        return -1; /* fim ou erro (inclui o tempo limite) */
    }
}

static int sock_escrever(void *ctx, const unsigned char *b, size_t n) {
    for (;;) {
        ssize_t r = send(*(int *)ctx, b, n, 0);
        if (r > 0) return (int)r;
        if (r < 0 && errno == EINTR) continue;
        return -1;
    }
}

#include <stdarg.h>
static void falhar(char *erro, size_t me, const char *fmt, ...) {
    if (!erro || !me) return;
    va_list a;
    va_start(a, fmt);
    vsnprintf(erro, me, fmt, a);
    va_end(a);
}

canal_t *canal_abrir(const char *api, char *host_cab, size_t mh, int segundos, char *erro, size_t me) {
    int tls;
    const char *p;
    if (!strncmp(api, "https://", 8)) { tls = 1; p = api + 8; }
    else if (!strncmp(api, "http://", 7)) { tls = 0; p = api + 7; }
    else { falhar(erro, me, "o endereço do site tem de começar por https:// ou http://"); return NULL; }

    char host[128], sp[8];
    size_t n = strcspn(p, ":/");
    if (!n || n >= sizeof host) { falhar(erro, me, "endereço do site inválido"); return NULL; }
    memcpy(host, p, n);
    host[n] = 0;
    int normal = tls ? 443 : 80, porta = p[n] == ':' ? atoi(p + n + 1) : normal;
    if (porta <= 0 || porta > 65535) { falhar(erro, me, "porta inválida em %s", api); return NULL; }
    if (host_cab && mh) {
        if (porta == normal) snprintf(host_cab, mh, "%s", host);
        else snprintf(host_cab, mh, "%s:%d", host, porta);
    }
    snprintf(sp, sizeof sp, "%d", porta);

    struct addrinfo dica, *res = NULL;
    memset(&dica, 0, sizeof dica);
    dica.ai_family = AF_INET;
    dica.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, sp, &dica, &res) != 0 || !res) { falhar(erro, me, "não encontro %s", host); return NULL; }
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s >= 0) {
        struct timeval to = {segundos > 0 ? segundos : 10, 0};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
        if (connect(s, res->ai_addr, res->ai_addrlen) != 0) { close(s); s = -1; }
    }
    freeaddrinfo(res);
    if (s < 0) { falhar(erro, me, "o site (%s) não responde", host); return NULL; }

    canal_t *c = calloc(1, tls ? sizeof *c : offsetof(canal_t, sc));
    if (!c) { close(s); falhar(erro, me, "sem memória"); return NULL; }
    c->s = s;
    c->tls = tls;
    if (!tls) return c;

    br_ssl_client_init_full(&c->sc, &c->xc, TAs, TAs_NUM);
    unsigned char semente[32];
    arc4random_buf(semente, sizeof semente);
    br_ssl_engine_inject_entropy(&c->sc.eng, semente, sizeof semente);
    br_ssl_engine_set_buffer(&c->sc.eng, c->buf, sizeof c->buf, 1);
    if (!br_ssl_client_reset(&c->sc, host, 0)) {
        falhar(erro, me, "TLS: não arrancou (erro %d)", br_ssl_engine_last_error(&c->sc.eng));
        canal_fechar(c);
        return NULL;
    }
    br_sslio_init(&c->io, &c->sc.eng, sock_ler, &c->s, sock_escrever, &c->s);
    /* o aperto de mao (e a verificacao do certificado) acontece ja aqui, para o erro ser claro */
    if (br_sslio_flush(&c->io) != 0 || br_ssl_engine_current_state(&c->sc.eng) == BR_SSL_CLOSED) {
        int e = br_ssl_engine_last_error(&c->sc.eng);
        if (e >= BR_ERR_X509_OK && e < BR_ERR_X509_OK + 64)
            falhar(erro, me, "TLS: o certificado de %s não é válido (erro %d)", host, e);
        else
            falhar(erro, me, "TLS: falhou a ligação segura a %s (erro %d)", host, e);
        canal_fechar(c);
        return NULL;
    }
    return c;
}

int canal_escrever(canal_t *c, const void *b, size_t n) {
    if (!c->tls) {
        size_t f = 0;
        while (f < n) {
            int r = sock_escrever(&c->s, (const unsigned char *)b + f, n - f);
            if (r <= 0) return -1;
            f += (size_t)r;
        }
        return 0;
    }
    if (n && br_sslio_write_all(&c->io, b, n) != 0) return -1;
    return br_sslio_flush(&c->io) == 0 ? 0 : -1;
}

long canal_ler(canal_t *c, void *b, size_t n) {
    if (!c->tls) {
        ssize_t r = recv(c->s, b, n, 0);
        return r > 0 ? (long)r : r == 0 ? 0 : -1;
    }
    int r = br_sslio_read(&c->io, b, n);
    if (r > 0) return r;
    /* fim normal (close_notify) ou o servidor fechou a ligacao depois da resposta */
    int e = br_ssl_engine_last_error(&c->sc.eng);
    return (e == BR_ERR_OK || e == BR_ERR_IO) ? 0 : -1;
}

void canal_fechar(canal_t *c) {
    if (!c) return;
    /* sem esperar pelo close_notify do servidor: a resposta ja foi lida toda */
    close(c->s);
    free(c);
}
