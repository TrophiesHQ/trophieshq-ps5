/* Versoes dos programas da PS5 (numeros inteiros, sobem sempre).
 * O site so manda uma atualizacao com numero maior do que o instalado, assinada (ver atualizar.c).
 * Ao mudar: subir aqui, compilar e correr `node scripts/assinar-ps5.mjs` no site. */
#pragma once

/* 3: responde "estado" e "atualizar" na porta 9030 (menu da app)
 * 4: envia as listas de trofeus de todos os jogos PS5 da consola (varredura no arranque)
 * 5: jogos PS4 - icones+total do TROPHY.TRP (lista cifrada) e trofeus das notificacoes da consola */
/* 6: https (TLS da BearSSL, canal.c) e site trophieshq.org; avisos TrophiesHQ */
/* 7: repara quando o config.ini e apagado (passa a "sem conta" em vez de ficar com o site antigo) */
/* 8: modo livre - cheats do etaHEN ligados (com cheats para o jogo) ou patches do etaHEN que nao sejam de
 *    graficos: o site nao conta os troféus (livre.c) */
/* 9: arranca depois de uma atualizacao pedida pela app (SO_REUSEADDR na porta 9030; antes saia sem avisar) */
/* 10: firmware 14.xx (PS5 Pro) - jogo aberto pelas funcoes do sistema (sem ps5debug) e o icone da app
 *     arranca como no elfldr oficial do 14.xx; porta local 9037 em vez da 9030 (que o nexHEN usa) */
/* 11: envia a hora da PS5 com o progresso (hora=): o site recusa troféus com data de antes de o vigia os ver */
#define VIGIA_VERSAO 11

/* 3: ingles/portugues pela lingua da PS5, letras maiores, cores do site
 * 4: abas por consola (L1/R1), ordenar (quadrado), filtrar conquistas; lembra a escolha
 * 5: aspeto do site novo, raridade, perfil, funciona sem ligacao, estado do vigia, sons,
 *    analogico e L2/R2, lingua no menu
 * 6: som ligado como no SDL (com codigos no app.txt), capas guardadas no disco, etiquetas fora da capa,
 *    grelha compacta de jogos (menu "Jogos")
 * 7: som - define 0dB em todos os canais apos abrir (como payload o porto podia abrir a zero) e
 *    regista no app.txt o que o primeiro sceAudioOutOutput devolve
 * 8: marca TrophyHQ - titulo do ecra, label e icone do ecra inicial, avisos do instalador */
/* 9: https://trophieshq.org (TLS da BearSSL), marca TrophiesHQ e icone novo */
/* 10: fala com o vigia na porta 9037 (vigia 10+), e na 9030 com um vigia antigo se nao houver nexHEN */
/* 11: troféus importados da PSN (selo PSN, raridade da PSN), troféus que não contam, pontos iguais aos do ranking */
#define APP_VERSAO 11
