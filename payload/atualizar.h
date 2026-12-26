#pragma once

/* porta local do vigia (menu da app e "so um de cada vez"); ate ao vigia 9 era a 9030, que o nexHEN usa */
#define PORTA_VIGIA 9037
#define CAMINHO_VIGIA "/data/etaHEN/payloads/vigia-conquistas.elf"
#define CAMINHO_APP "/data/homebrew/Conquistas/eboot.elf"
#define CAMINHO_VERSOES "/data/conquistas/versoes.ini"

/* Pergunta ao site se ha versoes novas do vigia e da app; descarrega, confirma a assinatura Ed25519 e substitui.
 * Devolve 1 se o proprio vigia foi atualizado (quem chama deve relancar-se), 0 caso contrario. */
int atualizar(const char *api, void (*registar)(const char *fmt, ...));

/* versao instalada de um componente ("vigia"/"app") segundo versoes.ini; 0 se nao souber */
int versao_instalada(const char *componente);
void guardar_versao(const char *componente, int versao);

/* envia um .elf para o carregador de payloads local (127.0.0.1:9021); 0 = ok */
int enviar_payload(const char *caminho);
