# Conquistas — app nativa para a PS5

Mostra as conquistas do site na própria PS5, com o comando: setas, **X** abrir, **O** voltar
(no início, **O** duas vezes para sair), **△** atualizar.

- Desenha por software com `sceVideoOut` (método do port SDL para PS5, ver `ps5ecra.c`) e letras do
  sistema (`/preinst/common/font/SST-*.otf`) via `stb_truetype.h` (domínio público).
- Dados: `GET /api/app/resumo` com a chave da consola (`/data/conquistas/config.ini`, o mesmo do vigia).
- Tem de correr **em primeiro plano**: um payload normal (porta 9021) desenha mas fica escondido atrás do menu.
  Arranca-se pelo **websrv** (ps5-payload-dev/websrv v0.34), que a corre dentro de uma app:
  - instalada em `/data/homebrew/Conquistas/eboot.elf` + `sce_sys/icon0.png`,
    aparece no ícone **Homebrew Loader** do ecrã inicial;
  - ou diretamente: `http://192.168.1.50:8080/hbldr?path=/data/homebrew/Conquistas/eboot.elf`.

- Imagens reais das conquistas e capa do jogo: `GET /api/app/imagem?npwr&nome&t` (RGBA já reduzido),
  pedidas por uma thread de rede e guardadas em cache; sem imagem usa a medalha desenhada.
- Aviso ao vivo: a cada 3 s pergunta `GET /api/app/novidades?desde=<id>`; uma conquista nova verificada
  aparece por cima de tudo (X/O fecham) e a lista atualiza sozinha.

## Língua e aspeto

- Inglês, ou português se a PS5 estiver em português (`ecra_lingua_pt()`, parâmetro de sistema 1: 7 = pt-PT, 17 = pt-BR).
  Desde a v5 também se escolhe no menu (Automática · Português · English; `lingua=` em `vista.ini`).
  Textos com `TR("pt", "en")` em `conquistas.c`. No PC: `LINGUA=pt ./conquistas-pc`.
- Cores, tamanhos mínimos para TV e contraste seguem o `DESIGN.md` da raiz (iguais ao site). Desde a v5 o aspeto é o
  do site novo: fundo calmo e parado (desenhado uma vez), cartões neutros, foco branco; a cor vem das capas e dos graus.

## v5: perfil, raridade, sem ligação, estado, sons

- Topo do início: pontos, conquistas, RetroAchievements (hardcore · softcore), posição no ranking e a última conquista.
- Raridade (só jogos Sony, quando alguém já ganhou alguma): % nos ladrilhos e "Ultra rara · 1.6% dos jogadores" no
  painel; □ tem a ordem "Mais raras". Vem no 10.º campo das linhas `C` de `/api/app/resumo` (linhas `P` = ranking,
  `E` = estado do vigia visto pelo site).
- Sem ligação: cada resumo recebido fica em `/data/conquistas/resumo.txt`; se o site não responder ao abrir, mostra essa
  cópia com o aviso "Sem ligação ao site · dados de há 2 h" (△ tenta outra vez).
- Menu (OPTIONS): O teu perfil (mestrias, progresso por consola, 6 conquistas recentes), Língua, Sons, Procurar
  atualizações agora, Ligar a outra conta, Fechar. À direita: vigia a correr (e versão), ps5debug, último sinal no site,
  versões instaladas (`versoes.ini`).
- "Procurar atualizações agora" manda `atualizar` ao vigia (127.0.0.1:9030; precisa do vigia v3, que responde também
  a `estado` com `v3 ok`).
- Sons gerados no momento (`som.c`, sem ficheiros). v5 carregava `libSceAudioOut` em tempo de execução e não abriu;
  na v6 vai ligada no `.elf` como no port SDL (utilizador 0xFF, saída principal, 48 kHz, 16 bits estéreo) e o
  `app.txt` regista `init=… open=…`. Se o open falhar, a app segue sem som. `sons=` em `vista.ini`.

## v6

- Capas e ícones guardados em `/data/conquistas/imagens/` (abrem logo e funcionam sem ligação).
- Etiquetas (consola, RetroAchievements) por baixo da capa, nunca por cima.
- Menu "Jogos": cartões grandes ou grelha compacta (6 por linha, cima/baixo mudam de linha; `compacta=` em `vista.ini`).
- O site entrega as imagens inteiras (as capas largas da PS3 ficam com faixas em vez de cortadas) e aumenta os ícones
  pequenos do RA com interpolação, em vez de ficarem aos quadrados (`reduzir()` em `src/lib/imagens.ts`).
