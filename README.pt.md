# TrophiesHQ PS5

[English](README.md) · **Português**

Programas do [TrophiesHQ](https://trophieshq.org) para uma PS5 com homebrew (etaHEN):

- **`payload/`**: o **vigia**, que corre em segundo plano, vê o jogo aberto e envia os troféus para o site,
  onde são verificados; o **instalador** (um só payload que instala tudo); o lançador `hbldr`.
- **`app-ps5/`**: a **app TrophiesHQ**, com ícone no ecrã inicial, para ver os teus troféus e ligar a conta
  com o comando.


## Instalar

1. Descarrega `instalar-conquistas.elf` da [última versão](../../releases/latest). No firmware 14.xx com o nexHEN (por exemplo, a PS5 Pro), usa antes o `instalar-conquistas-14.elf`: o ícone é instalado pelo ShadowMountPlus, que tem de estar a correr.
2. Envia-o para o ELF loader da PS5 (porta 9021), por exemplo com `payload/enviar.ps1`.
3. Abre o ícone **TrophiesHQ** no ecrã inicial e segue os passos para ligar a conta.

O vigia e a app atualizam-se sozinhos: só aceitam versões assinadas pela chave do TrophiesHQ
(Ed25519; a chave pública está em `payload/chave_publica.h`).

## Jogo limpo

Tal como no modo hardcore do RetroAchievements, os troféus só contam quando são ganhos sem ajudas. Se os
cheats do etaHEN estiverem ligados (e houver cheats para o jogo aberto) ou estiver ligado um patch de jogo do
etaHEN que não seja só de gráficos ou desempenho (60 FPS, resolução e afins podem ficar), o vigia avisa o
site e esses troféus não contam. Ver `payload/livre.c`.

## Compilar

No Linux ou WSL, com o [PS5 Payload SDK](https://github.com/ps5-payload-dev) em `/opt/ps5-payload-sdk`
e clang-18/lld-18:

```sh
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make -C app-ps5            # app-ps5/conquistas.elf
make -C payload            # vigia-conquistas.elf e arranque-conquistas.elf
make -C payload instalador # instalar-conquistas.elf (precisa da app compilada)
make -C payload instalador-14 # instalar-conquistas-14.elf (firmware 14.xx)
```

Sem `llvm-config-18` instalado: `export LLVM_CONFIG=$PWD/payload/ferramentas/llvm-config`.
Mais detalhes em [payload/LEIA-ME.md](payload/LEIA-ME.md) e [app-ps5/LEIA-ME.md](app-ps5/LEIA-ME.md).

As versões que compilares não estão assinadas pela chave do TrophiesHQ, por isso o vigia oficial não as
aceita como atualização. Para as usares, envia-as tu à PS5.

## Licença

[GPL-3.0](LICENSE): partes derivam do websrv e do Trophy Manager (GPLv3). Créditos de terceiros em
[TERCEIROS.md](TERCEIROS.md). Contacto: admin@trophieshq.org
