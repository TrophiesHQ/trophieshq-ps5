# Vigia de conquistas — payload para a PS5

Faz na própria PS5 o que o `vigia/vigia.py` faz no PC, mas é **fino**: só envia ficheiros em bruto e
o servidor decide (histórico / verificado / rejeitado). Ver o comentário no topo de `main.c`.

## Estado

- Compila no WSL (Ubuntu + clang-18/lld-18 + ps5-payload-sdk v0.50 em /opt). `ferramentas/llvm-config`
  substitui o pacote llvm-18 (o SDK só lhe pergunta --bindir e --version).
- `make pc` testado contra o site com cópias reais dos ficheiros da PS5 (verificado / rejeitado corretos).
- Enviar para a PS5: `.\enviar.ps1` (PowerShell, no Windows).
- Rotas do servidor que ele usa (`/api/vigia/catalogo`, `/api/vigia/progresso`, `/api/vigia/estado`)
  **testadas** com ficheiros reais da PS5 (Astro's Playroom).
- Jogo em primeiro plano: na v0.1 pergunta ao **ps5debug local** (127.0.0.1:744), que tem de estar carregado.
  `make nativo` tenta as funções do sistema (nomes por confirmar com o SDK).

## Na PS5

1. Criar `/data/conquistas/config.ini` (por FTP):
   ```
   api=https://trophieshq.org
   chave=cq_...      (a mesma de vigia/config.json, ou uma nova em Conta → Ligar consola)
   ```
2. Enviar `vigia-conquistas.elf` para a porta 9021 (como o ps5debug).
3. Aparece a notificação "Conquistas: vigia ativo". Registo em `/data/conquistas/registo.txt`.

O PC tem de deixar entrar ligações na porta 3000 (regra na firewall do Windows).

## Instalador de um só passo e atualizações assinadas

- `make instalador` → `instalar-conquistas.elf` (precisa de `make`, `make arranque` e `../app-ps5` compilados antes).
  Leva lá dentro o vigia, o arranque, a app e o icon0.png; envia-se **uma vez** para a 9021. Faz cópias `.anterior`,
  cria o `.auto_start` do arranque, instala o ícone se faltar, escreve `/data/conquistas/versoes.ini` e troca o vigia
  que estiver a correr (pede "sair" na 9030). Registo em `/data/conquistas/instalar.txt`.
- O vigia pergunta ao site 1 min depois de arrancar e de 6 em 6 h (`GET /api/ps5/atualizacao`). Só aceita uma versão
  **maior** e com assinatura Ed25519 válida de `"conquistas\0<componente>\0<versão>\0" + ficheiro`, com a chave pública
  de `chave_publica.h` (`assinatura.c`, testado com os vetores do RFC 8032 e 160 casos do Node, incluindo adulterados).
- Publicar uma versão: subir o número em `versoes.h`, compilar, e no site `node scripts/assinar-ps5.mjs`.
  A chave privada está em `dados/assinatura-ps5.pem` (fora do git): **guardar uma cópia**; sem ela as PS5 instaladas
  deixam de aceitar atualizações.

## Testar no PC (WSL)

```
make pc
RAIZ=/caminho/com/copias JOGO=PPSA01325 ./vigia-pc
```
`RAIZ` é uma pasta com a mesma estrutura da PS5 (`user/home/...`, `user/trophy2/...`, `system_data/priv/appmeta/...`,
`data/conquistas/config.ini`). `JOGO` simula o jogo aberto.

## Limitações conhecidas

- Troféus ganhos com o vigia desligado contam com o jogo que estiver aberto quando ele arrancar
  (se for outro ou nenhum, ficam rejeitados).
- `http://` ou `https://` (`canal.c`). O TLS é da BearSSL (`bearssl/`, MIT; `make bearssl-ps5` gera a biblioteca), com o
  certificado verificado contra as raízes de `ancoras.h` (ISRG X1/X2, GTS, SSL.com) e o nome do site. O `libSceHttp` do
  sistema não serve: num payload não resolve nomes e o TLS dele falha (`0x8095F00C`).