- Analógico esquerdo = setas; L2/R2 saltam 4 jogos ou 3 linhas de conquistas. No PC: `K` = L2, `P` = R2.

## Consolas, ordem e filtros (v4)

- Início: L1/R1 mudam de aba (Todos · PS5 · PS4 · PS3 · PS2 · PS1 · PSP · Vita; só as consolas com jogos,
  e só se houver mais de uma). □ ordena: recentes · progresso · nome · pontos.
- Dentro de um jogo: L1/R1 filtram todas · ganhas · por ganhar (com quantas há); □ ordena: ordem do jogo ·
  pontos · recentes · mais raras (v5).
- A escolha fica em `/data/conquistas/vista.ini` e volta na próxima vez. No PC: `TECLAS=100:L,200:R,300:Q`.

## Fluidez (60 fps)

O desenho é por software. Cada imagem é dividida em 6 faixas horizontais desenhadas em paralelo
(`paralelo.c`, `d_faixa()` em `desenho.c`), e a passagem para o ecrã também. A imagem seguinte é desenhada
enquanto a anterior espera pela TV. No PC: 9,5 ms → 2,5 ms por imagem. O ecrã da app está a 60 Hz, por isso o
máximo é 60 fps. A app escreve a medição em `/data/conquistas/app_fps.txt` de 10 em 10 segundos.

## Ligar a uma conta (sem escrever chaves)

Sem `config.ini` (ou pelo menu, botão OPTIONS → "Ligar a outra conta"), a app mostra o ecrã **Ligar a tua conta**:
1. a app pede um código ao site (`GET /api/app/emparelhar?novo=1`) e mostra-o (6 letras, muda a cada 10 min);
2. o dono entra no site, em **Conta → Consolas**, escreve o código e carrega em "Ligar consola" (`POST /api/conta/emparelhar`);
3. a app recebe a chave uma única vez (`GET /api/app/emparelhar?segredo=...`), escreve `/data/conquistas/config.ini` e entra.

O vigia relê o `config.ini` quando ele muda, sem reiniciar; sem configuração continua a correr só para abrir a app pelo ícone.
O endereço do site **não** se muda na app: é `API_PADRAO` em `conquistas.c` (`https://trophieshq.org` desde a v9). Para o
mudar, troca-se aí, compila-se e envia-se a app nova; a app ignora o `api=` antigo do `config.ini`, pede um código
novo e escreve o endereço novo para o vigia. HTTPS pelo `payload/canal.c` (BearSSL).

## Ícone próprio "Conquistas" no ecrã inicial

`instalar_icone.elf` (enviar uma vez para a porta 9021) cria a app `CONQ00001`, como o websrv faz
com o Homebrew Loader: copia o eboot do PS Now, escreve os `param.json` e instala.
Sem `deeplinkUri` de propósito: com ele o sistema abria também o browser. Quem troca o ícone pela app é
o **vigia**: de meio em meio segundo pergunta `sceSystemServiceGetAppId("CONQ00001")` (o ps5debug não
vê esta app em primeiro plano); se estiver aberta (> 0) e não for a que ele próprio lançou, fecha-a,
volta a lançar o `CONQ00001` e troca o processo pelo `eboot.elf` (lançador em `payload/hbldr/`, adaptado
do websrv, GPLv3). Assim a app corre dentro do próprio ícone e não aparece o "Homebrew Launcher".
Se isso falhar, usa como plano B `http://127.0.0.1:8080/hbldr?path=/data/homebrew/Conquistas/eboot.elf`
(websrv). Registo do ícone em `/data/conquistas/registo.txt`; registo da instalação em `/data/conquistas/icone.txt`.

## Compilar (WSL)

```
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make            # conquistas.elf
make icone      # instalar_icone.elf
make pc         # conquistas-pc: testes no PC, guarda imagens (ver pc_ecra.c)
python3 icone.py icon0.png
```

Arranque automático (`/data/etaHEN/payloads/`): só o `arranque-conquistas.elf` tem `.auto_start`.
O `.auto_start` do etaHEN falhava às vezes para o websrv, o ps5debug-NG e o vigia (os marcadores deles
estão como `.auto_start.desligado`); quem os lança é o `arranque-conquistas` (`payload/arranque.c`),
20 s depois de a porta 9021 abrir, pela própria 9021, só se a porta de cada um estiver fechada
(ps5debug 744, websrv 8080, vigia 9030; o vigia guarda a 9030 para nunca haver dois).
Registo em `/data/conquistas/arranque.txt`.
