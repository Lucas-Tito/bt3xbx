# Guia de port para Xbox 360: processo, ferramentas, setup e aprendizados

Escrito durante o port do BT3 para servir de ponto de partida a outros ports (outros jogos, outros
chats). O que é específico do BT3 está marcado; o resto vale para qualquer decomp de console
little-endian (PS2, PS1, GameCube não, que já é big-endian) levada ao 360.

Como usar num chat novo: peça para ler este arquivo, o `CLAUDE.md` deste repositório (modelo de
regras) e `docs/x360/decisoes.md` (o porquê de cada escolha). As pesquisas em
`docs/x360/pesquisa/01..05` têm o detalhe: 01 é o setup do 360 e as lições do CollectionUI e do
hiddriver, 02 são os ports de referência (SM64, MK64, Virtua Fighter), 03 é o estado da decomp do
BT3, 04 é onde ficam os ícones dos botões e o custo de trocá-los, 05 é o estado do Tag Team nativo no PC.

Mantido vivo: cada aprendizado que custou uma rodada entra aqui (seção 6) no mesmo commit da
correção.

Em **29/10/2026**, por decisão do mantenedor, os arquivos de configuração e de saída do projeto passaram a
se chamar `environment.txt` e `output.txt`; `bt3xbx.log` continua com o mesmo nome. Não há leitura
alternativa. Modelos para copiar ao console usam `environment_*.txt`. Referências aos nomes anteriores
nos registros de rodadas descrevem os artefatos daquela época; os exemplos reutilizáveis usam os nomes
atuais. O [inventário e as provas da troca](plano/F8/05-arquivos-ingles.md) justificam cada exceção.

---

## 1. O setup

Três máquinas, cada uma com um papel. Ninguém edita código fora da máquina de trabalho.

| Máquina | Papel | O que tem |
| --- | --- | --- |
| Linux de trabalho | edita, compila o `.xex`, sobe no console, analisa texto | repositório, Docker com o XDK, `gh`, Python |
| PC Windows com o WSL (`<IP do PC>`) | roda os testes com os dados do jogo | OpenSSH Server, WSL Ubuntu 24.04, o ISO, os builds de teste |
| Xbox 360 RGH | o alvo | dashboard (FreeStyle ou Aurora) e DashLaunch, com o plugin xbdm para abrir o jogo daqui; rede por cabo |

### 1.1 Linux de trabalho

- **Pastas: tudo dentro do repo.** Cada frente ganhava um worktree irmão (`~/Documentos/bt3xbx-<frente>`) e nenhum
  saía depois do merge: em 12/11/2026 eram 96 (7,3 GB), mais uma pasta solta de artefatos do console. Agora os
  worktrees ficam em `.worktrees/<frente>` e os artefatos fora do git em `local/` (`local/console/<rodada>/` com
  ambientes, logs e capturas), os dois ignorados. Worktree cujo branch já está no `dev` e sem alteração se remove
  com `git worktree remove` (sem `--force`: ele recusa o que tiver algo por salvar).
- XDK 2.0.21256 extraído em `~/Documentos/CollectionUI/sdk/XDK`. Nunca vai para o repositório.
- Imagem Docker `collectionui-xdk:light`: wine 11.18 e o `cl.exe` 16.00.11886 (PowerPC). A receita
  está em `~/Documentos/CollectionUI/toolchain`. O wine veio do master sem tag, então faça backup
  da imagem antes de reconstruí-la.
- `port/x360/tools/build.sh`: monta `lib/xbox` inteiro só leitura, roda como root, faz `chown` no
  fim e gera o SPA no host, porque a imagem não tem Python. Saída: `build/x360/<CONFIG>/default.xex`.
- Cadeia: `cl` (`-TC`, C89) → `link -XEX:NO -MAP` → `imagexex -config:xex.xml`, com
  `/section:<TitleID>=spa.bin` para o nome e o ícone. Nunca `<dvdxgd2/>` em `mediatypes`.

### 1.2 Windows + WSL (decisão 6)

Este Linux não pode receber o ISO nem rodar o jogo. O Windows tem o OpenSSH Server (porta 22 só
para a rede local), e o comando chega daqui por SSH (`Host <host do WSL>` em `~/.ssh/config`, chave
própria só para isso). Para cá só volta texto. Os scripts `wsl.sh` e `status_wsl.sh` leem o host de
`BT3_WSL_HOST` e `wsl.sh` o usuário do WSL de `BT3_WSL_USER`, sem valor padrão no código: os valores de cada
máquina ficam fora do git, em `~/.config/bt3xbx/maquinas.env` (modelo em `port/x360/maquinas.env.example`, lido por
`port/x360/tools/maquinas.sh`; variável já definida no ambiente vence). Ali também se anotam IPs, apelidos e pastas
da rede de quem desenvolve, que não entram no repositório público.

- Preparo versionado e idempotente: `port/x360/tools/preparar-wsl.sh`. Ele instala o cross
  `gcc-powerpc-linux-gnu`, o `qemu-user`, o clang/LLVM 22 do apt.llvm.org e o SDL3 compilado do
  fonte, e cria o usuário com sudo sem senha (o SSH não tem terminal).
- O clone de lá usa uma deploy key **só de leitura**. O código vai daqui por
  `port/x360/tools/wsl.sh`:
  - `enviar`: põe o clone no mesmo commit daqui (que já tem de estar no GitHub) e aplica por cima
    as alterações sem commit, por tar e base64. Grava `port/build/ENVIADO`, e toda build carimba a
    origem com ele;
  - `script < arquivo.sh`: roda um script bash lá, sem passar aspas pelo `cmd` do Windows;
  - `rodar 'cmd'`: um comando curto;
  - `puxar`: volta o clone para a `main` atualizada.
- **Processo longo:** rode-o com a sessão SSH aberta (o `Bash` em segundo plano daqui) e com
  `tee` para um log. `nohup ... &` dentro do WSL morre quando a sessão fecha.
  Nem um serviço do systemd (`systemd-run`) escapa: o WSL desliga a distribuição inteira uns segundos depois de fechar
  a última sessão aberta pelo Windows (o journal mostra "The system will power off now!"). Na 9c-1, o Codex disparado
  num serviço morreu em 26 s, quando o `!` que o disparou terminou. Para um processo que não fica preso a uma sessão,
  deixe uma sessão aberta só para segurar o WSL (`ssh <host do WSL> "wsl -d Ubuntu-24.04 -u <usuário do WSL> -- sleep 43200"` em segundo
  plano daqui) e confira pelo `uptime -s` que o boot não mudou.
- **Agente no WSL (Codex):** roda como o usuário `codex` (sem sudo, dados só leitura em `/srv/bt3/dados`, sem ver
  `/home/<usuário do WSL>` nem `/mnt/c`, que o `wsl.conf` monta com `umask=077`), sem o isolamento dele, que bloqueia a x86 de
  32 bits (SIGSYS), o `ptrace` do gdb e os sockets. A troca de código é pelo repositório local `/srv/bt3/bt3xbx.git`
  (remoto `troca`); o GitHub só recebe o que passou pela revisão. Regras dele no `AGENTS.md`.
- **Cursor CLI no mesmo usuário** (`cursor-agent`, desde 17/10/2026, substituto do Codex quando a cota semanal dele
  acaba): sem interação com `-p --force --trust --sandbox disabled --model ...`. Ele põe sozinho um
  `Co-authored-by: Cursor` em cada commit, apesar do `AGENTS.md`: desligue no `~/.cursor/cli-config.json` do usuário
  (`"attribution": {"attributeCommitsToAgent": false, "attributePRsToAgent": false}`) e confira as mensagens na revisão.
  O WSL tem uns 7 GB: na investigação dos ícones um script Python do Cursor chegou a 7,6 GB lendo os dados e o OOM
  matou o serviço inteiro. Dispare com `--property=MemoryMax=5G` no `systemd-run` e peça processamento arquivo por
  arquivo. A retomada é `cursor-agent --resume <uuid>`, com o UUID da pasta em `~/.cursor/chats/<hash>/` (o hash
  sozinho é recusado).
- **Uma fusão de duas frentes tem de ir ao console antes de virar base** (12/11/2026): a integração do `dev` (1.1.0) no
  BT4 passou em tudo no WSL (controles do BT3, ensaios do BT4 na x86 e na PPC, a `.text` da x86 idêntica) e saiu no console
  com a arte 2D torta, roxa e os menus em 4:3. O WSL não cobre o desenho Direct3D do 360: a PPC sem janela usa o
  rasterizador de software, e a comparação da `.text` só olha a x86, que não tem os trechos `PORT_BIG_ENDIAN`/`PORT_X360`.
  O encaixe que quebrou só existia no 360: o desenho da 1.1.0 (o afiado e o 16:9) com a configuração nova do upstream
  (`smooth_2d`, pendência 36). Bisseção que achou em poucas aberturas: (1) capturas por `BT3_SHOT_LISTA` nos primeiros
  quadros, para ver o defeito em vez de descrevê-lo; (2) uma build de teste com uma pasta trazida do lado que funcionava
  (aqui `port/x360/src/gs` da build do BT4, com o que faltasse dado como stub e os shaders novos fora da lista); (3) as
  chaves de ambiente de cada recurso suspeito, uma por abertura, na build original.
- **O agente não espera processo com `pgrep -f` sobre um texto da tarefa** (12/11/2026): a linha de comando do
  `cursor-agent` leva a tarefa inteira, então `while pgrep -f "roteiros.sh replay"; do sleep 60; done` achava o próprio
  agente e nunca acabava. A rodada tinha terminado às 10h02, e o agente ficou parado até 12h15, quando o laço foi
  encerrado de fora. A tarefa diz para esperar em primeiro plano ou pelo PID guardado (`wait $!`, `kill -0`). Quem
  vigia: o agente parado com o serviço ativo e nenhum emulador por muitos minutos é o sinal; o último comando dele
  se lê no `store.db` da conversa (`~/.cursor/chats/<hash>/<uuid>/`, tabela `blobs`).
- **O disco do WSL mora no C: do Windows e só cresce** (`ext4.vhdx`): em 17/10/2026 o C: encheu (456 MB livres), o
  WSL passou a dar erro de E/S (até o `getpwnam` falhava, "User not found") e o Cursor caiu no meio da etapa 8. As
  saídas das rodadas (`port/build/roteiros`, os dumps de memória por tela) e as pastas de trabalho dos agentes tinham
  levado o disco a 106 GB. Recuperação: liberar espaço no C:, `wsl --shutdown` (o ext4 se recupera sozinho no boot),
  apagar as saídas antigas, `fstrim /`, e compactar o `ext4.vhdx` com o `diskpart` (`select vdisk file=...`,
  `attach vdisk readonly`, `compact vdisk`, `detach vdisk`, numa sessão de administrador; o vhdx não pode estar
  esparso: `wsl --manage <distro> --set-sparse false` antes). Devolveu 77 GB. Apague as saídas de uma rodada depois
  de conferida e confira o espaço do C: antes de rodadas longas.
  Em 06/11 o C: caiu para 31 GB com ~200 GB de rodadas julgadas dentro do WSL (convdub r3..r18), duas filas pararam
  na guarda de 40 GB e a limpeza esperava o aceite humano, o que parava a madrugada. Desde então a limpeza das
  próprias rodadas é do agente de cada frente, sem pedir, pela regra do `AGENTS.md`; só a compactação (que desliga o
  WSL) fica com quem orquestra. Apagar dentro do WSL não devolve o C: com o vhdx não esparso, mas as rodadas seguintes
  reusam boa parte dos blocos liberados em vez de crescer o arquivo.
  Compactação de 08/11 (num intervalo entre duas filas, ~22 min): `fstrim -v /` dentro do WSL, desabilitar e parar a
  tarefa `bt3-wsl-sempre` (senão ela religa o WSL em até 15 min), `wsl --shutdown`, `diskpart /s` com as quatro linhas
  acima, reabilitar e iniciar a tarefa, conferir `wsl -l -v` e `/home/codex/vagas`. O vhdx foi de 502 para 394 GB
  (405 GB usados por dentro) e o C: de 63 para 173 GB livres. A sessão ssh do Windows já é de administrador.
  Compactação de 26/11 (~10 min de `diskpart`): vhdx de 489 para 166 GB (152 GB usados por dentro), C: de 25 para
  347 GB livres. O `fstrim` precisa de root (`wsl -u root -- fstrim -v /`; como codex dá "Operation not permitted").
  PowerShell pelo ssh: o cmd do Windows quebra aspas e pipes e o `-Command -` ou `-EncodedCommand` voltaram vazios;
  o que funciona é mandar um `.ps1` por `scp` e rodar `powershell -NoProfile -ExecutionPolicy Bypass -File`, com a
  tarefa reabilitada num `finally` (se o `diskpart` falhar, o WSL ainda volta).

### 1.2b Steam Deck: a segunda fila de emulador (16/10/2026)

Dois emuladores juntos travam o WSL, então uma segunda máquina é a única forma de rodar dois roteiros ao mesmo tempo.
Um Steam Deck (SteamOS, 8 threads, 16 GB) serve, como `Host deck` no `~/.ssh/config` daqui (chave própria):

- **Contêiner, não o sistema:** o SteamOS tem a raiz só leitura e as atualizações apagam o que se instala nela. O
  `distrobox` (já vem no SteamOS) cria `bt3`, um Ubuntu 24.04, e o mesmo `preparar-wsl.sh` o prepara (sem a linha do
  `wsl.conf`, com `USUARIO=deck`), mais `gdb` e `gdb-multiarch`. Saíram as mesmas versões do WSL (gcc 13.3.0, o
  snapshot 22.1.8 do clang, qemu 8.2.2, gdb 15.1). Tudo roda por `distrobox enter bt3 -- bash -lc "..."`.
- **Código:** um repositório nu `~/bt3xbx.git` no Deck (remoto `deck` daqui) e o clone `~/bt3xbx`; os dados em
  `~/bt3dados`, ligados ao clone como no WSL, e as referências dos roteiros em `~/referencias`, copiadas do WSL.
- **Dados copiados direto do WSL** por `tar` entre dois `ssh` (WSL → aqui → Deck), conferidos por um manifesto de
  sha1 dos dois lados (68.611 arquivos do `gamedata` iguais; o manifesto estragado foi recusado).
- **O `port/build/gen` não se copia:** os `.s` gerados pelo `port/tools/gen_data.py` guardam o caminho absoluto dos
  dados (`.incbin "/home/<usuário do WSL>/..."`), e a build x86 do Deck caiu no `vu1_micro.data.s`. Gere de novo lá
  (`gen_data.py --asm ~/bt3xbx/asm`); os 72 arquivos saíram iguais aos do WSL, fora o caminho.
- **A prova antes de valer:** no commit da rodada da F4, a `.text` da x86 do Deck saiu igual à do WSL
  (`e0af7e67…`), e o `SEMMAPA=1 IMG=1 roteiros.sh duelo` deu "tudo certo", com as 16 imagens idênticas byte a byte às
  do WSL. Uma máquina nova só entra depois dessas duas provas.
- Um emulador por vez também no Deck. Deixe-o na tomada, na rede e sem suspensão.
- **Processo longo no Deck:** `nohup ... &` dentro do `distrobox enter ... bash -lc "..."` morre quando o `ssh` fecha
  (log vazio e nenhum processo, sem erro). O que fica: um script no Deck e, do lado de fora do contêiner,
  `setsid nohup distrobox enter bt3 -- bash -lc ~/script.sh > ~/log 2>&1 < /dev/null & disown; sleep 15`, e
  confira o processo antes de fechar: lançado com o `ssh` fechando logo em seguida, também não subiu. Consulte o
  log com espaço (F5, etapa 4).

### 1.3 Console

- FTP da FreeStyle (`xbox`/`xbox`), só com o console parado na FreeStyle, uma conexão por vez,
  sem `QUIT` e sem `REST`. `port/x360/tools/subir.py` acha o console pelo MAC (`ip neigh`, prefixo
  4c:0b:be), envia com nome temporário, renomeia e confere o md5 baixando de volta.
- Pasta: a do jogo no console (`BT3_CONSOLE_PASTA` no `maquinas.env`). O `.xex` se abre pelo xbdm (seção "O xbdm no console", logo abaixo); sem ele, à mão.
- O relógio do console é zerado: não use datas de arquivo para nada.
- **O `.xex` nunca sobe sozinho:** o `default.dat` e o `default.swap` saem do `.map` da mesma build e dizem onde ficam
  as tabelas do disco. Na sessão da F4 subi só o `.xex` pelo `subir.py`, os dois do console eram de outra build, e o
  jogo travou no preto em "preparando a memória e as tabelas do disco" (o mesmo tamanho de arquivo, outro conteúdo).
  Suba sempre pelo `subir_f2.sh`, que leva os três juntos.
- **`Clear` com o preto exato não limpa** o back buffer no caminho de desenho do backend (F5, etapa 1): pedindo
  `0xFF000000` as barras do 4:3 ficavam com o azul da tela de fase anterior, pedindo `0xFF00FF00` saíam verdes e
  pedindo `0xFF010101`, pretas. A causa no D3D do 360 não foi achada; limpe com `0xFF010101`. Ponha a cor de um teste
  visual no `environment.txt`: três aberturas de 30 s acharam isso sem recompilar.
- **Desde 23/10/2026 os padrões do `Ambiente_Carregar` são o jogo como ele roda:** sem a demonstração, a GPU com a VU1, as
  duas threads, o som e o 16:9. Um `environment.txt` antigo que contava com o padrão de antes (a luta de demonstração, sem
  desenho, sem som) precisa dizer `BT3_DEMO=1`, `BT3_GS=none`, `-BT3_SOM`; a ISO continua pela busca em `game:\` ou pelo
  `BT3_ISO`. Desde a F8, `01-avisos`, a busca automática percorre as `.iso` até achar uma convertida compatível;
  `BT3_ISO` explícito continua definitivo.
- **Antes de dizer que uma variável falta no console, leia os padrões do `Ambiente_Carregar`**
  (`port/x360/src/f2/posix360.c`): o `getenv` do 360 é aquela tabela mais o `environment.txt`, não o da CRT nem o
  `port/x360/src/ambiente.c` da F1. O estudo da F6 deu o `BT3_SOUND_TICKS` como ausente, a primeira rodada da VU1 da
  F5 o pôs no `ambiente.txt` para provar, e ele já era padrão desde a F2: a rodada não separou nada.
- **O valor de uma chave do `environment.txt` corta em 159 caracteres, sem aviso** (`sValor[...][160]` com
  `strncpy` no `posix360.c`; o nome corta em 47). Lista longa de quadros, caminho fundo ou várias imagens numa
  chave só chegam truncados ao `getenv` e o título segue como se estivesse tudo certo. Conferir o tamanho antes de
  subir o ambiente e, no diário, a linha `ambiente: CHAVE=valor` que o título grava ao carregar.

---

### 1.3b O xbdm no console

O xbdm do XDK roda no RGH como plugin do DashLaunch, igual ao do JTAG: o que conta é o kernel aceitar
código sem assinatura. Do nosso lado não se instala nada: é um protocolo de texto na porta TCP 730 (saudação
`201- connected`, uma linha por comando, `202-` abre resposta de várias linhas até um `.`, `bye` fecha). A ferramenta
é `port/x360/tools/xbdm_console.py` (teste: `teste_xbdm_console.py`, um xbdm de mentira com um mutante que tem de
falhar).

- **Abrir o jogo:** `magicboot title="CAMINHO\default.xex" directory="CAMINHO"`, com o caminho de dispositivo (o `/Hdd1`
  do FTP é a `\Device\Harddisk0\Partition1`). Responde `200- OK` e o título troca em segundos.
- **Saber o que está rodando:** `xbeinfo running` (o `name=` traz o `.xex`). É assim que o vigia sabe que a abertura
  acabou: o nosso título sai para a dashboard no fim e o `name=` volta a ser o dela.
- **O que é da instalação de cada um fica no `maquinas.env`, não no repositório:** o IP, o caminho do `.xex` do jogo
  (`BT3_CONSOLE_XEX`) e um trecho do caminho da dashboard (`BT3_CONSOLE_DASH`).
- **Uma sessão inteira sem o mantenedor:** `xbdm_console.py fila AMB1 AMB2 ... --pasta local/console/RODADA` põe cada
  ambiente, abre, espera a volta e coleta (com as capturas do `BT3_SHOT_PASTA`), e para na primeira falha.
  A coleta pega a pasta de captura de nome exato quando ela existe; o prefixo (`--capturas shc7` pega `shc7q4` e
  `shc7off`) só vale sem ela. Antes (14/11) era só prefixo, e na mesma sessão o `shrcb3` pegou também o `shrcb3ref` de
  outra abertura, já colhido: a fila parou na última abertura com os dados certos já baixados.

Regras (a parte de segurança do que o xbdm passou a permitir):

- **Só se abre com o console na dashboard** (o `abre` recusa sem `--forca`): fora dela, alguém está jogando ou uma
  abertura está em curso. Sessão livre ou de mão do mantenedor não se toca, nem para colher.
- **Toda abertura lançada daqui sai com um vigia que termina sozinho** (o `espera` ou a `fila`, com limite em minutos),
  rodando em segundo plano. No limite, o vigia avisa e não mata nada: quem decide reiniciar é quem orquestra, depois
  de colher o que der.
- **Nada de captura de tela nem leitura de arquivo pelo xbdm durante uma abertura que mede tempo**: as duas param o
  título ou disputam o disco. O `xbeinfo` a cada 30 s é leve e pode.
- **Uma trava de uso, comum a todos os projetos que falam com o mesmo console** (`~/.config/console360/uso.lock`,
  `flock`): a ferramenta a pega antes de qualquer comando e a segura até o fim da fila; ocupada, recusa até a consulta
  e diz quem a tem. Sem ela, outro projeto mexeu no console pelo xbdm no meio de uma conferência nossa, a thread do
  jogo parou e o console caiu com erro fatal (a causa exata não foi provada; a repetição sozinha decide). Por isso
  abertura e espera vão no mesmo processo (`rodada` ou `fila`).
- **Uma conexão curta por comando** (abre, manda, `bye`, fecha), como no FTP. O FTP continua só com o console na
  FreeStyle.
- O IP continua fora do repositório (`BT3_CONSOLE_IP` em `~/.config/bt3xbx/maquinas.env`).

- **Roteiro de fila termina com `sai`, não com `fim`:** o `fim` encerra o roteiro e deixa o jogo no menu, e o vigia
  espera a volta à dashboard até o limite (o `f5_duelo.txt` do BT3 gastou 50 minutos assim). Saída no fim: `magicboot`
  sem título leva o console à dashboard em segundos; o diário já está gravado (o lote vai a cada 250 ms), só faltam os
  resumos da saída.
- **O p90 dos quadros lentos engana:** uma otimização que tira muitos quadros de pouco acima do limite (40 a 45 ms)
  deixa no grupo dos lentos só os mais pesados, e a mediana e o p90 desse grupo SOBEM sem nenhum quadro ter piorado.
  Três chaves pareceram piorar o p90 em 2 a 7 ms assim. A cauda se mede pelo histograma da partida inteira das linhas
  `picos: resumo` (apresentação até 36,7, 45, 58, 83 ms e acima), contando os quadros acima de 58 ms: com elas, esse
  número ficou igual ou caiu em todos os pares.
- **Cada sessão sobe a build de que precisa, sempre:** uma sessão que subiu só o roteiro novo rodou na build da
  sessão anterior, que não conhecia o passo novo; o roteiro falhou na leitura, o jogo ficou parado no começo e a fila
  esperou o limite inteiro. E uma espera em cadeia ("roda quando a outra terminar") disparou as sessões seguintes com o
  console fora da dashboard, com o FTP caindo em tempo esgotado. As sessões em série passam por um executor que confere
  a dashboard antes de cada uma e para tudo na primeira falha.
- **O `getfile` não lê o diário com o título rodando** (`414- access denied`: o arquivo está aberto e exclusivo); um
  arquivo fechado da mesma pasta vem (`203`), pelo caminho de dispositivo ou por `Hdd:`.

O que o xbdm abre e ainda não foi testado aqui (cada item pede a sua prova antes de virar ferramenta):

- **Ler o contexto de outra thread** (`threads`, `getcontext thread=N`, `stop`/`go`): a trava sem crash (o agarrão do
  BT4, o preto) passaria a mostrar o `Iar` e o `Lr` de cada thread parada, sem depender das marcas do vigia da
  `main360.cpp`.
- **Avisos do título ao vivo** (o canal `notify`, com o `OutputDebugString` e as exceções): saber na hora que a
  abertura caiu. A conferir: se o filtro de exceção do título (`SetUnhandledExceptionFilter`) ainda roda com o xbdm
  presente ou se a exceção vai para o depurador e o título fica parado.
- **Captura de tela** (`screenshot`): ver um artefato sem depender da descrição de quem joga. A imagem vem no formato
  da superfície (provavelmente em blocos), e tem de ser destilada como a do `BT3_SHOT`.
- **Arquivos com o título rodando** (`getfile`, `sendfile`, `dirlist`): colher o diário de uma abertura travada.
- **O tempo de GPU por passada** (`d3d9i.lib`, que importa funções do xbdm; seção 6, "Tempo de GPU por passada") e uma
  build de depuração (`d3d9d.lib`) passam a ser possíveis no console.
- **Reiniciar ou voltar à dashboard daqui** (`reboot`, `magicboot` sem título): tirar o console de uma abertura
  travada sem ir até ele. **O `magicboot` sem título não serve** (14/11/2026): mandado com o FTP da dashboard travado e o
  xbdm vivo, não respondeu e o xbdm sumiu até o console ser desligado e ligado (o FTP voltou sozinho uns 5 minutos
  depois). Não tentar de novo sem o mantenedor ao lado do console; o `reboot` segue não testado.
  **Nunca carregar o `maquinas.env` no bash** (`set -a; . maquinas.env`, 28/11/2026): o caminho do `.xex` sem aspas
  perde as barras invertidas, o `magicboot` responde 200 com o caminho quebrado, o console fica na dashboard e a `fila`
  coletava o `bt3xbx.log` antigo (de outra versão) como se fosse da abertura, três vezes seguidas, sem acusar. As
  ferramentas leem o arquivo sozinhas. Agora o `abre` recusa caminho sem barras, o `espera` dá 3 quando o título nunca
  sai da dashboard e a `fila` para se o log coletado não traz a linha `ambiente: BT3_SAVES=` do ambiente posto.
  **Duas quedas da FreeStyle numa sessão (28/11/2026), com operação saída do PC de quem orquestra, no Wi-Fi:** um
  `estado` do xbdm que ficou sem resposta e o `md5` em fluxo do `abertura_console.py`, que caiu no meio do `RETR` de uma
  parte de 1,9 GB (o `.idx` pequeno tinha passado). A mesma releitura grande (a conferência do `poe`, até 4,2 GB) saiu
  do WSL, no cabo, cinco vezes na mesma sessão sem problema. Suspeita, não prova: até provar, tudo que fala com o
  console sai do WSL, uma conexão por vez, e colher log de abertura à mão é só FTP (`coleta`), nunca xbdm.
- **Custo do xbdm em memória e em tempo:** ele roda junto com tudo. Uma abertura de referência com e sem ele
  (comparando com uma de antes do xbdm) diz se as medidas antigas continuam comparáveis.

## 2. As ferramentas (todas em `port/x360/tools/`)

### Build e deploy do 360

| Ferramenta | O que faz |
| --- | --- |
| `build.sh` | compila o `.xex` no Docker do XDK |
| `make_spa.py` | gera o SPA (XDBF: XTHD, XSTC, nome, ícone 64x64), porque o `spac.exe` é .NET e não roda no wine |
| `make_icon.py` | ícone próprio, sem arte do jogo |
| `subir.py` | FTP para o console com conferência de md5; `--baixar` traz o log, e antes renomeia o arquivo no console para `NOME.lido` (ler um arquivo que o jogo está gravando trava o servidor) |
| `build_f2.sh` | o jogo inteiro até o `default.xex` (F2): `c89.py`, `cl.exe`, `coff.py`, link com stubs automáticos para o que falta, `dat360.py`, `imagexex`. Desde a F3 leva o backend D3D9 (`port/x360/src/gs`, shaders pelo `fxc`): sem janela por padrão, desenhando com `BT3_GS=gpu` no `environment.txt` |
| `c89.py` | rebaixa o C do jogo e do port para o C89 do `cl` pelo AST do clang (literal composto, declaração no meio do bloco, `typeof`, expressão-comando, case com intervalo), com os headers mínimos de `port/x360/shim` |
| `coff.py` | as tabelas do executável (esqueleto `port/data/*.s`) como objetos COFF do 360; `--absoluto NOME=VALOR` faz o papel do `--defsym` |
| `dat360.py` | `default.dat` e `default.swap` ao lado do `.xex`, pelo `.map` da Microsoft (o `esqueleto()` do `headless.py` para o 360) |
| `abertura_console.py proxima ATUAL PROXIMO --pasta RODADA` | sessões de várias aberturas em série: baixa o log e a saída da abertura ATUAL para `RODADA/logs` (com `--capturas`, a pasta de capturas), põe `RODADA/environment_PROXIMO.txt` como `environment.txt` com md5 conferido e avisa o que falta no log (`fim`, `FALHA`, `ERRO`, o `BT3_SAVES` e o lado `c`/`o`; o prefixo `sv_g2` é o da gravorig2). Tenta de novo quando o FTP perde a conexão de dados. Não renomeia para `.lido`: só com o jogo fechado e o console na FreeStyle. `--autoteste` prova contra um FTP local com quedas e md5 errado de propósito |
| `subir.py --baixar-pasta shots --para DIR` | baixa uma pasta inteira do console (as capturas do `BT3_SHOT`); só no WSL, porque são imagens do jogo |
| `compara_quadros.py` | capturas do console (`gpu_NNNNN.ppm`) contra as do rasterizador de software (`frame_NNNNN.ppm`), por fase e pelos piores quadros: pixels iguais, até 2 e até 8 de diferença, erro médio, PSNR, imagens pretas. Roda no WSL; só números voltam |
| `ppm_stats.py` | triagem de capturas sem PIL nem numpy (o WSL só tem a biblioteca padrão): `png` (converte, recorta e amplia, para ver a imagem), `patch` (luminância de um retângulo), `stats` (luminância média, % saturado, % escuro, gradiente horizontal = nitidez da área 3D). Recusa arquivo truncado ou que não seja P6 |
| `subir_f2.sh` | envia o `.xex` sempre junto com o `.dat` e o `.swap` da mesma build: os dois dependem dos endereços do `.map`, e um par de outra build copia as tabelas para o lugar errado sem erro nenhum |
| `teste_diario.sh` | o `diario.c` (anel e thread escritora) no Linux, com uma API do Xbox de brinquedo e um disco de 40 ms por flush: ordem, integridade, que quem escreve não espera, a queda, o anel cheio; `--mutantes` estraga o `diario.c` de quatro jeitos e exige que o teste acuse cada um |
| `picos_log.py` | de um `bt3xbx.log` do console, a média, o pior quadro e a média sem o pior de cada trecho de 60 quadros, e o custo por linha gravada do relatório anterior (`F5/08.md`, "Os logs e os engasgos") |
| `som_ambiente.py` | (F6, etapa 1, rede 1) todo `getenv` e todo ramo de janela e de rede dos arquivos do som e dos filmes, com o valor no 360 (padrões do `posix360.c` e `--ambiente environment.txt`), nos roteiros do WSL e no PC, e o caminho que cada um dá; sai com 1 numa variável ou ramo sem classe ou num caminho que diverge entre o 360 e o WSL fora das divergências esperadas; `--mutantes` estraga cópias de seis jeitos (o sexto, F6 etapa 3: uma chave nova da camada do console) |
| `som_estado.py` | (F6, etapa 1) as linhas `som:` do `BT3_SOM_ESTADO=N` (o estado dos seis players, a boca, as bandeiras dos menus e a tela de resultado da História, por mudança e a cada N leituras do controle; no console com o tempo real): `compara` (console contra x86, vblank a vblank), `falas` (cada fala em vblanks e em ms), `parada` (a porta fechada da tela de resultado) |
| `survey.sh`, `survey_tally.py` | levantamento do código do jogo (o que depende de hardware do PS2) |

### Builds de teste da ordem de bytes (F1, rodam no WSL)

| Ferramenta | O que faz |
| --- | --- |
| `headless.py --alvo x86\|ppc [--rastreio\|--chamadas]` | builds sem janela do port de PC: x86 de 32 bits (clang `-m32`, a referência little-endian com ponteiros de 32 bits como o 360) e PowerPC 32 bits big-endian (GCC cross, roda no `qemu-ppc`). As duas usam float por software (o do PS2), então uma diferença entre elas só pode vir da ordem dos bytes. Na x86r, `SEM_RASTREIO` diz o que compila sem a instrumentação (o checksum de estado e as letras dos nomes, `namefont.c`) |
| `headless.py --alvo x86\|ppc --gpu [--vu1]` | (F5, etapa 8) o GS em modo gpu com um backend falso (`headless/gpu_falso.c`): o `gs_draw.c` de verdade e os lotes da VU1 pelo caminho dos shaders (`hle_program*`, `GsGpu_DrawVu*`), como no 360, sem desenhar; hash da lista de cada quadro por seção. `--vu1` (só x86) liga na x86 as otimizações que a PPC tem em `PORT_BIG_ENDIAN`. Pastas `x86g`, `x86gv`, `ppcg` |
| `vu1_perfil.sh` / `vu1_perfil.py` | (F5, etapa 8) o perfil da gravação da VU1 e a prova de que uma mudança nela deixou a lista igual: `x86` (tiques por família, amostras por função e linha), `lista` + `compara` (hash por quadro; `SECOES=2,4,5,6` só a VU1), `ppc` (instruções e acessos à memória de uma janela de quadros no qemu) |
| `som.sh` / `som.py` / `som_ref.py` | (F6, etapa 2) a rede de testes do som: o rastro de som (`headless/som.c`, `BT3_SOM`, em todas as builds sem janela), o dispositivo gravador (`headless.py --gravador`, `BT3_SOUND=1 BT3_GRAVADOR=arquivo`), o teste das amostras (`--teste-som`) contra a referência independente em Python; `roteiros.sh` com `SOM=1` liga as redes 2 e 4, `som.sh amostras` a 3, `som.sh controles NOME` os controles negativos (`plano/F6/02.md`) |
| `teste_som360.sh` | (F6, etapa 3) o núcleo portátil da camada de áudio do 360 (`port/x360/src/som/som_nucleo.c`: a fila de cada fluxo, o ganho, a conversão de taxa e de canais, a soma) em C89 estrito com o gcc e o teste dele (`src/som/teste/teste_nucleo.c`, contra a forma fechada da conversão), num diretório temporário; seis mutantes do núcleo têm de ser acusados. Roda aqui e no WSL (sem clone nem emulador: `RAIZ=` numa cópia) |
| `dat_compara.py` | (F6, etapa 3) o `default.dat` e o `default.swap` de duas builds do 360: mesmo conteúdo se toda palavra que difere difere pelo mesmo deslocamento (o executável cresceu antes das tabelas); sai com 1 em qualquer outra diferença |
| `f1.sh` | o ciclo inteiro: builds, rastreio, mapa, luta na PPC, comparações. `F1_SEM_RASTREIO=1` reaproveita o rastreio (que leva cerca de 1 h) |
| `menus.sh` | o ciclo dos menus (F3, etapa 3): boot até as demos sem `BT3_DEMO`, PPC sem mapa com os arquivos que a x86 lê, lutas das demos e memória num quadro comparadas |
| `guarda_menu.sh` | a guarda do `Sprite_Unpack` na PPC sem mapa (F4): um controle sintético (`BT3_PAD_PLAY`: START, ESQUERDA, X num ciclo de 90 leituras) entra no menu principal pelo New Game, sem criar o save (responde "não" ao "criar o save?"); a PPC tem de parar com "Sprite_Unpack sem conversor em MainMenu_Init", conferido pelo `addr2line`. Os testes novos usam os roteiros de controle (abaixo) |
| `roteiros.sh [NOME...\|todos]` | os roteiros de controle (F4, etapa 4; formato abaixo) contra as referências e o inventário: cada roteiro duas vezes na x86 (o rastro de telas igual nas duas e igual à referência em `~/referencias` do WSL), sob o gdb (cada `Sprite_Unpack` alcançado, casado com o `unpacks.py`), na x86r com o rastreio e o `conv_tool --mapa` (o "sem conversor" por conteúdo tem de ser o das chamadas pendentes alcançadas); com `PPC=1`, também a PPC com o mapa e a guarda só anotando, cujo rastro tem de ser o começo do da x86 (a ferramenta para conferir a guarda; o mapa por posição não passa do Flash, seção 6); com `SEMMAPA=1`, o critério da etapa 5: a PPC sem mapa, só com os conversores, como o 360, com as leituras de arquivo (`BT3_LEU=1`, linhas `LEU`), conferida pelo `roteiros.py semmapa`, e a memória das duas no último vblank antes do passo `fim` (`BT3_HASH_AT`, uma rodada a mais da x86; `MEM=menu` no menu principal, o critério da 5a) e no último vblank de cada tela de menu do essencial que o roteiro visita, com os conteúdos da tela vivos (`TELAS_MEM`): o heap em uso no lugar, cada bloco vivo com um arquivo ou conteúdo lido na rodada conforme número a número (`memdiff.py --so-em-uso --marcas-vivas`) e cada palavra diferente fora deles explicada (`roteiros.py memoria`). Um por vez no WSL (memória). No fim, as chamadas de todos juntos contra o inventário. Sai com 1 se qualquer conferência falhar (a lista no fim); `REUSA=1` refaz só as conferências sobre as saídas guardadas (para ver os verificadores falharem numa cópia estragada, com `O=` e `REFS=` apontando para ela); `REUSA=x86` reaproveita as rodadas da x86 e da x86r e roda só as da PPC (depois de mudar só conversores e ganchos, com a `.text` da x86 conferida igual); com `IMG=1`, o critério da etapa 6: as imagens das telas pelo rasterizador de software na x86 e na PPC sem mapa, no mesmo momento do roteiro (ancorado no rastro), idênticas byte a byte (`headless/imagens.c`, `roteiros.py imagens` e `compara_imagens`) |
| `roteiros.py` | as peças do `roteiros.sh`: `telas` (o rastro de uma rodada), `compara`, `chamadas` (do log do gdb), `confere` (chamadas contra o `--mapa`; toda linha do `conv_tool` que não é "convertido" nem "sem conversor" é erro, assim como "contra o mapa" com outra largura ou não trocadas, e todo "sem conversor" fora de `disc/` e das faixas de menu, menos as exceções conhecidas da tabela `CONHECIDOS`), `soma` (contra o inventário), `semmapa` (a PPC sem mapa contra a x86: ou chega ao fim com o rastro, a sequência de arquivos lidos e a luta do `BT3_HASH` iguais, ou para na guarda do `Sprite_Unpack`, que nomeia o próximo bloqueio, com o rastro e os arquivos lidos até ali iguais ao começo dos da x86; outro fim, uma queda, um erro de conversor ou um nome que não chama `Sprite_Unpack` é falha; no fim, também a memória), `imagens` (a lista de imagens de um rastro: a entrada e a saída de cada tela de menu do essencial, a luta, cada `marca`, cada `ok som`, cada pergunta do cartão, cada uma ancorada numa linha do rastro), `compara_imagens` (as imagens da x86 e da PPC: presentes, 640 x 448, capturadas no mesmo quadro e vblank, idênticas byte a byte e não de uma cor só; a diferença diz a tela, o quadro, quantos pixels, o retângulo e o maior desvio), `memoria` (o critério da memória sobre a saída do `memdiff.py`: o memdiff terminou com `--tipos` e `--donos`, o heap no lugar, os blocos com arquivo conformes, cada trecho fora do formato ou "diferente" numa lista explicada, `DIFERENTES_CONHECIDAS`, com o porquê de cada um e, num bloco do heap, contado do começo dos dados; as classes que podem ser erro de largura, fora do que se tipou, só nas regiões de `CLASSES_CONHECIDAS`, com teto, e somando o total; a região do heap pelo tamanho pedido, não pelo índice; um buffer de imagem de 0x16800 ou 0x20800 sem nenhum conteúdo vivo, `BUFFER_IMAGEM_VAZIO`, aceita essas classes até o bloco inteiro e diz quantos bytes), `vblank_fim`. A tabela `CONTEUDO` diz o que cada uma das 82 chamadas descomprime (`menus-modos.md`) |
| `headless/imagens.c` | (F4, etapa 6) as imagens das telas nas builds sem janela: `BT3_IMAGENS=lista` ("NOME N ÂNCORA": N quadros do roteiro depois da linha do rastro ÂNCORA, "#K" a K-ésima) grava `NOME.ppm` (o buffer mostrado, como o `screenshot()` do `gs_core.c`) ao lado da lista. Com `BT3_GS=1 BT3_GS_FROM=1000000000`, só se pintam os `BT3_IMAGENS_JANELA` quadros antes de cada imagem (o contador `gGsFrame` sobe para a faixa do `BT3_GS_FROM` durante a janela); o resto do GS (cargas, VU1) roda sempre. Entra por `--wrap` no `Port_GsVif1Chain` e no `Port_GsGifChannel` |
| `save_mc.sh` | a gravação atômica do cartão (F4, etapa 3, `port/src/plat_mc.c` com `PORT_MC_ATOMIC`): o `teste_mc` (`port/x360/headless/teste_mc.c`, a camada sem o jogo, com quedas de energia simuladas por `BT3_MC_FALHA`) na x86 e na PPC; o jogo na x86 e na PPC sem mapa até o `MainMenu_Init` com um controle que cria o save (ciclo de 120 leituras), a sequência de estados do McFlow comparada entre as duas; na PPC, criação, falha de escrita, `.tmp` truncado e `.new` deixado por uma queda. `BT3_MC_FALHA=apaga` simula o apagar do arquivo antigo falhando (e a troca de nome sem substituir, como o `MoveFile` do 360): a gravação devolve erro, e o próximo uso põe o `.new` no lugar |
| `cores.py` | (F5, etapa 4; roda na build da PPC, `headless.py`) as cores byte a byte dos pacotes da GPU contra o inventário (`plano/F5/inventario.md`, seção 1): todo quarteto de cor com classe (pacote por índice, pacote por layout, CPU), toda gravação de cor de cada função com classe e quantidade, a gravação de pacote por índice só no `#else` de um `#ifdef PORT_BIG_ENDIAN` cujo ramo é o mesmo texto com o índice i em 3-i, e nenhuma troca a mais em CPU, CLUT ou cópia de pacote. Busca de texto: cast por ponteiro de bytes ou campo `unkNN[4]` não aparecem. O `--apos-luta` e o `SO_NA_LUTA` do `roteiros.py` saíram com a correção |
| `roteiros.py save` | (F4, etapa 9a; no `roteiros.sh` com `SEMMAPA=1`, quando a PPC chega ao fim) o save que a rodada deixou no cartão da x86 e o da PPC sem mapa campo a campo (`save_entre.py campos`), e cada saga do passo `confere saga N` com o fim visto também no arquivo das duas |
| `save_entre.sh` | (F4, etapa 8) o save entre builds no WSL: a x86 e a PPC sem mapa criam cada uma o seu save pelo roteiro `opcoes`, comparados campo a campo; cada caso (o save da própria build, o da outra, o de PC acertado para a soma de byte baixo 0, truncado, zerado, um byte e um bit trocados) roda nas duas com o roteiro que a previsão pede (`save_mono`, `save_zerado`, `save_danificado`), e o rastro tem de cumprir a previsão sem queda; casos de mesmo resultado, mesmo rastro. `CARTAO=pasta` carrega na PPC um cartão de outra origem (o do console); `REUSA=1 O=cópia` refaz os julgamentos sobre saídas guardadas. Leva uns 15 s |
| `save_entre.py` | as peças do `save_entre.sh`: `analisa` (soma, as palavras nas duas ordens, quem gravou, o que cada build faz), `preve` (o `McCard_Checksum` do jogo com as palavras na ordem da build e a regra do cabeçalho na PPC), `estraga`, `julga` (o rastro: McFlow 19 e depois 20 ou 29, New Game, fim, código de saída), `campos` (dois saves campo a campo pela largura do `SaveData` e do `McCardIconSys`; `--mesma-ordem` para PPC contra 360) |
| `save_console.sh` | (roda aqui) os saves entre o WSL, `build/saves` e o console: `traz-wsl`, `leva-wsl`, `confere`, `lista`, `baixa`, `envia` (pelo `subir.py`, listando antes o que substitui) |
| `compara.py` | compara a luta quadro a quadro (vida, posição, relógio, gerador aleatório) pelo `hash.txt` do `state.c` |
| `memdiff.py` | compara a memória do jogo das duas builds num quadro: heap pareado pelos blocos do alocador do jogo, globais pelo nome, cada palavra numa classe (igual, igual sem inverter, 2xu16, u64...) |
| `memdiff.py --marcas` | o mesmo, campo a campo num bloco que guarda um arquivo, pela largura que o conversor deu a cada byte (`conv_tool --marcas`); `--marcas-tam` acha o bloco pelo tamanho pedido ao alocador, em vez do índice, que muda de um quadro e de um roteiro para outro, e cada região marcada sai numa linha "marcas ...: conforme N, fora-do-formato M" |
| `memdiff.py --tipos BASE --donos BASE` | (revisão da etapa 5) as globais e os blocos do heap campo a campo pelo tipo (`campos.py --globais` e `--donos --tipos`), com os vetores de bytes e os campos `unk*` como opacos; cada trecho fora do formato é listado, a região do heap diz o tipo, quem alocou e onde começam os dados |
| `campos.py --globais PROG BASE` / `--donos PROG VBLANK --tipos BASE` | a largura de cada byte das globais (DWARF, mapa do `elftipos.py`, declarações `extern`) e dos blocos vivos do heap (o tipo pedido na alocação ou o apontado por quem recebe o bloco), para o `memdiff.py` |
| `memdiff.py --marcas-vivas DIR --so-em-uso` | (F4, etapa 5b) cada arquivo e conteúdo de `DIR` (o `conv_tool --marcas` grava ao lado de cada `.marcas` o `.orig`, o conteúdo antes da conversão, que fica no WSL) no bloco em uso que o guarda no começo, achado pelo conteúdo: os trechos de 64 bytes não nulos iguais aos da x86 (o tamanho não basta: 21 rostos do mesmo tamanho, o arquivo do lutador num buffer fixo de 0xCE000). `--so-em-uso` tira da comparação os blocos livres, o enchimento do alocador e o `HeapBlock.unk1C`, que o alocador nunca grava. Classes novas por palavra: `misto` (u8, u8 e u16 na mesma palavra) e `float-proximo` (arredondamento; entre a x86 e a PPC, a dobra de constantes do clang, `pesquisa/06-libm.md`) |
| `campos.py` | compara um bloco campo a campo pelo tipo do DWARF (via gdb); `--donos` diz quem alocou cada bloco do heap num vblank |
| `layout.py` | compara pelo DWARF o layout de toda struct do jogo entre x86 e PPC; a build PPC falha se algo divergir |
| `pacotes64.py` | todo acesso de 64 bits à memória no código do jogo (AST dos `.i`), classificado em pacote da GPU ou número; falha se uma gravação em pacote estiver sem `PS2_PKT64` (decisão 19, `formatos/gpu.md`) |
| `mem.py` | lista as variáveis globais do jogo para o dump de memória |
| `unpacks.py` | toda chamada de `Sprite_Unpack` em `src/` com o gancho de conversão logo depois (`#ifdef PORT_BIG_ENDIAN`, `Port_ConvertMenuPack(buffer, rawSize, "formato")` ou a marca `Port_UnpackSemNumeros`), com buffer, tamanho e formato conferidos contra a tabela do conversor; a tabela de chamadores da guarda igual ao código; lista as pendentes e sai com 1 enquanto houver (F4, `formatos/menus-modos.md` 7). Roda em qualquer máquina, sem build |
| `chamadores_bl.py` | (no `build_f2.sh`) cada `bl Sprite_Unpack` do `default.exe` do 360, pela função que o `.map` dá, contra a tabela `CHAMADORES` da guarda: a guarda nomeia quem chamou pela função da tabela de maior endereço antes do retorno, e um inlining do `cl` trocaria o nome sem aviso. Sai com 1 se uma chamada cai fora da tabela ou se uma função da tabela não tem chamada |

### Roteiros de controle (F4, etapa 4)

F7, etapa 1, sem emulador ([nota](plano/F7/01.md)): `f7_manifesto.py --dados ORIGEM --saida ~/manifesto.jsonl`
gera itens, condições originais e leitores a partir da árvore extraída ou ISO convertida. Só código/ids/campos
no git; saída e dados fora dele. `f7_cobertura.py coletar --rodada DIR --saida DIR_NOVO` preserva uma leitura
dos resultados existentes; `conferir --coleta DIR --justificativas JSON --saida ~/cobertura.json` exige a diferença
nominal de **todos** os sítios Sprite_Unpack e arquivos contra LEU, além dos resultados do `--disco`.
Sem justificativa nominal sai 1. `f7_justificativas.json` começa vazio; pendência justificada continua pendência.
`teste_f7.py --coleta DIR --dados ORIGEM --saida DIR_NOVO` testa em cópias a retirada de chamada, LEU, resultado
do disco e justificativa, e dados inválidos. Não executa jogo, não escreve na rodada alheia.

Cuidados encontrados nessa leitura, já corrigidos nas ferramentas:

- O `--disco` reconhece `sFaixas` **mais `do_lutador`**, que acrescenta 1.610 arquivos. Ler só a tabela produz
  1.715 em vez de 3.325 e deixa modelos fora da obrigação de cobertura. Exigir a igualdade nominal com o log.
- A ISO convertida troca cabeçalhos BPE, preservando o fluxo comprimido. Depois de expandir, os números ainda
  estão na ordem PS2 até o gancho do jogo. Carregar a ordem junto do bloco evita aplicar big-endian ao miolo.
- `BtlParam.transDefault` é signed: 0xFF é -1. O teste `def >= 0` em `BtlAct_CheckTransformInput` impede chamar
  17 relações de impossíveis por interpretar 255 como slot padrão. Direção explícita continua escolhendo o slot.
- `missionPages` em +0x20C começa em 5 e aumenta no SimEv17; o save tem registros de missão com passo 12.
  As 100 entradas em disco não significam que o New Game oferece todas. O estado da campanha Sim em gProgress
  é zerado pelo SimTop; distinguir isso dos recordes/prêmios persistentes antes de escrever uma receita de save.

[Lido] **Cobertura ao escopar a F7:** `roteiros.py soma` imprime quantas chamadas com gancho foram observadas,
mas sua saída 1 só exige as pendências do essencial. Com os 82 ganchos instalados, pode sair 0 com chamadas
ausentes. Para afirmar cobertura completa, compare nominalmente `unpacks.levantar()` com as chamadas dos logs,
e os arquivos das faixas do `--disco` com os `LEU`. Gancho, conversão e comportamento concluído são provas
distintas. No levantamento inicial, `Roteiro_Pad` só fornecia entrada ao `socket=0`; os dois controles dados como
ligados não provavam o jogador 2. A [etapa 3](plano/F7/03.md) acrescenta a entrada e suas provas.
Levantamento e limites em [F7/00-escopo](plano/F7/00-escopo.md).

O controle do jogador 1 sai de um arquivo de texto (`BT3_ROTEIRO=arquivo`), lido por `port/x360/headless/roteiro.c`
nas três builds: x86 e PPC sem janela (pelo `Port_PadRead` do `sem_janela.c`) e 360 (pelo `pad360.c`, que com um
roteiro dá os dois controles como ligados e não lê o XInput). Sem a variável nada muda. Os roteiros ficam em
`port/x360/roteiros/`; cada um começa com `inclui boot.txt` (do boot ao menu principal com o cartão vazio, criando o
save e desbloqueando tudo).

**Por que texto ancorado na tela, e não um controle gravado.** O `BT3_PAD_PLAY` repete leituras do controle, uma por
quadro; uma diferença de tempo (uma carga mais lenta, um diálogo que só aceita entrada 40 quadros depois de abrir)
desalinha o resto em silêncio (guia, seção 6: o ciclo de 90 leituras respondia "não" ao "criar o save?"). No roteiro,
cada espera é uma condição sobre o estado do jogo, e um passo que não se cumpre para a rodada com o nome da linha.

**A tela atual**, como o rastro e as esperas a veem, sai do estado do jogo:

- `inicio`: o boot (logos e cartão, `gProgress->flags` com `MPROG_FIRST_RUN`);
- um número: o modo do gerenciador de menus (`gProgress->mode`, `Progress_Main` em `src/menu/menu_a_b.c`): 1 título,
  4 menu principal, 38 `DuelMenu`, 39 `CharSel`, 40 `TeamSel`, 44 `Train`, 45 `CharSel` do treino, 62 `Option`
  (a lista inteira está no comentário de `Progress_Main`);
- `luta`: a luta andando (`gBtlSeq->state >= 2`, fora dos menus); `carga`: entre os menus e a luta.

Ao lado, o estado do fluxo do cartão (`gMcFlow->state`, -1 sem fluxo). Com o roteiro ligado, cada troca vai ao log
("`tela 39 vblank 3266 quadro 3260`", "`mcflow 10 ...`"), e cada espera cumprida também
("`roteiro: duelo.txt:11 ok tela 39 vblank 3266 quadro 3260`"): é o rastro que se compara. Sem janela o log é a
saída padrão; no 360, o `bt3xbx.log`.

**O formato.** Uma instrução por linha; `#` começa comentário; maiúsculas não importam. O "quadro" é uma leitura do
controle do jogador 1 (não um vblank: o Shenlong, a 30 quadros por segundo, lê o controle a cada 2 vblanks).

| Instrução | O que faz |
| --- | --- |
| `espera tela N` \| `espera mcflow N` \| `espera luta` [`max Q`] | controle parado até a condição; mais de Q quadros (6000 por padrão) é falha |
| `aperta B[+B]` [`N`] | aperta e solta, N vezes (o ritmo padrão: 4 quadros apertado, 8 solto) |
| `aperta B ate COND` [`max Q`] | aperta e solta até a condição (para no quadro em que ela se cumpre) |
| `segura B N` | apertado N quadros, sem soltar no fim |
| `quadros N` | controle parado N quadros |
| `gira LX LY N` | (F5, etapa 9) o direcional esquerdo inclinado (LX e LY de -128 a 127, 0 o centro) por N quadros, com os botões soltos, e solto no quadro seguinte. É o que gira o modelo do visualizador (`OrbitCam_Update` lê `gPad[0].gameLeft`; zona morta de 50, então use 64 ou mais) |
| `ritmo SEGURA SOLTA` | o ritmo dos `aperta` seguintes |
| `repete ate COND` [`max Q` \| `por N`] ... `volta` | repete o bloco até a condição, que se confere a cada quadro, em qualquer ponto do bloco; aninhados, a de cada um (a de fora encerra também os de dentro). Com `max Q`, Q quadros sem a condição é falha; com `por N` (tempo fixo das lutas de console), N quadros são o fim normal do bloco, com a linha "fim do bloco por tempo" no rastro |
| `desbloqueia` | `Save_UnlockAll` do próprio jogo (o da aba de truques da janela do PC): todo personagem, estágio, música, item e as sete esferas. Só com `BT3_DESBLOQUEIO=1` e com o cartão vazio no começo da rodada (sem o arquivo de dados do save em `BT3_SAVES`, que no 360 é `game:\saves`): fora disso o roteiro para com erro, para o desbloqueio nunca ir para um save de verdade |
| `confere som N` | o som do save em memória (`gSaveData->soundMode`: 0 estéreo, 1 mono) igual a N, ou falha com arquivo e linha |
| `confere saga N` | (F4, etapa 9a) o fim da saga N da História visto no save em memória (`MSLOT_OUTRO_SEEN`, o valor 4, bit 2, de `gSaveData->slot[N].flags`, que o `HistOutro_Init` grava e o `HistSave` leva ao cartão). Com `SEMMAPA=1` o `roteiros.sh` confere também o arquivo do cartão das duas builds (`roteiros.py save`) |
| `termina luta` [`vence`\|`perde` [`apos N`]] [`max Q`] | (F4, etapa 9a) termina a luta que está andando pelo caminho do próprio jogo: espera o estado 3 da sequência da luta (`BtlSeqFight`) e derruba o lutador ativo do lado que perde (`vence`, o padrão: o lado 1; `perde`: o 0) com o dano do jogo (`BtlMember_Damage` com a vida inteira, que levanta os eventos de KO 0x4A e 0x48); o jogo decide o resto: no Duelo e nos outros modos o `BtlSeq_CheckBattleEnd` grava o vencedor por KO; na História (modo 1, em que o KO não se confere sozinho) o roteiro de evento do episódio dispara com o KO e grava o resultado (comando 9, `BtlFacade_SetResult`). Num time, derruba cada membro que entra; `perde apos N` derruba antes N adversários (um depois do outro, como na Sobrevivência) e então o do jogador. Termina quando a sequência sai do 3 (o anúncio do fim); mais de Q quadros (6000) é falha. O golpe sai no `BtlChars_SampleInput` (seção 6): por `--wrap` nas builds sem janela e, no 360, pela renomeação da chamada no `battle.c` (`c89.py`, `renomes`); com as mesmas proteções do `desbloqueia` |
| `confere save u8\|s32 DESL N` | (F4, etapa 9b) um campo do save em memória (`gSaveData`) pelo deslocamento igual a N: o que um modo grava no fim (a missão cumprida, os adversários vencidos da Sobrevivência, o lugar no ranking, o curso vencido) |
| `funde discos` | (F4, etapa 9b) o Disc Fusion sem a troca de disco: grava em `gProgress->discFlags` (+0x684, da sessão, não do save) os dois discos como lidos, o que o jogo faz ao achar o disco do BT1 ou do BT2 na bandeja (no port a unidade nunca abre, e o diálogo fica preso); antes de entrar no modo 24. Com as proteções do `desbloqueia` |
| `marca TEXTO` | uma linha no rastro; `marca memoria NNNNN` pede ao `roteiros.sh` (`SEMMAPA=1`) a memória das duas builds naquele vblank, com o conteúdo do arquivo NNNNN da partição 1 (um contêiner BPE inteiro: retrato, estágio, página) vivo e conforme |
| `inclui ARQUIVO` | outro roteiro, relativo à pasta deste |
| (F5, etapa 3) condições da luta, em `espera`, `aperta ... ate` e `repete ate` | `acao L A[-B]`: a ação atual do lutador do lado L (0 o jogador; `+0x948` do lutador, o número de `gBtlActHandlers`) é A ou está entre A e B, e o "ok" diz a ação que o jogo deu; `seq N`: o estado da sequência da luta (`btl_seq.h`: 3 o combate, 4 o anúncio do fim, 6 o menu do resultado); `pausa 1\|0`: o menu de pausa aberto ou fechado (`BATTLE_FLAG_PAUSE_MENU`); `dano L`: o lado L perdeu vida desde o começo do passo (o golpe acertou); `ki L N`: o ki do lado L chegou a N (100000 a barra); `janela N`: a janela contínua de combate da medida de tempo (`passos.c`) tem N passos. Lidas pelos deslocamentos do lutador (`gBtlChars`), sem chamar código do jogo |
| `selecao L N` e `time L CAMPO N`, em `espera`, `aperta ... ate` e `repete ate` | `selecao L N`: na seleção de personagens do Duelo (tela 39), o personagem sob o cursor do lado L (0 ou 1, na roda de formas a forma) tem o id N (os ids saem do rastro `selecao ... personagens A B` com `BT3_DOIS=1`); `time L chara\|estado\|cor\|celula\|membros\|linha\|coluna\|placa\|estagio\|cursor N`: a seleção de times (tela 40, o TeamSel do Tag Team e do Duelo em time; `BT3_TIME_RASTRO=1` põe estado, cursor, membros e personagem dos dois lados no rastro a cada mudança) |
| `arena N`, em `espera`, `aperta ... ate` e `repete ate` | na seleção do Duelo (tela 39), o estágio sob o cursor da grade de estágios tem o id N (o id de `stage_name`, não o índice na grade; `BT3_STAGES_DEBUG=1` lista os ids da grade em hexadecimal, seis por linha, e a coluna 6 é a da música). A seleção do BT4 aceita o estágio que vem marcado: sem `arena`, o roteiro luta numa arena qualquer. Estágio grande muda a luta: em South City (24) o Ultimate só saiu depois de chegar perto do adversário |
| `confere luta C0 T0 C1 T1 ESTAGIO MODO TEMPO NIVEL` | (F5, etapa 3) a luta que o jogo montou (`BattleSetup`), com ela andando: personagem e traje do membro 0 de cada lado, estágio (o atual igual ao de início), modo, tempo (índice de `gBattleTimeLimitTbl`) e nível do COM; um membro por lado, variante 0. Diferente: falha com os valores |
| `rastreia luta` | (F5, etapa 3) a luta no rastro dali em diante: cada estado da sequência (`roteiro: seq N`), a matriz de ações dos dois lados ao sair do combate (`roteiro: matriz lado L movimento N carga N ...`, as famílias do `roteiro.c`, `kFamilias`), o resultado gravado (`roteiro: resultado estado 4 vencedor 0xW razao 0xR vida A B`) e as janelas da medida de tempo (`roteiro: janela K passos N vblanks V ... fecha MOTIVO`). Só nos roteiros que o pedem: o rastro dos outros, e as referências deles, não mudam |
| `fim` | sem janela, encerra o programa (saída 0); no 360, solta o controle |
| `sai` | como o `fim`, e no 360 também encerra o jogo pela saída normal (`Port_Sair(0)`: grava a linha "memoria: pico", fecha o diário e as capturas); sem janela é o `exit(0)`. Os roteiros de ponta a ponta do console terminam com ele |
| `todos B1 B2 B3 B4 N` | os quatro controles ao mesmo tempo, cada um com os seus botões (`0` para neutro), por N quadros. Os outros passos movem um controle por vez (`jogador N`) e o quadro seguinte zera os demais; `todos` é o que faz a luta de quatro humanos andar junta |

Botões: `X`, `CIRCULO`, `QUADRADO`, `TRIANGULO`, `START`, `SELECT`, `CIMA`, `BAIXO`, `ESQUERDA`, `DIREITA`, `L1`,
`R1`, `L2`, `R2`, `L3`, `R3`. Falha (espera esgotada, arquivo ruim): "`roteiro: FALHA: ...`" com o arquivo e a linha,
saída 2 sem janela, tela vermelha no 360. Exemplo (de `duelo.txt`):

```
inclui boot.txt
quadros 90                        # o menu principal aceita entrada depois do fade e da animação
aperta BAIXO 3                    # História, Ultimate Battle, Torneio, Duelo
aperta X ate tela 38              # DuelMenu
quadros 120
aperta X                          # 1P contra COM
quadros 40
aperta X                          # luta simples
espera tela 39 max 600            # CharSel
```

**O desbloqueio** (só para os roteiros): o passo `desbloqueia` do `boot.txt` roda quando o fluxo do cartão do New Game
termina (`espera mcflow 0` depois da gravação), antes do `MainMenu_Init`, que monta a lista de itens (o Shenlong só
entra com as sete esferas). É determinístico: o mesmo quadro na x86 e na PPC (o `Save_UnlockAll` sorteia os itens
"novos" pelo gerador do jogo, que anda igual nas duas). Muda só o save em memória; o do cartão continua o do New Game
até o jogo salvar de novo. Onde mexe: `roteiro.c` (o passo) e mais nada; o jogo normal nunca tem `BT3_ROTEIRO` nem
`BT3_DESBLOQUEIO`.

**A vitória dada** (só para os roteiros, F4 etapa 9a): o passo `termina luta` serve a todo modo que só continua depois
de uma luta terminada (o resultado e o save da História; na 9b e na 9c, Missão, Sobrevivência, Sim Dragon, Torneio): a
luta começa e anda pelo roteiro como qualquer outra, e o passo derruba o adversário pelo dano do jogo, sem tocar no
código do jogo nem do port (`port/x360/headless/roteiro.c` e o `--wrap` do `headless.py`). Fica fora do jogo normal
como o `desbloqueia`: sem `BT3_ROTEIRO` o roteiro nem existe, sem `BT3_DESBLOQUEIO=1` o passo para o roteiro com erro,
e com um save no cartão no começo da rodada também (a vitória iria para o save de verdade). No 360, onde o link do XDK
não tem `--wrap`, o mesmo embrulho entra pela preparação: o `c89.py` compila o `src/battle/battle.c` com
`-DBtlChars_SampleInput=__wrap_BtlChars_SampleInput` (a única chamada, a do `Battle_Loop`, e a declaração do header
dentro dele), e o `roteiro.c` chama a original pelo nome (`#ifdef PORT_X360`), como já se fazia com o `main` e o
`Progress_Main`. O upstream não muda, e a `.text` da x86 também não (o `roteiro.c` da x86 sai igual depois do
pré-processador). Sem o passo, o embrulho só compara o pedido (`sDerruba`) e volta.

**Comportamento só do console no código do jogo: `PORT_X360`, não `PORT_BIG_ENDIAN`**. O
`PORT_BIG_ENDIAN` vale também na PPC sem janela dos roteiros, que se compara com a x86: um comportamento novo nele faz
as duas divergirem. Um comportamento próprio do aparelho usa `PORT_X360`, que só o `c89.py` define.
O antigo exemplo de DiscFusion_Input foi retirado na F9, etapa 2: desde
094a365b, DiscFusion_UpdateHave reconhece os dois discos sob PORT já no Init.
Não é mais necessário esperar o X para liberar as placas. A remoção do bloco
redundante manteve os objetos x86 e PPC idênticos sem depuração; o C89 completo
preparou 359 fontes sem falhas. A conferência do fluxo no 360 continua com o
XDK e o console.

**As ações do roteiro de evento da luta no rastro** (F4, etapa 9b): nas builds sem janela, cada ação do GSCF que
começa vai ao rastro, "`roteiro: gsc acao 10001 vblank V quadro Q`" (`gsc principal -1` na ação principal, `gsc roda
1000` na da carga), por `--wrap` no `Gsc_StartAction`, no `Gsc_StartMain` e no `Gsc_RunAction` (`headless.py`,
`roteiro.c`): o critério diz quais eventos da História rodaram nas duas builds, não só que a luta acabou igual. As
chamadas de dentro do `gsc.c` (uma ação que chama outra) não passam pelo `--wrap`; o 360 não escreve essas linhas.

**Como escrever um roteiro novo** sem ver a tela: rode-o na x86 sob o gdb com um `break *Snd_PlaySe` (cada aperto que
o jogo aceita toca um efeito: 1 0 mover, 1 1 confirmar, 1 2 voltar, 1 7 recusado) e um `break *Sprite_Unpack` com
`info symbol *(int*)$esp`; para o estado interno de uma tela, imprima os campos dela no mesmo comando (`gCharSel->side[0]->state`).
Uma rodada da x86 até a luta leva uns 10 s.

**Roteiros de luta (F5, etapa 3: `f5_duelo.txt`, `f5_treino.txt`, plano/F5/03.md).** O que custou rodadas:

- **A ação no estado, não o botão.** Cada ação exigida espera a ação do lutador (`aperta L2 ate acao 0 0x37`), e o "ok"
  do rastro traz a ação que o jogo deu; o `roteiros.py f5` exige a família pela faixa dele, não pela do roteiro (uma
  faixa alargada no roteiro não passa). Os botões do controle padrão (`Save_ResetOptions`, `BtlInput_GetKeyMask`):
  QUADRADO golpe, TRIANGULO esfera, CIRCULO defesa, X dash, L2 carga, L1 trava, R1 e R2 subir e descer; a técnica
  (Blast 2) é L2 + TRIANGULO com ki. As famílias de ação estão em `roteiro.c` (`kFamilias`), dos nomes dos handlers em
  `port/data/cod_1C3400.data.s` (a tabela começa no id 1: o `.space 4` é o 0).
- **O cursor do COM começa na segunda célula** do CharSel (a do jogador na primeira): `DIREITA 3` dá a quinta, o
  Kuririn. Confira com `confere luta`, que diz o que o jogo montou; a imagem do estágio não diz quem é o adversário.
- **O fim do Duelo é um menu dentro da luta** (estado 6, `BtlSeqEnd_Update`: o `PauseMenu` de resultado): a primeira
  opção refaz a luta, a segunda volta ao CharSel, a terceira ao DuelMenu, a quarta ao menu principal, e cada uma pede
  "sim" na confirmação, que começa no "não" e muda com CIMA (não ESQUERDA). Sem isso a luta fica parada no estado 6.
  No Treino, o menu de pausa: a quarta opção refaz a luta, a quinta volta ao CharSel do treino, a sexta ao menu
  principal, com a mesma confirmação.
- **A memória dos pontos da F5 é obrigatória** (`marca ponto`, etapa 5): os `f5_*` incluem carga, combate,
  técnica, pausa e retorno, conforme o roteiro. A opção `MEMLUTA` saiu. Cada dump tem o testemunho `.pool`
  produzido pela própria arquitetura (`headless/memoria.c`) e o esquema `.pool.json` do gdb (`campos.py --donos`).
  Falta de testemunho, dono, geração ou tipo vivo é erro, não uma classe genérica da arena.
- **Uma linha nova do rastro não pode ter " fim "**: o `roteiros.sh` acha o fim do roteiro por `^roteiro: .* fim `, e a
  primeira versão da janela ("... fim pausa") passava por fim do roteiro. As janelas dizem `fecha MOTIVO`.
- **Linhas novas no rastro só com um passo que as pede** (`rastreia luta`): o rastro se compara com as referências de
  cada roteiro, e uma linha nova em toda luta mudaria a referência de todos os roteiros com luta.
- **Uma marca logo antes do `fim` não tem imagem**: a imagem de uma âncora é a do quadro seguinte, e o `fim` encerra
  a x86 no mesmo quadro (a do `marca ponto retorno` faltou nas duas builds). Deixe quadros depois da última marca.
- **Um caminho novo na grade de estágios muda o resto do `stageFile`**: o buffer da imagem compactada (0x3B800 bytes)
  guarda o arquivo atual e, depois dele, bytes de uma imagem anterior maior (o `f5_duelo` passa pelo estágio 20 antes
  do 5: 8.004 palavras "igual-sem-inverter" na tela 39). É resto de buffer, como o do `faceFile`; ficou em
  `CLASSES_CONHECIDAS` com teto e só nas telas das seleções.
- **Um roteiro que passa por uma tela de `TELAS_MEM` sem carregar um dos conteúdos dela falha a memória da tela**: o
  `f5_treino` entra no Train (tela 44) e vai ao treino livre sem abrir aula, e a tela exige a `pagina_treino` viva. A
  linha "tela N sem o conteúdo X vivo e conforme" com "memdiff saiu com 0" é a expectativa do verificador, não memória
  diferente: leia a linha da DIFERENÇA antes de suspeitar de resto de buffer (a conferência final da etapa 3 da F5
  suspeitou do `stageFile`). A dispensa é por roteiro e tela (`roteiros.py`, `TELAS_MEM_SEM`) e só vale sem nenhum
  arquivo do conteúdo no `lidos.txt` da rodada.
- **Uma luta mais longa lê dados que as curtas não liam**: o `f5_duelo` (técnica, HUD dela, 3.000 passos) achou no
  `conv_tool --mapa` três posições que o conversor não troca do jeito que o jogo lê (plano/F5/03.md, seção 4).
- **Lua e troca de cenário estão nos dados do estágio**: o arquivo `0x171 + estágio` (`pzs3us1/(0x170 + estágio)`), o
  bloco na palavra 2 do cabeçalho; `+0x74` aponta as bandeiras (`STG_FLAG_MOON = 0x10`), `+0x14` o `StgInfo`, cujo
  `changeKind` 1 ou 2 troca o cenário no meio da luta (`BtlStage_GetChangeTarget`). A leitura está em plano/F5/03.md.

**A medida de tempo por passo** (`port/x360/headless/passos.c`, F5 etapa 3): a fronteira é a leitura do controle do
jogador 1 (o `Port_PadRead` da porta 0, nas três builds); a janela é o combate (estado 3) sem pausa; o trabalho é o
intervalo menos a espera de vblank (`gPortSleptNs`); o Present e as imagens vêm do `gs_d3d.cpp`; os descartes, de
`Passos_Descartes`. Nada se escreve durante a janela (nem os resumos de 60 quadros do `gs_d3d.cpp` e de 600 vblanks do
`estado360.c`); ao fechar, "passos: janela K ..." e, com `rastreia luta`, a linha determinística no rastro. A primeira
linha de todo log é "passos: origem COMMIT diff:HASH", o carimbo da build (`headless.py` e `build_f2.sh`):
`roteiros.py f5` e `passos.py` recusam o log de outra build (pelo commit e pelo hash da diferença; o sufixo
"(N alterados, M apagados)" do `wsl.sh enviar` só passa com zero e zero: `passos.py mesma_origem`). O aceite do console é `passos.py LOG... --console`.

**A prova do leitor de ISO no BT3 é a PPC pela ISO contra a x86 pela pasta.** A x86 não lê a ISO convertida do BT3: ela é
big-endian e o BT3 não tem o mapa de referência little-endian que o BT4 tem (`formatos/referencia-bt4-headless.md`).
Então só a PPC passa pelo leitor (`port/x360/src/iso360.c`, ligado nas builds sem janela por `headless/iso_stdio.c`) e
a x86 continua na pasta, com os mesmos critérios de sempre: `ISO=arquivo SEMMAPA=1 roteiros.sh` roda toda execução da PPC
sem mapa (principal, memória, imagens, ppca do som) com `BT3_ISO` e `BT3_DATA` numa pasta que não existe
(`$O/raiz-inexistente`), sem `BT3_CONVERTIDOS`, e exige em cada log da PPC a linha `iso: ...; os arquivos com conversor
já vêm convertidos`. Sem a raiz inexistente, o arquivo que o leitor não achasse na ISO cairia calado na pasta e a rodada
"pela ISO" provaria a pasta. O negativo é `estraga_iso.py` (inverte bytes no meio de uma entrada de uma cópia da ISO).
A ISO do console não serve tal qual para essa prova: o `convert_iso.py` troca a arte dos botões do PS2 pela do Xbox
(`--icones360`, texturas 10 a 27 da entrada 8 do `00004.bin`), e a pasta do `roteiros.sh` não troca. Na primeira
rodada (11/11) a PPC leu tudo pela ISO e saiu igual à x86 em rastro, lidos, luta e imagens, mas a memória reprovou em
todo ponto no mesmo bloco, 9.321 bytes de `00004.bin+0x1c260` a `+0x2203f`. A prova usa então uma ISO convertida com
`--sem-icones360` (só desenvolvimento), e uma conferência à parte mostra que ela difere da ISO do console só dentro
do `00004.bin`, na faixa dos ícones: o que passa pelo leitor com a ISO de prova vale para a do console.
No BT4 a imagem também leva os ícones do Xbox no `pzs4us1/00004.bin` (mesma folha, mesma arte, `imagem_bt4.py`).
Expectativa a confirmar na rodada: a x86 lê a mesma imagem pelo mapa de referência e vê os mesmos ícones, então a
prova do BT4 não precisa do `--sem-icones360` do BT3.

**Achar a posição de um item de menu de luta sem chutar** (roteiro `replay`, 12/11): os menus da pausa e do resultado
são dados (`gPauseMenu*`, `BtlMenu` em `include/battle/hud_0.h`: itens de 0x30 bytes, `id` em +4, `type` em +0x14,
`disabled` em +0x1C), e na x86 o endereço sai do `nm`. Um gdb com `break PauseMenu_GetMenu` e um bloco `python` que
lê `items` (+0) e `count` (+4) de cada menu lista tudo numa rodada de segundos (o roteiro corre até a primeira
pausa ou resultado): o item 0 é o "voltar" desabilitado, o cursor começa no primeiro habilitado (índice 1) e o
número de BAIXO é o índice do item menos 1. O palpite do roteiro escrito sem rodar (um BAIXO para "Salvar replay")
caía na revanche (id 0x13), porque o menu do replay gravado tem seis itens e o "Salvar replay" (id 0x17) é o último.
Para só a x86, sem o `roteiros.sh` (cada volta em uns 10 s): o mesmo ambiente (`BT3_GS=none BT3_SETTINGS=
BT3_SOUND_TICKS=1 BT3_NOMOVIE=1 BT3_MENU_ITEM4=0 BT3_DESBLOQUEIO=1`), `BT3_ROTEIRO=roteiro.txt`, `BT3_SAVES=` uma
pasta nova e vazia e `port/build/x86/bt3_x86`.

**Roteiros de console de ponta a ponta: o Tag Team e o Duelo pesado do BT4** (13/11, `tag_q4.txt`, `tag_q2.txt`,
`bt4_duelo_pesado.txt`; ambientes em `local/console/roteiros-tag/`, fora do git). Para o mantenedor medir à mão sem ter de
percorrer os menus: do boot (pelo `boot.txt`) até a luta de uns 2 minutos e a saída limpa (`sai`). O que custou rodada:

- **Os controles já eram simulados:** o roteiro dá os quatro controles como conectados nas três builds (`pad360.c` e
  `sem_pc.c`; a configuração dos controles do menu do mod só confere `Port_PadConnected`), e `jogador 1|2|3|4` já escolhia
  qual controle aperta. Faltava apertar vários ao mesmo tempo (`todos`), terminar a luta por tempo (`repete ... por N`),
  sair do jogo no 360 (`sai`) e achar um personagem na grade (`selecao L N`).
- **Menu do mod:** SELECT (Back no Xbox) abre a lista (a primeira linha é o Team Battle); X abre "jogadores" e BAIXO k escolhe
  One a Four Players; na página de equipes o foco desce até o cartão da configuração dos controles (BAIXO 3 com quatro
  humanos, 2 com dois) e X abre, X aceita e X vai aos lutadores. Sem imagem (o menu não muda a tela do rastro), espere por
  quadros e confira numa imagem da x86 (`BT3_IMAGENS`).
- **Seleção de lutadores (tela 40): `time L estado|cursor|membros N` é a condição.** Cada lutador leva quatro X (personagem,
  forma, itens, cor; sem formas o estado 1 não aparece), e **um X apertado durante a animação se perde** (o X logo depois do
  último estado 6 não fazia nada por uns 40 vblanks e o `espera estado 0` esgotava): todo X vai com a condição
  (`aperta X ate time 0 membros 2`, que só aperta de novo se a condição não vier). A vaga seguinte é do dono dela
  (`TagSession_Owner`); vaga sem dono (parceiro do COM) é do controle 1 e pede mais um X na pergunta do nível. Com a variável
  `BT3_TIME_RASTRO=1` o rastro dá, a cada mudança, o estado, o cursor, os membros e o personagem dos dois lados.
- **A luta de vários humanos:** `acao L A-B` aceita L até 3 no Tag Team (o lutador pelo lado, em ordem: 0 = jogador 1, 1 =
  jogador 2, 2 = jogador 3...), e `dano`/`ki` também (até 9). O agarrão é X duas vezes seguidas (menos de 7 quadros entre elas)
  sem direção, perto do alvo (comando 92): `ritmo 2 2` e `aperta X 2` depois de um QUADRADO que aproxima. Meteoro: QUADRADO
  segurado uns 14 quadros com BAIXO (as ações 0x47 a 0x4C). Ultimate do BT4: L2 + BAIXO + TRIANGULO com o ki, o estoque de
  Blast e o Sparking! (poder 30000), como no `bt4_broly_tec4.txt`.
- **Tempo fixo sem falha:** o `repete ate seq 4 por 3300` roda o bloco até o fim da luta (KO ou tempo do jogo) ou 3300 quadros
  (uns 110 s a 30 por segundo), o que vier primeiro; o `max` falharia no fim do tempo. Depois, `quadros 30` e `sai`.
- **Goku Black não existe no elenco da imagem de teste** (nenhuma das 140 células da grade, que tem 7 colunas e 20 linhas, e
  nenhuma forma do Goku Early ou do Gogeta). O Gogeta Blue é a forma "Super Saiyan God SS" do Gogeta (personagem 85, forma 139);
  o oponente do `bt4_duelo_pesado.txt` é o Zamasu (Fused), personagem 76. O mapa de ids saiu de `BT3_DOIS=1` (o rastro
  "selecao ... personagens A B" de cada troca de cursor) e dos nomes nas imagens; **o nome na imagem atrasa uns quadros em
  relação ao id do rastro**: leia o nome uns 45 quadros depois de parar o cursor.
- **Para rodar sem imagem na x86** (uns 5 minutos cada, o Tag Team de quatro vistas a 1,9 vez o tempo real): `BT3_GS=none`,
  `BT3_IMAGEM_TESTE=1`, `BT3_ISO` com a imagem `bt4-x360.idx`, `BT3_ISO_REFERENCIA` com a referência da imagem
  (`referencia_imagem_bt4.py ISO IMAGEM.idx SAIDA`, uns 6 minutos), `BT3_TAG_TEAM=1`, `BT3_DESBLOQUEIO=1` e uma pasta de saves
  vazia; as imagens (`BT3_IMAGENS`) deixam a luta de quatro vistas uma vez e meia a sete mais lenta.

### Achar o que depende da ordem dos bytes

| Ferramenta | O que faz |
| --- | --- |
| `headless/rastreio.c` | runtime de instrumentação (ASan em modo chamada): cada byte lido do disco ganha uma origem (arquivo, deslocamento), e cada leitura dele é anotada com a largura e quem leu |
| `rastreio.py mapa` | do rastreio, o mapa "arquivo, deslocamento, largura" que a build PPC usa para inverter na carga; conflitos vão para um arquivo à parte e nunca são invertidos |
| `headless/inverter.c` | aplica o mapa na PPC (na leitura do arquivo e na saída da descompressão) |
| detector de visões (`BT3_VISOES` no `rastreio.c`, `visoes.py`) | acusa memória gravada com uma largura e lida com outra (u8 de um s32, u64 sobre dois u32). A lista de pares já tratados fica em `visoes_resolvidas.tsv` |
| `tipos.py` | liga cada leitura do rastreio a struct e campo do código (coluna do DWARF + AST JSON do clang) |
| `port/x360/conv/` (`conv_tool`) | conversores por formato em C89, para o instalador do 360 e para o PC: troca in-place com limite conferido e cada byte marcado; `conv_tool --mapa` confere contra o rastreio e mede a cobertura (decisão 12); `--disco` termina com o censo dos arquivos de menu por faixa de id (quantos arquivos e contêineres BPE ainda sem conversor); `--pecas` valida cada peça comum dos menus (`formatos/menus-pecas.md`) só na seção dela, em todo pacote do disco que a usa (a tabela `sUsos`), antes de o pacote inteiro ganhar conversor, e com `--mapa` confere só as posições dessa seção. No `--mapa`, uma leitura de 2, 4 ou 8 bytes sobre texto que o conversor deixou em bytes (o laço do fim do rótulo do Flash vira `strlen` na x86r) conta à parte, "em cadeia de texto lida por inteiro". Arquivo e seção para formato numa tabela só (`sFaixas`, conv.c). A `conv_tool` se compila sem `conv_jogo.c`, a ponte do jogo, que cita funções dele. Cada conteúdo descomprimido (`ARQ@0xN#bpe`) se converte também pelo caminho do jogo (`Conv_FormatoBits`, o mapa de bits de `conv_jogo.c`): bytes, resultado e cobertura têm de ser os mesmos, e o conteúdo tem de caber em `CONV_JOGO_MAX` |
| `convert_iso.py` e `teste_iso_convertida.py` | instalação no PC da decisão 23: usa `conv_tool --lista-conversores` e `--saida`, publica uma ISO do mesmo tamanho só depois da reabertura integral; `--conferir --dados DIR` confere outra vez contra os dados extraídos. O teste completo provoca recusas e estragos e roda `--disco`. Contrato e comandos em `formatos/iso-convertida.md`; marca versão 3 com ícones Kenney, transições de cenário e recusa de conversões antigas no 360 |
| `converter_pc.py`, `conv_windows.sh`, `conv_linux.sh` e `pacote_pc.py` | a conversão no Windows e no Linux sem instalar nada (o zip da release leva `pc-converter/windows/` e `pc-converter/linux/`, o `pacote.py` chama o `pacote_pc.py`): o `converter.bat` do pacote roda o Python embutido oficial sobre o `converter_pc.py` (no Linux o `converter.sh` usa o python3 do sistema, com `conv_tool` estático musl e `conv_bt4.so` glibc 2.17 saídos do mesmo zig), que reconhece a ISO (BT3 USA ou BT4 B14 Rev2 inglês), mostra o espaço e chama o `convert_iso.py` ou o `imagem_bt4.py` (imagem normal, sem environment; as cinco receitas de teste viraram normais na 1.2.0); o conversor do Windows sai do Linux pelo zig (`conv_tool.exe` e `conv_bt4.dll`) (o `(c)CRI` partido do `bt4_fluxos.c` só some do `conv_tool` de Linux: o clang do alvo Windows junta os literais e deixa a sequência no `.exe`, por isso o `pacote_confere.py` não procura essa assinatura em binário). Aprendizados em "A conversão no Windows", na seção 6 |
| `teste_iso_avisos.py` | F8: o leitor `iso360.c` real sobre a API de teste do Linux, com cabeçalhos, diretórios e AFS inventados em imagens esparsas; confere identificação, recusas e escolha da convertida, exige falha numa cópia estragada e acusa seis mutantes em execução; sem console nem emulador |
| `elfdados.py` | retipa as tabelas de dados do executável (o splat põe `.long` em tudo) pela largura lida |
| `bitfields.py` | reescreve os campos de bits do C pré-processado para o GCC big-endian ter a ordem do PS2 (no 360 é `#pragma bitfield_order(lsb_to_msb)`) |
| `headless/chamadas.c`, `chamadas.py` | sequência de funções chamadas nas duas builds, para achar onde a execução se separa |

---

## 3. O processo por fases

| Fase | O que prova | Onde roda |
| --- | --- | --- |
| F0 | toolchain, empacotamento, nome e ícone, log no console, FPU e memória do 360 (sonda) | console |
| F1 | o jogo em ordem de bytes big-endian igual ao little-endian, sem janela | WSL (qemu-ppc) |
| F2 | o mesmo jogo sem janela no 360, com o float de verdade do 360 | console |
| F3 | renderizador (D3D9 do 360, shaders) e pacotes da GPU | console |
| F6 | áudio (XAudio2, XMA) | console |

A F1 existe porque testar ordem de bytes no console custa uma rodada manual por tentativa. No qemu
roda uma luta inteira em 20 minutos, com comparação automática.

### Ícones na instalação e dados dos roteiros

A troca dos ícones usa `conv_tool --icones360 --saida`, nunca o `--saida` comum dos
roteiros. A PPC lê arquivos pré-convertidos por essa ferramenta: trocar a arte por
padrão faria a PPC divergir da x86 apesar de ambas partirem do `gamedata` original.
`teste_icones360.py` compara os dois caminhos: só a instalação muda 10 a 27.

O `TEX0` de `TexEntry` é um u64 trocado inteiro por `Conv_U64`: depois da conversão,
a palavra alta fica em +0x30 e a baixa em +0x34. Não usar a ordem de duas palavras
do fluxo GIF para validar esse campo. A primeira conferência da troca recusou a
folha válida por essa confusão; o teste da API cobre a folha convertida real.

O PNG `xbox_lt.png` do Kenney é indexado de **4 bits**, enquanto os outros nove são
de 8. O gerador sem dependências trata os dois e confere CRC e filtros. A primeira
execução mostrou essa diferença; não recodifique os PNG originais no repositório.

### 3.1 O ciclo de um problema de ordem de bytes

1. Rode o ciclo (`f1.sh`). Se a luta diverge, `compara.py` diz o primeiro quadro.
2. Não adivinhe: localize. Use bissecção do mapa (variantes com grupos de conflitos invertidos,
   rodando em paralelo), `chamadas.py` para ver onde a execução se separa, ou `memdiff.py` num quadro
   antes da divergência.
3. Classifique o problema (seção 5.1) e corrija na classe certa:
   - dado do disco: conversão por formato;
   - campo de bits: pragma;
   - visão com outra largura: macro ou `#ifdef` no código.
4. Rode de novo e confira que nada mais mudou: as ferramentas de comparação têm de ser rigorosas.

### 3.2 Decisões numeradas

Toda escolha que mudaria o projeto entra em `docs/x360/decisoes.md` com data e o porquê, inclusive
o que foi recusado. Hipótese que se provou errada não se apaga: ganha uma nota com o que se viu.

---

## 4. O método de trabalho com agentes

- **Estudo antes de código:** três agentes em paralelo, cada um com um escopo (setup e lições
  locais, ports de referência no GitHub, conhecimento geral do console e do jogo). Cada um
  escreve um documento em `docs/x360/pesquisa/`.
- **Crítica antes de cada etapa grande:** um agente revisor independente, com instrução para não
  editar nem recompilar, não trazer dados do jogo e preferir rodar análises leves. Peça a ele:
  - se a afirmação central se sustenta (o que exatamente foi comparado);
  - se cada correção vale em todos os usos;
  - onde as ferramentas falham em silêncio;
  - os riscos da próxima etapa.

  As três revisões da F1 acharam problemas reais. O padrão que mais se repetiu: **ferramenta de
  comparação que aceita como igual justamente o erro que ela devia achar.**
- **Todo verificador precisa ser visto falhando.** Antes de confiar num verificador (script de conferência, caso de
  teste, checagem no build), rode-o com uma entrada estragada de propósito (uma cópia num diretório temporário, nunca
  a referência real) e veja-o acusar e sair com código diferente de 0. Um teste que nunca falhou não prova nada: a
  revisão da etapa 4 da F4 achou um `roteiros.sh` que só devolvia a saída da soma (referência diferente passava), um
  `roteiros.py` que contava erro do `conv_tool` como "convertido" e pulava o "sem conversor" do que não é de menu, e
  um save que dizia "gravou ok" com o arquivo antigo no lugar. Nenhum deles tinha sido visto falhando.
- **Formatos em linha de produção:** um agente escreve a especificação de um formato a partir do código
  (com o rastreio e o disco inteiro como conferência, sem trazer bytes do jogo); outro agente, ou você,
  escreve o conversor seguindo a especificação seção a seção, com critério de aceite fechado (`conv_tool
  --disco` sem erro, `--mapa` sem divergência nos arquivos da luta, os já aprovados continuando aprovados).
  Quando a validação do disco inteiro acusa um caso que a demo não exercita, um agente amplia a
  especificação com o caso exato (a mensagem do conversor diz qual arquivo e qual entrada). Revise o
  código do agente e rode os testes você mesmo antes do commit.
- **O relatório do agente não é verdade:** confira cada achado antes de corrigir (a maioria
  procede, mas não todos).
- **Fazer o programa dizer onde morreu antes de adivinhar** (vale para o console e para a F1).
- **Separar rodar de analisar (16/10/2026).** O emulador não custa token; custa o agente vivo esperando por ele. A
  cada passo o agente reenvia o contexto inteiro, e uma espera de mais de 5 min expira o cache e o regrava inteiro.
  Na tarefa 9c-2 foram 36,7 milhões de tokens de leitura de cache e 2,7 milhões de escrita, contra poucos milhares de
  saída (o código). Por isso, numa rodada longa (a conferência oficial, os roteiros de uma tarefa, a rodada completa):
  1. o agente prepara o commit e dispara a rodada num serviço (`systemd-run` no WSL; `setsid` com log no Deck) e
     termina, entregando o que falta conferir;
  2. um vigia de shell em segundo plano (que não gasta token) espera o fim do serviço;
  3. só então um agente novo, com contexto pequeno, lê o resultado da rodada e age: "tudo certo" fecha a tarefa; uma
     falha vira uma tarefa nova com a linha da falha e o caminho do log.

  Rodadas curtas de desenvolvimento (uma build, um roteiro durante a investigação) continuam dentro do agente.

- **Passagem de chat (04/11/2026).** Um chat longo perde o começo quando o contexto é resumido, e um chat novo só sabe o
  que está escrito. O que só existe no contexto (o estado das filas do Codex, o que está no console, as perguntas em
  aberto, uma decisão dita de passagem) some se não for escrito antes. Quando o contexto estiver grande, ou o mantenedor
  pedir, ou antes de parar por muito tempo:
  1. **Decisões** do mantenedor vão para o `docs/x360/decisoes.md` (ou para a tarefa do Codex que vai escrevê-las, dito
     na passagem). **Aprendizados** que custaram rodada vão para a seção 6 deste guia. Os dois no mesmo commit da
     passagem, com push pelo mantenedor.
  2. **Estado** vai para a memória `passagem` (um arquivo só, sobrescrito a cada passagem, com a data no topo): as
     frentes do Codex numa tabela (unidade, branch e tarefa, estado, o próximo passo meu), as entregas recebidas e
     ainda não revisadas, o que está no console e o que sobrou de teste lá, as pendências e perguntas com o mantenedor, e os
     ambientes ainda não conferidos. O que vale para sempre vai para a memória própria do assunto, não para a passagem.
  3. **Conferir antes de escrever**: rodar `port/x360/tools/status_wsl.sh` e escrever o que ele mostra, não o que eu
     lembro. Ao começar um chat novo, ler a memória `passagem` e rodar o mesmo script antes de agir.
  4. Dizer ao mantenedor, numa lista curta, o que foi escrito e onde, e o que ficou fora (por exemplo, um teste em
     andamento no console).
  A passagem não substitui o relatório das tarefas: a verdade de cada frente continua no `~/entrega-*.md` dela.

---

## 5. Aprendizados de ordem de bytes (PS2 little-endian → 360 big-endian)

### 5.1 As classes de problema

1. **Dados do disco.** Cada formato (modelo, textura, animação, colisão, som, fonte) é uma struct
   lida direto do buffer. Precisam de conversão **por formato e por tipo**, a partir das structs da
   decomp, na carga (decisão 8). O mapa por posição do rastreio é andaime de teste, não produto:
   ele só cobre o que uma luta leu.
2. **Tabelas do executável.** O ELF do jogo (do disco do usuário) tem tabelas de dados que no 360
   chegam little-endian. O splat tipa quase tudo como `.long`, então tabelas de `s16` e `u8`
   saem trocadas num assembler big-endian. É mais um formato da conversão.
3. **Campos de bits.** O código conta com o primeiro campo no bit 0 (`task->bits = ~3`). No 360:
   `#pragma bitfield_order(lsb_to_msb)` do MSVC do XDK. No GCC da F1: `bitfields.py`.
4. **Visões com outra largura** (punning, union, cast): u8 lido de um s32, u16 da metade de um
   u32, u64 sobre dois u32, cores gravadas em metades de um u64, etiqueta DMA gravada como u32 e
   lida por metades. Correção no código, de dois jeitos:
   - quando é a leitura que muda: as macros `PS2_LOW(T, x)` e `PS2_LD64(x)` de `include/types.h`
     (na build de matching expandem para a expressão original; o port as redefine em
     `port/include/port_compat.h`). Uma etiqueta de quatro letras comparada com uma palavra lida
     (o `"btls"` do setup da luta contra o `*(u64 *)` do `BattleReplay_Load`) leva `PS2_TAG32(a, b, c, d)`:
     o `PS2_LD64` mantém cada palavra na ordem do host, então a constante também tem de vir nela. Esse
     caso deixou o replay sem funcionar no 360 em todas as releases até 12/11/2026 (pendência 21): a
     comparação sempre falhava, quem chama ignora o retorno e a luta saía com o personagem 0. A
     varredura dos casts só olhou o que a luta de demonstração executa, e nenhum roteiro passava pelo replay;
   - quando é o layout que muda: `#ifdef PORT_BIG_ENDIAN` trocando a ordem dos campos dentro da
     mesma palavra. Toda struct assim tem de constar em `layout.PERMUTADAS`, com o motivo;
   - pacotes da GPU (decisão 19): o valor de 64 bits fica como duas palavras, a baixa primeiro, com `PS2_PKT64` em
     cada gravação e `PS2_PKT64_FIELDS` nos campos de bits (`formatos/gpu.md`).
5. **Ordem de avaliação de argumentos.** Uma função que lê e preenche a mesma variável na mesma
   chamada dá resultados diferentes entre clang e GCC (e o MSVC é um terceiro). Corrige com
   `#ifdef PORT`, que vale para qualquer host.
6. **Float.** O 360 arredonda add/mul para zero e divide no mais próximo; o PS2 tem as regras dele.
   As builds da F1 usam o float do PS2 em software para isolar a ordem de bytes; o float do 360 é
   assunto da F2.
7. **Dado que o jogo grava e lê de volta (o save).** A imagem de memória vai ao cartão na ordem do host, e a soma do
   jogo (bytes somados, no BT3 o `McCard_Checksum`) dá o mesmo valor para os mesmos bytes em qualquer ordem: ela não
   recusa um save de outra ordem, só as palavras onde a soma se guarda é que saem trocadas. No BT3 o teste ainda
   aceita quando UMA das duas palavras confere, e um save de PC cuja soma tem um byte zero (um em 128) carregava na
   PPC com todos os números trocados (F4, etapa 8). Não confie que "a soma pega": calcule o que o teste do jogo faz
   com as palavras lidas na outra ordem, e prove com um save de outra build acertado para o pior caso
   (`save_entre.py estraga ... soma0`). No BT3 a recusa é pelo cabeçalho (`PORT_BIG_ENDIAN` no `McCard_Checksum`:
   palavra acima de 0xFF é de outra ordem), sem mudar o formato.

### 5.2 Achar as visões

- **Varredura estática** pega o que o jogo não executa na luta de teste. O `grep` de
  `*(uN *)&`, `((uN *)&x)[i]` e uniões, triado à mão, achou 7 casos que o detector não via.
- **Detector dinâmico:** cada byte guarda a forma da última gravação (largura e posição), o valor
  gravado e quem gravou. Uma leitura com outra forma vira suspeita. Detalhes que custaram rodadas:
  - byte cujo valor atual não é o gravado foi escrito por código sem instrumentação (struct passada
    por valor, libc, código do port): trate como neutro. Isso substitui "pilha neutra", que dependia
    do endereço da pilha e se desligava por ASLR;
  - cópia em laço (lê N, grava N do mesmo valor, mesma largura) leva a forma junto. Não tente casar
    a gravação com um pedaço de uma leitura mais larga (vetor regravado componente a componente):
    zeros coincidem, e isso espalhou origens erradas (conflitos do mapa de 266 para 3.585) e, mesmo
    levando só a forma, multiplicou os falsos do detector (de 18 para 326 combinações);
  - copiar um valor lido mais estreito que a gravação é o próprio erro; copiar mais largo (dois
    floats como 8 bytes) não muda nada;
  - o teste de "simétrico" (a leitura dá o mesmo valor nas duas ordens) compara o trecho
    `[p, p+s)` com `[gw-p-s, gw-p)` na mesma ordem, não byte a byte espelhado;
  - o detector roda na x86, onde as correções `#ifdef PORT_BIG_ENDIAN` não valem: o par
    continua aparecendo e vai para `visoes_resolvidas.tsv`.

### 5.3 Rastreio confiável

- Sem junção de leituras: `-mllvm -aggressive-instcombine-max-scan-instrs=0` (o clang junta
  bytes vizinhos num load de 4), `-fno-slp-vectorize -fno-vectorize`.
- Não use `-O0` para "ver melhor": o jogo tem comportamento indefinido e diverge.
- Instrumentar a pilha também (`-asan-stack=0` só tira as zonas vermelhas, e
  `-asan-skip-promotable-allocas=0`, `-asan-use-stack-safety=0`).
- Rode com `setarch -R` para o resultado não depender do ASLR.
- **A tabela do rastreio enche nos menus.** 2^23 posições bastavam para a luta da F1; um roteiro do boot até a luta do
  Duelo lê 7,4 milhões de posições, e a de 2^23 só aceita 7,34 (enche a 7/8): a saída diz "TABELA CHEIA" e o mapa fica
  sem o resto, em silêncio para quem não lê a última linha. `BT3_RASTREIO_BITS=24` (uns 940 MB) nos roteiros; até 24
  bits o espalhamento é o de sempre, e o `rastreio.tsv` da F1 não muda.
- Conflito (byte e número, duas larguras, leitura começando dentro de um número) **nunca**
  gera inversão. Ele vai para uma lista e se resolve pelo tipo do campo (`tipos.py`).
  Exemplo real: as flags de polígono do cenário são s32 no disco e o jogo lê um byte delas numa
  cópia dentro de `BtlCapiBPose`, struct que já foi permutada. Com o campo identificado, o conflito
  se resolve sozinho.
- **O despejo do rastreio grava em `<arquivo>.tmp` e renomeia no fim** (`rastreio.c`, `abrir_saida`/`fechar_saida`): o
  `fopen "w"` direto deixava um arquivo truncado, com cara de saída boa, numa rodada interrompida (o dwnhl perdeu seis
  horas de rodada assim, com um arquivo de 0 bytes). Agora a interrupção deixa o arquivo anterior inteiro ou nenhum (e um
  `.tmp` sobrando). `teste_rastreio_atomico.py --mutante` mata o processo no meio da gravação com `RLIMIT_FSIZE`
  (SIGXFSZ), sem precisar de tempo nem de `kill`, e vê o despejo antigo falhar.

### 5.4 Comparação confiável

- Compare a **memória**, não só os valores que você imprime: a luta "batia" em 11 palavras
  enquanto o heap estava deslocado por uma struct de tamanho errado.
- Pareie o heap pelos blocos do alocador do jogo, não pelo endereço.
- Faixa de ponteiro do port a partir da base de ligação, não do menor símbolo (símbolos TLS valem
  0 e fariam qualquer inteiro pequeno passar por ponteiro).
- "Igual sem inverter" é uma classe à parte: é certo para bytes e errado para u32.
- Confira o layout de toda struct pelo DWARF. O clang só grava os tipos usados por variáveis:
  compile com `-fno-eliminate-unused-debug-types`.
- Apague as saídas de uma rodada antes da seguinte: um comando que nem chegou a rodar (127) deixou o
  `hash.txt` velho no lugar, e a comparação "passou" com o resultado anterior.
- Atribuição de variável no começo de um comando não pode vir de expansão (`${X:+VAR=...}`): o bash a trata
  como nome do comando. Use `env` com um vetor.
- Carimbe cada build com a origem (commit, hash da diferença incluindo arquivos novos, hash do
  rastreio usado), e só compare builds do mesmo carimbo.
- **O par de um u64 se acha pelo endereço, não pelo deslocamento na região.** Os blocos do heap do jogo começam em
  qualquer múltiplo de 4; o `memdiff` juntava a palavra `o` com a `o ^ 4` da região e, num bloco que começa em 4 mod 8,
  juntava metades de dois u64. Os dois buffers de pacotes da GPU, com o mesmo conteúdo, saíam um com 13.799 palavras
  "diferentes" e o outro com 8.682 "u64"; o `SaveData.charaBits` (u64 nativo, valores iguais) saía "diferente".
- **A classe por palavra não serve para palavra com larguras misturadas.** Dois bytes e um u16 na mesma palavra
  (`FontIconDef`, `FlashTl.state/depths`, o registro de golpe do 00001) e os u16 desalinhados do Flash dos menus saem
  "diferente" ou "2xu16" mesmo convertidos certo: 19.632 "diferentes" no quadro 3000 dos menus, todos assim ou do erro
  acima. Compare pela largura de cada campo:
  - buffer que guarda um arquivo (ou o conteúdo descomprimido): `conv_tool --marcas DIR` grava a largura que o
    conversor deu a cada byte (só larguras) e `memdiff.py --marcas heap#N=DIR/arquivo.marcas` confere número a número
    ("conforme" / "fora-do-formato");
  - struct do código: `campos.py` compara folha a folha pelo tipo do DWARF (via gdb), e `campos.py --donos` diz quem
    alocou cada bloco do heap vivo num vblank.
- **Quem gravou uma palavra:** watchpoint de hardware do gdb na x86, com o vblank do `Port_StateLog` numa variável de
  conveniência. A palavra "diferente" do buffer de pacotes não era gravada desde o vblank 197 (resto de um quadro do
  cartão de memória, além do fim do pacote atual): sem isso, a procura seria no desenho do título.
- **A macro de troca fica na gravação, não nas macros de valor.** A decisão 19 esperava que a maior parte viesse de
  `GIF_TAG_EX` e das `GS_SET_*`; a auditoria pelo AST mostrou cerca de 2.000 gravações de 64 bits em pacotes, a maioria com literal ou
  número de registrador gravado direto (`p[0] = 0x44; p[1] = GS_ALPHA_1;`). A troca dentro da macro de valor deixaria
  essas de fora e trocaria duas vezes onde o valor também passa pela gravação. O `.i` já não tem macro: a reescrita
  foi pelo texto do fonte, na linha que o AST aponta, e o que vem de macro de função (três nos efeitos) ficou à mão.
- **Campo de bits sobre um número não se permuta junto com o pacote.** `EftPrim` é uma visão de bits sobre um `u64`
  local (número) que depois se copia para o pacote; as 26 structs XYZF2, ao contrário, são o próprio pacote. Olhe
  cada uso da struct antes de inverter a ordem dos campos.
- **Revisando campo de bits em big-endian, lembre que o port já os põe do bit 0 para cima** (pragma no 360,
  `bitfields.py` no GCC). Pelo padrão da PPC (do bit mais alto para baixo), a `PS2_PKT64_FIELDS`, que só troca as
  metades, pareceu errada na revisão da etapa 4 e quase foi "corrigida" para a ordem que gravaria as palavras
  trocadas. Leia a ordem pela regra do port, não pela ABI.
- **"A x86 continua igual" não se prova pelo hash de memória inteira.** A coluna 2 do `hash.txt` muda entre duas
  rodadas da mesma x86 (13 palavras: endereços da pilha e afins). Prove pela seção `.text` (`objcopy -O binary
  --only-section=.text` e `sha1sum`: a mesma antes e depois), pelos valores da luta (`compara.py`) e pela memória
  comparada com uma segunda rodada da base.
- **Float em hardware na PPC: o GCC junta `a * b + c` num `fmadd`**, que arredonda uma vez só; a x86 com SSE2 não tem
  FMA. O rasterizador de referência saiu com 1 a 9 pixels de borda diferentes em 4 de 125 quadros do título, sem nada
  de ordem de bytes. O resto do port já compilava com `-ffp-contract=off`; o GS da PPC passou a compilar também. Antes
  de procurar troca de bytes numa diferença pequena de imagem, conte os `fmadd` no objeto
  (`objdump -d | grep -c fmadd`).
- **A última linha de uma rodada cortada pelo `timeout` sai pela metade** (o stdio grava em blocos de 4 KB): o
  `compara.py` acusava 1 quadro diferente, o último. Agora ele ignora a linha sem o fim de linha.
- **Soma de verificação sobre bytes de números nativos** (`McCard_Checksum` do cartão de memória) dá outro valor em
  big-endian, e confere em cada build: é esperado enquanto o save não sai de uma máquina para outra.

### 5.5 Conversores por formato

- **A ISO do BT3 também tem UDF (F5, etapa 2).** Não tomar a lacuna entre diretórios e arquivos, nem a cauda da
  imagem, por espaço livre só pelo ISO 9660: há metadados UDF nesses setores. A marca da ISO convertida ocupa
  512 bytes de folga interna do cabeçalho AFS0, com limites e ausência de leitores provados em
  `formatos/iso-convertida.md`. Conferir toda a imagem fora das conversões e da marca preserva também UDF.
- **Publicar sem substituir exige uma operação atômica.** Testar a existência e depois usar `rename` no Linux
  ainda pode apagar uma saída criada durante a conversão. Usar `renameat2(RENAME_NOREPLACE)` e provocar essa
  corrida com um destino preexistente; ambos os arquivos precisam permanecer intactos.
- Especificação antes do código (`docs/x360/formatos/`), escrita do código da decomp por um agente e
  conferida contra o rastreio por entrada. O conversor segue a especificação seção a seção.
- Contêiner com tabela de deslocamentos: valide a tabela (contagem, ordem, fim igual ao tamanho do arquivo)
  antes de confiar nela.
- Exija zero no enchimento: foi assim que apareceram bytes não nulos no alinhamento depois das malhas e
  depois do fluxo BPE. Só se libera um trecho depois de confirmar que o jogo não o lê, e com comentário.
- Dado comprimido não se converte no arquivo: converta o resultado da descompressão, no caminho de quem usa
  aquele formato (não no descompressor, que serve a vários formatos).
- Valide no disco inteiro, não só nos arquivos da luta de teste: no BT3 a especificação de personagem feita
  pela demo convertia 860 de 1.976 arquivos; os erros (costura, tipos de efeito, variantes de pacote,
  trajes vazios, a faixa do registro maior que o elenco) só apareceram assim.
- Reconheça o formato pelo jeito que o jogo escolhe o arquivo (o id: `chara*10 + 0x590...`), não por uma
  lista; e confira a estrutura (contagem da tabela) dentro do conversor.
- A validação contra o rastreio tem três números: posições iguais, com outra largura, não trocadas. Todos os
  três importam; a cobertura de bytes diz o que o rastreio não viu.
- Descompressor comum a dezenas de formatos (no BT3, o `Sprite_Unpack` dos menus, com mais de 80 chamadas): o gancho
  fica em cada chamador, com o nome do formato, porque só quem chama sabe o que descomprimiu. A ferramenta de teste
  repete essa escolha numa tabela (arquivo e seção para formato) e converte o conteúdo pelo nome que o rastreio dá
  (`arquivo@0xDESL#bpe`), no `--mapa` e no `--disco`.
- **Gancho por chamador precisa de rede.** Com dezenas de chamadores, um esquecido deixa o conteúdo cru e o jogo cai
  longe (no BT3, o menu principal no console, uma rodada inteira). Duas redes: um verificador estático
  (`unpacks.py`: chamada sem gancho, buffer ou formato errados) e uma guarda em tempo de jogo, só em big-endian, que
  anota o buffer descomprimido e quem pediu e para com o nome no primeiro ponto em que ele seria lido cru. **O ponto
  de conferência tem de ser o primeiro leitor, não o vblank:** a queda vem na linha seguinte ao `Sprite_Unpack`, no
  mesmo quadro (`Res_RelocateOffsets`), antes de qualquer vblank ou da descompressão seguinte.
- Fluxo de tags sem alinhamento (o Flash dos menus): percorra pelo mesmo caminho do leitor do jogo e exija que cada
  bloco feche exatamente no tamanho declarado. É essa conferência que pega um passo de leitura errado, porque um
  campo medido errado desalinha tudo o que vem depois.

- **Faixa marcada como bytes precisa ser revista quando código novo lê ali (13/11/2026, BT4).** O conversor do modelo
  marcou como bytes a faixa do cabeçalho que o código do BT3 não lia (`modelo_versao`, de `+0x74` às malhas). O mod
  Tag Team do upstream passou a ler um float nessa faixa no BT4 (`retarget_height`, `src/battle/bobj_a.c`), dentro de
  um `#ifdef PORT`: no PC, que lê na ordem do PS2, nada aponta o campo. No 360 a altura saiu com os bytes trocados, e o
  agarrão em equipe levou o par ao infinito e travou a luta; custou uma sessão de console. Quando entrar código novo
  do upstream (merge, BT4), procure leituras diretas de dados do disco (`*(const f32 *)(p + N)`, `*(u32 *)`) e
  confira cada uma contra as marcas do conversor; a correção pode ser no conversor (pede imagem nova) ou na leitura
  (`PORT_BIG_ENDIAN`), nunca nas duas.

### 5.6 Ligar leitura a tipo (`tipos.py`)

A coluna que o clang grava no DWARF para um acesso é o "local da expressão": o nome do membro em
`a->b`, o operador em `*p`, o local da base em `v[i]`. O AST JSON do clang
(`-Xclang -ast-dump=json`) só escreve nos locais o que mudou desde o último, e o `.i` tem
marcadores de linha (`presumedFile`/`presumedLine`). Por isso o AST tem de ser percorrido na ordem
em que foi escrito. Caminhos: o simbolizador devolve absoluto ou relativo; normalize.

---

## 6. Aprendizados do 360 e do ambiente (os que custaram rodadas)

Os do console estão resumidos no `CLAUDE.md` (seção "Lições do 360") e detalhados em
`pesquisa/01`. Os do ambiente de trabalho:

- **WSL por SSH:**
  - aspas passam pelo `cmd` do Windows, então use `wsl.sh script` com o script na entrada;
  - processo em segundo plano morre com a sessão;
  - a sessão morre junto com o notebook suspenso ou o Windows desligado: a rodada final da etapa 6 da F4 se perdeu
    assim no quarto roteiro. Numa rodada de horas, confira antes que nenhuma das duas máquinas vai dormir, e depois de
    uma queda refaça do começo (as builds do HEAD e todos os roteiros), não a partir do meio.
- **IP por DHCP:** o Windows e o console mudam de IP entre um dia e outro. Ache o Windows pela porta 22 e o console
  pela porta 21 (`subir.py --achar`). No `~/.ssh/config`, um `HostKeyAlias` fixo deixa a chave do host presa ao
  nome, e uma troca de IP só muda o `HostName`.
- **XInput com o hiddriver:** zere o `XINPUT_STATE` antes de cada `XInputGetState`. Com a Guide aberta, o hiddriver
  devolve sucesso sem preencher o estado dos controles que ele emula (decisão 21).
- **O quadrante do anel é o índice do XInput, e o título não o escolhe:** um controle único pode estar no 2. Mapeie o
  jogador ao primeiro controle ligado (decisão 21), ou um jogo que espera o controle 1 trava no boot.
- **Ubuntu 24.04:** o `gcc-multilib` remove o cross `gcc-powerpc-linux-gnu`. A x86 de 32 bits sai
  com `clang -m32` e `libc6-dev-i386 lib32gcc-13-dev --no-install-recommends`.
- **Link na PowerPC:** o linker recusa misturar objetos com float por software e por hardware. Use
  `-mno-gnu-attribute`, que é seguro se as pontes entre os dois lados só passam inteiros.
- **`char`:** no GCC de PowerPC o `char` não tem sinal; no PS2, no x86 e no MSVC tem. Use
  `-fsigned-char`.
- **MSVC do XDK:**
  - `-TC` é C89;
  - `#pragma fenv_access(on)` só depois dos includes (antes dá C2099 no xnamath);
  - não use `-fp:fast`, porque ele dobra contas que o jogo espera ver arredondadas.
- **Memória do 360:** abaixo de 0x40000000 só há páginas de 4 KB; acima, de 64 KB. 0x70000000 é
  das pilhas. Os endereços baixos saem de baixo para cima: reserve as faixas fixas do jogo antes de
  qualquer alocação grande (D3D, pilha grande, leitura de arquivos).
- **Atômicos no 360:** as `Interlocked*` sem `Acquire`/`Release` não têm barreira (`winbase.h` do
  XDK), e `MemoryBarrier` é só `lwsync`. Barreira completa é `__sync()`; não há `__isync` no
  `ppcintrinsics.h` (o `cl` o aceitou como função implícita e virou stub no link).
- **Link do XDK:** `-DEBUG` liga o ICF junto com `-OPT:REF`, e funções iguais (umas 170 vazias)
  passam a ter o mesmo endereço; o jogo compara ponteiros de função. Use `-OPT:REF,NOICF`.
- **Nunca `_IONBF` na CRT do 360:** sem buffer, o `_flsbuf` faz `_write(fh, &ch, 1)` com `ch` int
  (`XDK/Source/crt/_flsbuf.c:189`), e no PowerPC sai o byte alto, 0. Cada caractere de `printf`,
  `fprintf` e `fputc` vira um zero; o `saida.txt` voltou duas vezes com o tamanho certo (46 bytes: o
  modo texto não viu os `\n`, que com os bytes certos dariam 48) e só zeros. Não era o FATX nem a falta
  de `fclose`, como a F2 chegou a anotar. Use buffer; `fopen(..., "wc")` faz o `fflush` ir até o disco
  (`_commit`). O fonte da CRT está em `XDK/Source/crt`: leia antes de adivinhar.
- **D3D9 do Xenos, medido no console (F3, `port/x360/src/teste_d3d`):**
  - `D3DFMT_LIN_A8B8G8R8` recebe o u32 nativo `R | G<<8 | B<<16 | A<<24` do `gs_draw.c` sem troca;
  - cor de vértice `UBYTE4N` com os bytes r, g, b, a na memória chega ao shader como (a, b, g, r):
    o tipo é `x | y<<8 | z<<16 | w<<24` sobre o u32 (`MakeUBYTE4` na documentação). Inverta com `.wzyx`
    no shader; a alternativa na declaração (`MAKED3DDECLTYPE` com outro swizzle, `d3d9types.h`) não foi
    medida;
  - `D3DRS_HALFPIXELOFFSET` ligado dá centros de pixel em .5, como GL e Vulkan (xadrez de 1 pixel nítido;
    desligado sai cinza);
  - o destino do `Resolve` tem de ser textura tiled (documentação: "4 KB-aligned and tiled"); a primeira
    versão usou `LIN_`, e o resultado veio em blocos e fora do contrato. Leia com `XGAddress2DTiledOffset`
    ou `XGUntileTextureLevel`;
  - o `fxc` do XDK roda no wine e gera o microcódigo (`xvs_3_0`) em header: shaders só no build.
  - **O microcódigo do Xenos não tem `discard`:** o `fxc` do XDK recusa com "X3500: Microcode Compiler not yet
    implemented: 'discard' statement". Use `clip(x)` (descarta com x < 0). Gradiente (`tex2D`, `ddx`) fora de desvio
    dinâmico: calcule `ddx`/`ddy` antes e amostre com `tex2Dgrad`.
  - **Vários alvos com uma EDRAM só** (F3, etapa 7, decisão 20; o desenho, ainda não medido no console): um par de superfícies na EDRAM (`Base` em tiles,
    `XGSurfaceSize`) serve a todos os alvos; cada um tem uma textura tiled com o conteúdo. Trocar de alvo é `Resolve`
    do anterior (retângulo em múltiplos de 8, `GPU_RESOLVE_ALIGNMENT`) e um retângulo desenhado com a textura do novo
    sobre a EDRAM limpa. O back buffer também mora na EDRAM (base 0): depois do present, nada do alvo sobrou lá.
  - **A profundidade de cada alvo com uma EDRAM só** (F5, etapa 7, plano/F5/07.md; o desenho, ainda não medido no
    console): `Resolve(D3DRESOLVE_DEPTHSTENCIL)` para uma textura D24S8 e a volta como **cor**, numa superfície de cor
    com a mesma `Base` da profundidade e a textura relida como A8B8G8R8 por um cabeçalho do `XGSetTextureHeader`
    (bit a bit, sem tile a mais). O exemplo do XDK que ensina é o `FastDepthRestore` (`Source/Samples/Graphics` e
    `Media/Shaders`): procure nos exemplos antes de inventar. Duas pegadinhas: dentro de cada tile de 80 pixels as
    metades de 40 colunas da profundidade e da cor estão trocadas, e por isso a superfície de cor precisa da largura
    de tiles inteiros (1040 para um alvo de 1024) e as áreas, de x em múltiplos de 80. Prove o restauro no boot com
    um padrão qualquer, resolvido antes e depois, e um controle que tem de dar diferente.
  - **Profundidade fora de 0..1 corta a primitiva inteira no D3D9 do 360.** O GS aceita z além do formato do buffer
    (os glifos do texto do cartão do BT3 vêm com `0x0FFFFFF0` num Z24: z / zmax perto de 16). O PC não via: o GL liga
    `GL_DEPTH_CLAMP` e a SDL GPU desliga o corte. No console a caixa aparecia e o texto não. Prenda o z no shader
    (`saturate`).
  - **Arte 2D com filtro linear no canto do pixel do GS sai macia:** o `gs.frag` toma a coordenada onde o GS a toma
    (o canto do pixel), que cai na borda do texel; com o filtro bilinear que o jogo pede, cada pixel vira a média de
    quatro texels. O rasterizador de referência lê o texel do pixel inteiro (`u >> 4`). Desenhada texel por pixel, a
    arte 2D é lida no ponto (`gs_d3d.hlsl`).
  - **`DrawPrimitiveUP` grande trava o console sem erro.** Ele copia os vértices para o ring buffer secundário, e um
    bloco só pode ter um quarto dele (512 KB no padrão de 2 MB; documentação do `BeginVertices`), não só "menos de
    65.535 vértices" como diz a do `DrawPrimitiveUP`. Com blocos de até 1,8 MB os menus passaram (nunca mais de 190 KB
    num quadro) e o console congelou no começo da luta, sem a Guide abrir (a causa provável; a confirmar). Divida em
    blocos de até 448 KB.
  - **Uma captura de tela pixel a pixel custa caro no console:** `XGAddress2DTiledOffset` por pixel e um `WriteFile`
    por linha levavam cerca de 260 ms por imagem, e três capturas a cada 60 quadros pareciam o jogo a 1,8 vez o tempo
    real. Destile de uma vez (`XGUntileSurface`), grave num `WriteFile` só, e meça os quadros com captura à parte.
  - **Sem xbdm não há como ler o contexto de outra thread** (com o xbdm há: ver "O xbdm no console") (`DmGetThreadContext` é do xbdm, `XcrashGetThreadContext`
    lê arquivo de queda): para achar onde uma thread parou, ela grava marcas e contadores, e outra thread os registra
    quando ela para de andar (o vigia da `main360.cpp`).
  - **Tempo de GPU por passada sem xbdm** (F5, etapa 8, `plano/F5/08.md`; ainda não medido no console): o
    `D3DPerfCounterBatch` com `D3DPERFCOUNTERINDEX_TIMESTAMP` (o do exemplo `FastDepthRestore`) só existe no
    `d3d9i.lib`, que importa funções do xbdm; o `d3d9.lib` de Release tem só o `Lock`/`Unlock`. O que existe nele:
    `InsertCallback(D3DCALLBACK_IDLE | D3DCALLBACK_CPUn)`, que a GPU executa depois de terminar o que veio antes e
    espera voltar, com o `__mftb()` na callback (uma DPC: só guardar o relógio). Fuja da CPU 4 (o padrão, a do
    áudio). Cada trecho entre marcas inclui o custo de uma marca: meça duas marcas seguidas a cada quadro e desconte.
    E o trecho pode incluir a GPU esperando a CPU (o ring buffer vai em segmentos de 64 KB): guarde também quando a
    CPU pôs cada marca para limitar essa espera.
  - Da documentação, ainda não medido no console: recurso preso no dispositivo (`SetTexture`) fica `IsBusy` até ser
    solto, e `LockRect` ou o último `Release` esperam por ele, então solte as texturas antes de ler uma de volta e só
    libere as soltas depois de `InsertFence` e `IsBusy() == FALSE`; o destino do `Resolve` não deve estar preso como
    textura; `DrawPrimitiveUP` aceita menos de 65.535 vértices por chamada; só a thread dona usa o dispositivo
    (`ReleaseThreadOwnership` numa, `AcquireThreadOwnership` na outra).
  - Um print da tela gravado pelo próprio programa (`tela.bmp`) dispensa descrição do usuário, desde que
    tenha uma referência que não dependa do que se testa (um retângulo de `Clear` com cor pura).
- **Endereço de retorno no `cl` do 360:** `_ReturnAddress()` é intrínseca do compilador PowerPC do XDK mesmo sem
  `#pragma intrinsic` e sem header (declare `void *_ReturnAddress(void);`): numa função com prólogo vira a leitura do LR
  salvo (`lwz rX,-8(r1)` depois do prólogo), numa folha vira `mflr`. Numa função cujo único chamado é de cauda (`b x`)
  o compilador não salva o LR e mesmo assim lê `-8(r1)`: lixo. Chame-a numa função que faça uma chamada comum antes
  ou depois (a guarda do `Sprite_Unpack` chama dois ganchos e o `Bpe_Decode`). No GCC, `__builtin_return_address(0)`.
- **`docker run ... | tr` com o `cl -Zi` dentro não termina:** o `cl` sobe o `mspdbsrv.exe`, que herda a saída e fica
  vivo depois do `cl`; o pipe nunca fecha. Redirecione a saída do `cl` para arquivo (como o `build_f2.sh`) e leia depois.
- **`atof` sem declaração no C89 do `cl`:** "C4013: assuming extern returning int", e no PowerPC o valor viria do
  registrador de inteiro, não do de float. O shim (`port/x360/shim/stdlib.h`) declara o que a CRT tem; procure `C4013`
  nos `.txt` da build depois de cada fonte novo.
- **`wsl.sh enviar` recusado** (commit ainda não enviado ao GitHub) não para um `enviar | tail && ...`:
  o status do pipe é o do `tail`, e o resto roda com a árvore velha do WSL. Faça push antes e confira a
  linha "WSL em <commit>".
- **Controle sintético para os menus (`BT3_PAD_PLAY`; desde a F4, etapa 4, os roteiros de controle da seção 2 o
  substituem nos testes novos):** o diálogo do cartão começa com o cursor no "não"
  (`Dialog_SetCursor(1)`), então só apertar X volta ao título a cada tentativa; e o START só abre o menu do título
  depois do logo e da animação, então uma fase de START com tempo fixo acaba cedo demais. O que passou: um ciclo único,
  START, ESQUERDA e X espaçados, repetido do boot ao fim (o START e a ESQUERDA não fazem nada onde não cabem).
  - **Chegar ao menu principal não prova que o save foi criado** (F4, etapa 3). O ciclo de 90 leituras do
    `guarda_menu.sh` parecia criar o save e não criava: o "criar o save?" do New Game (estado 0xA do McFlow) só aceita
    entrada uns 40 quadros depois de abrir, quase um ciclo depois do X que escolheu o New Game. A ESQUERDA chegava
    antes de ele aceitar, o X respondia "não", e o "seguir sem salvar?" (estado 9) recebia a ESQUERDA e o X a tempo:
    menu principal, cartão vazio. Com um ciclo de 120 (ESQUERDA em 90, X em 110; também 150 e 180) o save sai. Confira
    pelos arquivos do cartão e pela sequência de estados do McFlow (`dprintf McFlow_Update` com `gMcFlow->state`), não
    pela tela a que se chega.
- **Roteiros de controle (F4, etapa 4), o que custou rodadas:**
  - **O modo muda na escolha, não na tela nova.** O `gProgress->mode` passa a 38 no X do menu principal, ainda com o
    menu na tela (o fade de saída e o `DuelMenu_Init` vêm depois): a espera "`tela 38`" se cumpre uns 40 quadros antes
    de a tela aceitar entrada. Depois de cada `espera tela`, uma folga (`quadros 120` a `150`) ou um `aperta ... ate`.
  - **O desbloqueio tem de vir antes do `MainMenu_Init`:** a lista de itens do menu principal se monta no Init (o
    Shenlong só entra com as sete esferas), então desbloquear já no menu muda o anel só na visita seguinte. O
    `boot.txt` desbloqueia quando o fluxo do cartão do New Game volta a 0, enquanto o título sai.
  - **Com tudo desbloqueado, o `Save_UnlockAll` esvazia a lista de registros**, e telas que dependem dela (o retrato
    da lista do Data Center) recusam o X: nem todo `Sprite_Unpack` se alcança só com o desbloqueio.
  - **A tela de replay caía nas builds sem janela** (SIGFPE no `ReplayMenu_Draw`, `menu_za_d.c:409`,
    `num / (s32)pow(10.0, i)`, divisão por zero): o `pow` de double não passa pelo `port_libm.h` (só o `powf` passa),
    e o código do jogo, em float por software, chama o da libm, de float em hardware. Provado na 9c-2: na x86 a libm
    devolve 10 no `st0` e o jogo lê `edx:eax` = 0x3800 (o `(s32)` dá 0); na PowerPC o jogo passa os argumentos em
    r3..r6 e a libm lê f1 e f2 (lá a `divw` por zero não cai: os dígitos sairiam errados em silêncio). O contorno é
    só do teste: o `headless.py` liga uma cópia do `menu_za_d.o` com o `pow` renomeado (`objcopy --redefine-sym`) para
    uma ponte de inteiros (`port/x360/headless/ponte_pow.c`). Um `--wrap=pow` não serve: o som do GS também chama
    `pow`, com float em hardware, e iria para a ponte com a convenção errada (confira com `nm -A obj/*.o` quem chama
    um nome antes de desviá-lo). O 360 compila tudo com float em hardware e não usa a ponte. A janela do PC do
    upstream, que compila o jogo do mesmo jeito, deve ter o mesmo defeito (não conferido).
  - **Duas chamadas iguais do fonte viram uma no binário.** O clang juntou os dois `Sprite_Unpack` do pacote do
    `CharSel_Init` (o do treino e o do duelo, menu_c_e.c:400 e :409 desde os ganchos da etapa 5b) num só endereço: o endereço de retorno não diz
    qual foi, e o `roteiros.py` decide pelo modo (45 é o treino). Na PPC cada uma tem o seu gancho e não se juntam.
  - **Um `roteiros.sh` por vez no WSL.** O `rastreio.py mapa` guarda o rastreio inteiro na memória (uns 5 GB com os
    13 milhões de posições da Ultimate Battle); dois ciclos ao mesmo tempo esgotaram os 8 GB do WSL, o SSH parou de
    responder por meia hora e o mapa de um roteiro morreu (`Killed`), o que o `confere` acusou como 10 diferenças. O
    ciclo agora para o roteiro com "FALHA: rastreio.py mapa" em vez de comparar com um mapa que não existe. E mesmo
    sozinho o da Ultimate Battle não cabia (6,8 milhões de posições só no 00451). Tirar as posições lidas só como
    byte longe de números não adiantou (sobraram 93%); o que resolve é que o `rastreio.py` decide cada posição só com
    as do mesmo arquivo: `roteiros.py partes` corta o rastreio em partes de até 4 milhões de posições, cada arquivo
    inteiro numa só, e os mapas das partes, juntos e ordenados, são o mapa inteiro (conferido no Duelo, cortado em
    partes de 1 milhão: `mapa.tsv` e conflitos idênticos).
    Com as quatro vagas (11/11), três roteiros repartidos chegaram juntos ao mapa (uns 7 milhões de posições cada) e o
    OOM do WSL matou o serviço inteiro, os quatro grupos, aos sete minutos. Desde então o `roteiros.sh` passa só o
    `rastreio.py mapa` por uma trava (`flock` em `$TMPDIR/bt3-rastreio-mapa.lock`): o resto do roteiro roda em
    paralelo e o mapa, um por vez. E o serviço que reparte sai com `-p OOMPolicy=continue`, para uma morte por memória
    reprovar um grupo e não derrubar os outros.
  - **Ler a estrutura do jogo fora do jogo pede os tipos do jogo.** O `confere som` lê `gSaveData->soundMode` pelo
    `include/sys/save.h`, e o `roteiro.c` compilado só com `-Iinclude` pegou o `s64` do `types.h` (um `long`, 4 bytes
    na x86 de 32 bits): o `SaveData` saiu com 16.368 bytes e o campo em 0x1694, lendo outra opção (o roteiro acusou
    "som 0, esperado 1" logo no primeiro passo). Os fontes do jogo compilam com `-include port_compat.h` (`s64` de 64
    bits); o `roteiro.c` agora também, nas três builds, e um `typedef` com tamanho negativo para a build se o campo
    sair de 0x16A4. O gdb também não ajuda aqui: `gSaveData` sai "unknown type" (leia por `*(int*)(*(char**)&gSaveData
    + 0x16A4)`).
  - **gdb: dois `break` no mesmo endereço, cada um com `commands ... continue`,** só rodam os comandos do primeiro (o
    `continue` dele retoma antes do segundo). Junte num só, com `if` dentro.
  - **A PPC com o mapa passa adiante nos menus sem conversor** (para conferir o "sem conversor" pela guarda, que só
    anota com `BT3_GUARDA=anota`), mas o conteúdo de um arquivo que já tem conversor (o menu principal, seção 2 do
    00449, que tem `menu_pacote`) não recebia o mapa: o `inverter.c` deixava o descomprimido desses arquivos para o
    gancho do chamador, que não existe. O `MPACK_AT` do `MainMenu_Init` leu a tabela crua e o ponteiro errado caiu no
    `Res_RelocateOffsets`, antes de a guarda acusar. Agora, com `anota`, o conteúdo de seção sem formato na tabela
    única (`Conv_FormatoSecao`, a mesma escolha do `conv_tool`) recebe o mapa na saída da descompressão. Mesmo assim a
    PPC para logo adiante, no `Flash_Create` do menu principal: o Flash copia registros de 8 bytes (`Flash_GetRecord`,
    `memcpy`) sobre campos de 4, e o mapa não inverte posição lida com duas larguras (três conflitos "[4, 8]" só nesse
    conteúdo). O mapa por posição não passa pelos menus; quem passa é o conversor do Flash (`menus.md` 7). A PPC com o
    mapa confere o rastro e a guarda só até o primeiro menu sem conversor.
  - **Os verificadores do ciclo só falavam, não decidiam** (revisão da etapa 4). O `roteiros.sh` imprimia
    "DIFERENTES" e seguia, e a saída dele era a da soma; o `roteiros.py confere` contava a linha de erro do
    `conv_tool` ("NOME: mensagem; cobertura ...") como convertido, não lia o "contra o mapa" e pulava o "sem
    conversor" de arquivo fora das faixas de menu (assim passaram despercebidos três da História, 00510, 00560 e
    00710, hoje na tabela `CONHECIDOS` com os dois do Shenlong). Agora cada conferência que falha entra numa lista e
    o script sai com 1. Cuidado com o `set -o pipefail` ao filtrar a saída de um comparador: `compara | grep -q`
    falha quando o compara sai com 1 mesmo que o grep ache o que procura (o "DIFERENTES" de um começo de rastro, o
    caso certo da PPC); guarde a saída numa variável e procure nela.
- **Roteiros na etapa 5a da F4, o que custou rodadas:**
  - **A PPC com o mapa (`PPC=1`) agora gasta o `TP` inteiro.** Com o menu principal convertido ela passa dele, a guarda
    anota a tela seguinte (`DuelMenu_Init`, `Train_Init`) e o jogo trava no Flash dessa tela, que o mapa por posição
    não inverte: uma hora por roteiro sem resultado novo (quatro horas na rodada do essencial). O critério é a PPC
    sem mapa (`SEMMAPA=1`), que para na guarda em minutos.
  - **`REUSA=x86` reaproveita a x86 que estiver guardada, mesmo de uma versão anterior do roteiro.** Nas Opções, a
    referência tinha sido regravada depois do `confere som` e as saídas guardadas eram de antes: a conferência contra
    a referência acusou. Depois de mudar um roteiro, rodada inteira. E a pasta do roteiro não se apaga com `REUSA=x86`:
    o cartão da PPC da rodada anterior ficava lá, o boot carregou o save, o menu abriu com o cursor em outro item e o
    roteiro foi parar na História (a PPC sem mapa caiu lá; o `semmapa` acusou "parou sem nome"). O `roteiros.sh` agora
    apaga o cartão de cada rodada da PPC antes de rodá-la.
  - **Não use `wsl.sh enviar` com um `roteiros.sh` rodando no WSL.** O `enviar` faz `reset --hard` e regrava os
    arquivos, e o bash lê o script aos poucos enquanto roda. Para testar um conversor no meio de uma rodada, mande só
    `port/x360/conv` por tar para uma pasta à parte (`~/t5a/src`) e compile a `conv_tool` de lá.
  - **O `BT3_DATA` da PPC sem mapa nunca vai para a x86** (F4, etapa 8). A pasta dele tem os arquivos convertidos para
    o big-endian em `mods`, e a x86 os lê como little-endian: caiu no boot (SIGSEGV) e pareceu efeito do save que se
    testava. A x86 roda sem `BT3_DATA` (o `gamedata` original); os scripts passam a variável só à PPC.
  - **Um save que muda o menu muda o roteiro.** Os roteiros contam apertos a partir do cursor padrão; com o save de
    PC lido trocado (etapa 8), os desbloqueios trocados deram outro anel no menu principal, o CIMA 2 das Opções foi à
    Referência (tela 60) e a PPC parou na guarda de lá. Num roteiro que carrega um save, confira a tela a que se
    chegou (`aperta X ate tela 62 max 300`) e o estado do save (`confere som`) antes de navegar.
- **Roteiros na etapa 5b da F4 (a memória no passo `fim`), o que custou rodadas:**
  - **Código do port no rastreio espalha origem.** As letras dos nomes de estágio (`port/src/gs/namefont.c`, só do PC)
    copiam os pixels e a paleta das folhas do CharSel em blocos de 4 bytes: o rastreio via 495 mil "leituras de número"
    sobre bytes de imagem, e a origem delas ia junto para a pilha, onde o `FlashDraw_TransformQuad` lia um `FlashQuad`
    local que o rastreio dava como "do arquivo". Tirar as posições lidas só pelo namefont do mapa não bastou (sobrou a
    da pilha, lida por função do jogo). O que resolve é compilar o namefont sem a instrumentação na x86r
    (`SEM_RASTREIO` do `headless.py`, como o checksum de estado). Antes de discutir com o mapa, veja quem leu
    (`addr2line` nos endereços da coluna 6 do `rastreio.tsv`) e se o endereço lido é mesmo o buffer (`gdb`: o `q` do
    TransformQuad estava em 0xffffd3xx, a pilha).
  - **Bloco do heap se acha pelo conteúdo, não pelo tamanho.** Na luta há 21 rostos do mesmo tamanho, dezenas de
    animações de tamanhos iguais, e o arquivo do lutador mora num buffer fixo (0xCE000) maior que ele: pelo tamanho, o
    `memdiff` marcava animação errada e acusava "fora do formato". O `conv_tool --marcas` grava o `.orig` ao lado, e o
    bloco é o que tem metade ou mais dos trechos de 64 bytes iguais. Só os trechos não nulos contam: um retrato cheio de
    enchimento "casava" com oito blocos zerados.
  - **Bloco livre e enchimento não se comparam.** Nas Opções, 6.810 palavras "diferentes" eram resto num bloco livre de
    19 MB; na luta, o enchimento de alinhamento entre o cabeçalho e os dados (alinhamento de 0x40) e o
    `HeapBlock.unk1C`, que o alocador nunca grava. Um jogo que lesse isso se separaria da x86 no rastro ou na luta.
  - **A memória do fim acha visão com outra largura que nenhum roteiro lia.** `McCardIconSys.titleBreak`: o
    `McFlowReq` (include/sys/mcflow_a.h) guarda um s32 e o `McCardFile` (include/battle/stgm_a_b.h) lê u16 no mesmo
    lugar; no big-endian vinha 0 (corrigido com `PS2_LOW` em `PORT_BIG_ENDIAN`). E a folha do rosto do lutador
    (entrada 1 do file[0]) é lida pela HUD como `HudCTex`, cujo +0x28 é o s32 `mark` que ela grava a cada quadro: o
    conversor a trata agora como as folhas da HUD.
  - **"Diferente" que não é ordem de bytes, cada um com o porquê** (`roteiros.py`, `DIFERENTES_CONHECIDAS`): a soma do
    save, ponteiros do host e da pilha, caminhos do host (`BT3_DATA` e `BT3_SAVES` diferentes nas duas rodadas), a
    metade alta de um count u32 sob um s16 numa união do som, os campos não iniciados do pacote de sprite copiados da
    pilha para os pacotes da GPU (`GfxPostSpritePkt`: `uv0.pad`, `uv1.pad`, `nop`, que o GS ignora), floats da libm
    do host (`cosf`/`sinf` no `EftGlow_BuildTables`, umas unidades na última casa). Cada um conferido no gdb
    (watchpoint de hardware a partir de um vblank, `bt`) antes de entrar na lista.
  - **`wsl.sh enviar` levava só o que não estava no índice.** Ele listava as alterações por `git ls-files -m`, que
    compara a árvore com o índice: com os arquivos de um commit já no `git add`, o WSL rodou as ferramentas velhas e o
    `roteiros.sh` acusou falhas que a versão nova não tinha. Agora a lista é contra o HEAD (`git diff --name-only
    HEAD`). Confira a contagem "(N alterados)" da linha "WSL em" antes de rodar.
  - **gdb: `dprintf` numa função inline** dá "value has been optimized out" (o `Snd_RpcCall` tem 35 cópias). Pare na
    função de baixo que não é inline (`break *sceSifCallRpc`) e leia os argumentos pela pilha (`*(int*)($esp+8)`).
  - **Dado que o jogo grava não é dado do disco, mesmo que a camada do port o leia junto com o disco.** A camada de som
    (`port/src/gs/snd_se.c`, `sceSifCallRpc` caso 0xD) lia a fila de comandos com `le32`/`le16`, como os bancos do
    disco, mas a fila (`SndQueue`: contagem u32, handle u16, pitch s32) o jogo grava em números nativos
    (`Snd_RpcFlush`). No big-endian a contagem viraria 0x0N000000 (o laço repetiria comandos velhos), o handle trocado
    impediria o STOP e um pitch trocado travaria o `mix()`. Agora a fila se lê na ordem nativa em `PORT_BIG_ENDIAN`
    (`queue32`/`queue16`); os bancos continuam little-endian. Sem fluxo de áudio o laço não roda, então a prova foi a
    fila lida, registrada numa build de teste da PPC (não guardada) e comparada com a da x86 pelo gdb no roteiro do
    Duelo: 33 filas e 34 comandos iguais (contagem e handle; o pitch foi 0 em todos). Em cada leitura de número de uma
    camada do port, pergunte quem gravou: o disco ou o jogo.
- **Revisão da etapa 5 da F4, o que custou rodadas:**
  - **Memória da conversão em jogo: um bit por byte, reservado uma vez.** O mapa de cobertura do conversor (um byte
    por byte do conteúdo, com a largura) era alocado a cada tela: 7 MB contíguos a cada entrada na seleção, depois de
    uma luta, no console onde a F3 viu a luta esgotar a memória. O jogo só precisa de "já convertido"
    (`Conv_FormatoBits`, mapa de bits); `conv_jogo.c` o reserva na primeira conversão (o `BootCard_Init`, no boot) para
    `CONV_JOGO_MAX` (8 MB de conteúdo, 1 MB de mapa; 9 MB e 1,125 MB desde a etapa 9b, pelo tabuleiro do Sim Dragon), e falha com nome se não houver memória ou se um conteúdo passar
    disso. O `conv_tool` converte cada conteúdo de jogo dos dois jeitos e exige os mesmos bytes, o mesmo resultado e a
    mesma cobertura; o `--disco` diz o maior conteúdo e falha acima da reserva. Uma linha de erro do `conv_tool` vem
    antes ou depois da de cobertura do mesmo nome: o `roteiros.py` guarda o erro (antes ficava com a última linha).
  - **A memória do fim de um roteiro não confere o que já foi liberado.** Na 5b a memória se comparava só no último
    vblank antes do `fim`: nos roteiros de luta, os pacotes de menu, os retratos, os estágios e as páginas já tinham sido
    liberados, e nenhuma conversão nova estava viva (a coluna repetia a prova da F3). Agora o `roteiros.sh` compara
    também no último vblank de cada tela de menu do essencial que o roteiro visita (38, 39, 40, 44, 45, 62:
    `roteiros.py vblanks_mem` e `TELAS_MEM`), uma rodada a mais da PPC e da x86 por tela, e a tela exige os conteúdos
    dela vivos e conformes pelas marcas (`memoria --tela N`): "sem bloco" não prova a conversão. Antes de dizer o que
    uma comparação de memória prova, liste o que estava vivo no quadro comparado.
  - **Classe por palavra que pode ser erro não pode passar calada: compare pelo tipo.** O critério da memória só
    julgava "diferente"; `igual-sem-inverter`, `2xu16`, `u64` e `float-proximo` (milhares por roteiro, fora dos blocos
    com marcas) passavam, e um u32 do disco sem troca cai justamente em `igual-sem-inverter`. Um memdiff forjado com
    90.000 delas dava "memória igual". O que resolveu foi tipar quase tudo:
    - as globais (`campos.py --globais`): as do port pelo DWARF; as do jogo, definidas nos `.s` sem DWARF, pelo mapa
      do `elftipos.py` (tabelas do executável) e, no `.bss`, pelo tipo da declaração `extern` dos `.h` e `.c`; o
      `.long Símbolo` é sempre ponteiro, e o que o port não alcança (nenhum objeto C o referencia) fica de fora;
    - os blocos do heap (`campos.py --donos ... --tipos`, no vblank do dump): o tipo que a alocação pede
      (`Heap_Alloc(sizeof(T) [* n])`) ou o tipo apontado por quem recebe o bloco (`gCharSel = Heap_Alloc(0x3A4C)`,
      pela declaração da global, com `[i]` e `->campo`); com soma no tamanho (o `Ot_Init`) o bloco não é um vetor de T;
    - o `memdiff.py --tipos --donos` compara campo a campo: número invertido, byte igual, ponteiro invertido ou do port,
      u64 também como dois u32 de pacote (decisão 19); vetor de bytes e campo `unk*`/`pad*` da decomp são opacos:
      qualquer leitura de uma largura só (u32, bytes, dois u16, u8+u8+u16, u64, ponteiro), menos "diferente";
    - o que sobra sem tipo (buffers de arquivo, os pacotes da GPU, a arena do BtlPool) só passa numa lista com o porquê
      e um teto (`CLASSES_CONHECIDAS`), e a soma das classes nas regiões listadas tem de ser a do total;
    - `float-proximo` nunca com um valor na faixa do heap (um ponteiro deslocado tem o mesmo expoente).
    Armadilhas no caminho: o cache de tipos do gdb pela string juntava duas uniões anônimas diferentes ("union
    {...}"); um vetor de u8 da decomp guarda o pacote da GPU montado em palavras (`GfxPostClut.packet`, com a CLUT em
    bytes no meio); os pools do motor de scripts (`Gsc_Init`) não zeram os elementos livres, e o resto da memória fica
    neles, igual nas duas builds. Um trecho tipado só junta bytes contíguos, e o deslocamento num bloco do heap conta do
    começo dos dados (`dados +0x..` na linha da região), para cada campo listado se ver.
  - **Aceitar uma região inteira é aceitar o erro que cair nela.** Os dois buffers de pacotes da GPU eram aceitos pelo
    índice do bloco (heap#24 e #25) com qualquer número de palavras diferentes em qualquer lugar: um forjado com 5.000
    passava, e se uma alocação do boot mudasse o índice seria outro bloco. Agora a região é a de 0x100000 bytes pedidos,
    e só passam trechos com a forma dos campos não iniciados do `GfxPostSpritePkt` (uv0.pad, uv1.pad, nop: começo em 12
    ou 8 mod 16, com 4, 8, 0x14 ou 0x24 bytes), com teto de trechos e de palavras.
  - **Global do port com caminho e números: aceite só o caminho.** `gPortAdxView` ({stat, paused, left, vol, pan,
    path}) e `sMc` ({open, mode, pos, path}) eram aceitas inteiras porque o caminho do host difere nas duas rodadas;
    uma diferença em `left` ou `pos` passaria. Agora só o `path` de cada elemento (`campo(passo, início, tamanho)` na
    `DIFERENTES_CONHECIDAS`).
  - **Conteúdo que só aparece de passagem pede um quadro próprio.** Os retratos dos marcadores (aleatório 921 e
    personagem salvo 923) só ficam vivos enquanto o cursor está na célula; o roteiro do Duelo passa por elas (CIMA do
    canto dá a volta para a célula 0xA3; ESQUERDA na penúltima linha dá a volta para a 0xA1), espera o retrato carregar
    e marca `marca memoria 00923`, e o `roteiros.sh` compara a memória ali. O travado (922) não aparece com tudo
    desbloqueado. A grade e a célula sob o cursor se acham no gdb (`gCharSel->cells[0][i].id`, `side[0]->chara`).
  - **Só compare builds do mesmo commit, e o ciclo tem de recusar as outras.** A tabela final da 5b saiu de uma x86 de
    um estado e de uma PPC e uma x86r de outro, que não estava em commit nenhum (a revisão recalculou o carimbo). O guia
    já dizia "só compare builds do mesmo carimbo", mas o `roteiros.sh` só imprimia os carimbos. Agora ele sai com 1
    antes de rodar se x86, x86r e ppc não forem do commit de agora sem diferença (`diff:da39a3ee5e`) ou se a árvore
    tiver alteração; `DESENVOLVIMENTO=1` deixa rodar e o fim diz "NÃO VALE COMO CRITÉRIO". Regra que não se confere
    na ferramenta não vale.
  - **O verificador de origem tem de ser testado com a origem que o ciclo real produz.** Na conferência final da
    etapa 5 da F5 o `roteiros.py f5` e o `passos.py` recusaram os próprios logs do commit certo (8 falhas, uma rodada
    de duas horas): a build veio pelo `wsl.sh enviar`, que carimba "COMMIT diff:HASH (0 alterados, 0 apagados)", e os
    dois comparavam a linha inteira com "COMMIT diff:HASH". O `roteiros.sh` cortava o `CARIMBO` nos dois primeiros
    campos e passava, e as rodadas que deram "tudo certo" antes saíram de builds carimbadas pelo git, sem o sufixo
    (o clone do agente do WSL, sem `enviar`). Agora os dois comparam commit e hash e
    aceitam o sufixo só com zero e zero, vistos recusando outro commit, outro hash, sufixo com alterações e sufixo
    estragado, sobre cópias dos logs da rodada (`REUSA=1` refaz as conferências sem emulador).
  - **Byte de uma palavra de pacote não é o primeiro byte da memória no big-endian.** As letras dos nomes
    (`port/src/gs/namefont.c`) conferiam o endereço do registrador do GS em `pix[0x38]`; o pacote de imagem vem
    convertido em palavras u32 (o registrador de 64 bits como duas, a baixa primeiro), então no big-endian o byte é o
    menos significativo da palavra (`PKT_LOW8`), e a PPC caía para texto simples sem aviso. O teste é o próprio
    `BT3_NAMEFONT_TEST`: sem a correção a PPC não diz nada; com ela corta as 36 e as 24 legendas como a x86. As
    imagens de teste ainda diferem em uns 3% dos bytes (causa não achada; só vale para estágio ou música de fora do
    disco, que o 360 não tem: `plano/F4/05.md`).
- **Coleta conjunta de memórias e imagens (28/10/2026).** Com `SEMMAPA=1`, `RAPIDO=1` é o padrão:
  a PPC normal coleta a memória final, todas as telas e as imagens numa passagem; a x86 de memória faz o mesmo.
  `BT3_MEMORIAS` lista os vblanks e destinos, e o gancho de teste grava dump, páginas e subalocações sem sair.
  Continuam as janelas de pintura, as comparações de tipos e donos e os mesmos arquivos para os verificadores.
  `RAPIDO=0` conserva o modo separado; `MEM=menu` conserva o fluxo da guarda. O gravador fica separado para provar
  que abri-lo não muda o jogo. Em `historia_novo`, os arquivos da rodada da F6 de 28/10 delimitam 4968 s no total,
  4265 s de PPC, sendo 1880 s nas imagens e 1851 s nas passagens PPC que a coleta pode retirar. O custo acrescido
  de calcular hashes com as imagens precisa entrar na medida do ganho. O inventário, o protocolo de equivalência,
  a integração da `.text` dos conferentes F5/F6 e os caminhos das medidas estão em
  [medicoes/roteiros-rapido.md](medicoes/roteiros-rapido.md). Cada execução grava sua duração em `tempos.tsv`.
  Na comparação entre modos, os caminhos absolutos são normalizados para o mesmo arquivo lógico e os dois
  ponteiros temporários `gColWalkBox`/`gColWalkCtx` usam a dispensa já existente. A primeira equivalência das Opções
  mostrou também endereços malloc de `sMapa` e do IOP de `SndMgr`, e restos livres/enchimento do heap.
  O comparador preserva NULL contra não NULL e aplica as mesmas exclusões de `memdiff --so-em-uso`;
  dados vivos, cabeçalhos e rodapés continuam byte a byte. Controles nas duas ordens de bytes provam os limites.
  Cada arquivo de páginas é recalculado sobre o dump original pela libxxhash, antes de normalizar os caminhos.
  `REUSA=1` continua julgando todas as memórias e imagens; uma cópia estragada precisa falhar também neste modo.
  Na rodada final, Opções passou de 998,93 para 829,74 s (16,9%) e Duelo de 1676,15 para 1294,51 s (22,8%),
  com 79 e 93 arquivos/provas equivalentes. A projeção dos roteiros da F6 é 13,71 para 9,79 h; da F5, 13,39 para
  9,46 h, sem contar os testes fixos. As faixas e os limites da extrapolação estão no inventário.
  Para controles com `SOM=1 REUSA=1`, colete e confira com `GUARDA_SOM=1`: os PCM são apagados por padrão,
  e a primeira restauração da cópia reprovou por falta deles. O mesmo vale para `REUSA=x86` com `SOM=1 SEMMAPA=1`
  (o `grav_x.bin` da x86a não se refaz, e o mixer só falhava depois da hora da PPC, nos cinco controles do BT4 de
  11/11): o `roteiros.sh` agora recusa de saída quando falta a gravação. Para controles específicos de memória e imagem,
  retire `SOM` do ambiente e preserve o julgamento de áudio da rodada completa. Exija também a cópia restaurada
  com `tudo certo`. Uma mudança só de documentação não pede repetir o jogo: recompilar e comparar o código
  com a rodada aprovada conserva essa prova sem ocupar o emulador.
- **Imagens das telas na etapa 6 da F4, o que custou rodadas:**
  - **O rasterizador pintando todo quadro leva umas três horas por roteiro na PPC** (no qemu, uns 30 quadros por
    minuto nos menus; a x86, 7 minutos). O que custa é pintar: com o GS ligado e nada pintado (`BT3_GS_FROM` alto) a
    PPC faz o roteiro do Duelo em uns 7 minutos (20 com o microcódigo da VU1 cru, abaixo), e a x86 em 15 segundos. As imagens só pintam uma janela de quadros
    antes de cada uma (`headless/imagens.c`). Conferido na x86: com janela de 8, de 2 e de 0 quadros as 9 imagens do
    Duelo saíram idênticas às da rodada pintando tudo, porque cada quadro começa limpando o buffer que vai desenhar
    (`sceGsSwapDBuff`) e as texturas chegam por carga, que o GS processa sempre.
  - **Sem mexer no código do upstream**, o gancho é um `--wrap` do linker no `Port_GsVif1Chain` e no
    `Port_GsGifChannel` (chamados de `plat_gs.c` e `gs_sony.c`, outros objetos) e as funções que o `gs_core.c` já
    exporta (`Gs_VramRead`, `gGs`, `gGsFrame`, `gGsMainFbp`). A `.text` da x86 muda (é o programa de teste com um
    arquivo a mais e duas chamadas por outro caminho); a prova de que o jogo e o port não mudaram passa a ser os
    objetos: os 318 `.o` de `src/`, `port/src` e do GS idênticos byte a byte aos da build anterior.
  - **O último quadro antes da troca de tela é preto:** o modo do gerenciador muda depois do fade de saída (no
    `DuelMenu` e no `CharSel`; no menu principal muda no X, antes do fade). A imagem "de saída" é a de 100 quadros antes
    da troca, e o `compara_imagens` recusa imagem de uma cor só (idênticas, mas não provam nada).
  - **Âncora no rastro, não no vblank:** a imagem é N quadros do roteiro depois de uma linha do rastro, decidida dentro
    do programa, nas duas builds. Para uma imagem no meio de uma tela, uma `marca` no roteiro (instantânea: não muda
    quadro nenhum, só acrescenta a linha ao rastro, e a referência se regrava com `REF=1`); as páginas do Treino
    ganharam `marca pagina 1..6`.
  - **Uma marca imediatamente antes de `fim` não chega à captura.** Na 9c-3, as nove imagens presentes do Torneio
    eram idênticas, mas a décima (`marca chave atualizada`) faltava nas duas builds, e o `compara_imagens` recusou
    a rodada. `Roteiro_Pad` chama `quadro()` antes de `Imagens_Quadro`; `P_MARCA` continua na mesma leitura até
    `P_FIM`, que faz `exit(0)`. Não há quadro nem envio ao GS para gravar a imagem armada pela marca. Ponha uma
    espera depois da última marca (o Torneio usa `quadros 2`), antes de `fim`, e regrave a referência com `REF=1`.
  - **A imagem da luta achou o microcódigo da VU1 cru.** Os pacotes da VU1 das tabelas do executável
    (`vu1_micro.data`) eram `u8[]` no C, e o mapa das tabelas os deixava como vieram: a VU1 da PPC rodava instruções
    inexistentes ("unimplemented lower instruction", programas sem fim), a rodada levava 20 minutos em vez de 7 e a
    imagem da luta saía com 229 mil pixels diferentes. Tipados como fluxo VIF (`FLUXOS_VIF` do `elftipos.py`), sobram
    17.673 pixels (desvio até 7), todos de 26 primitivas com os quatro bytes da cor invertidos: os `u8 rgba[4]` dos
    efeitos da luta (`formatos/gpu.md` seção 6, F5). Por isso a luta fica fora do critério (`IMG=luta` a inclui).
  - **Uma explicação de memória que diz "como o GS lê" tem de ser vista na imagem.** A etapa 5 aceitou as palavras
    `igual-sem-inverter` dos pacotes da GPU como "cores RGBA byte a byte, o 3c3c3cNN do fade, como o GS as lê". A
    imagem da luta mostrou que eram justamente as cores invertidas dos efeitos (o dump dá `rgba 3c3c3c16` na x86 e
    `163c3c3c` na PPC): erro de conversão da F5, não cor certa. A aceitação ficou só no fim da luta (`SO_NA_LUTA` do
    `roteiros.py`); numa tela de menu, uma palavra dessas é diferença.
  - **Duas imagens no mesmo quadro do roteiro** (a `marca carregado` e o `ok som 1` das Opções saem na mesma leitura do
    controle): a primeira versão do `imagens.c` guardava uma só e a outra faltava nas duas builds; agora cada imagem
    tem a sua marca de pendente.
  - **Imagens idênticas não provam que o momento é o certo.** A primeira versão casava a âncora "tela 4" também com o
    "ok tela 4" da espera do roteiro; a "segunda visita ao menu principal" das Opções saiu da primeira, nas duas builds
    igual, e a comparação passou. A âncora agora é o texto inteiro da linha antes do " vblank " (sem o
    "roteiro: arquivo:linha "), o mesmo que o `roteiros.py imagens` conta, e o `compara_imagens` confere o quadro de
    cada imagem contra o rastro de referência.
  - **Para achar a causa de uma imagem diferente, compare as primitivas, não os pixels:** `BT3_GS_DUMP` com o quadro
    do GS da imagem (o "gs G" da linha `imagem:`) mais o `BT3_GS_FROM`, nas duas builds, e o `diff` das linhas
    `prim`/`tex` (no WSL; só as contagens voltam). Cuidado: a "clut" que o dump imprime para textura de 32 bits é a
    memória em `cbp` 0, o próprio buffer do quadro; diferente ali é consequência, não causa.
- **A etapa 9a da F4 (a História e a vitória dada nos roteiros), o que custou rodadas:**
  - **Dar o resultado da luta direto não é o caminho do jogo.** A primeira versão do `termina luta` chamava o
    `BtlFacade_SetResult(1)` (vencedor lado 0, KO), o que o roteiro de evento da História grava pelo comando 9: a x86
    caiu no `BtlSeqWinTalk_Enter` (btl_seq.c:1023), que na História (modo 1) lê o evento de roteiro em andamento, e fora
    de um evento ele é NULL. No modo 1 o KO não se confere sozinho: quem termina a luta é um evento do roteiro do
    episódio, disparado pelo KO. O passo agora derruba o adversário pelo dano do jogo (`BtlMember_Damage`, sem
    `BTL_DMG_NO_KILL`; o `BtlFacade_AddHp` dos roteiros do jogo leva `NO_KILL` e deixa 1 de vida), e o jogo faz o resto.
  - **Evento de luta levantado na leitura do controle se perde.** O `Pad_Update` (onde o `Port_PadRead` do roteiro
    roda) vem antes do `Battle_UpdateWork`, que gira os eventos ("agora" vira "anterior"), e o roteiro de evento
    (`BtlScript_Update`, no começo do quadro seguinte) só dispara com evento novo: o KO dado ali nunca disparou nada, e o
    passo esgotou os 6000 quadros com o adversário caído. O golpe sai depois do giro e antes do `Battle_Update`, onde o
    jogo dá os seus: `--wrap` no `BtlChars_SampleInput` (`headless.py`, `roteiro.c`; no 360, que não tem `--wrap`,
    a chamada renomeada só no `battle.c` pelo `c89.py`: **um `--wrap` de uma chamada que vem de outro objeto vira, no
    link da Microsoft, um `-D` só nesse objeto**, sem tocar no código). Antes de mexer no estado do jogo
    de fora, veja em que ponto do quadro o seu código roda e quem consome o que você muda (aqui, a ordem do
    `Battle_Loop`, battle.c).
  - **Palavra lida com duas larguras no próprio arquivo:** o roteiro de evento (GSCF, `gsc.c`) lê cada palavra como u32
    (o tipo, o índice do operando) e também os bytes e a metade alta dela (a contagem, a letra da opção, o id do
    comando). Nenhuma ordem no arquivo serve às duas; o conversor troca a palavra como u32 e o código lê os campos por
    deslocamento em `PORT_BIG_ENDIAN` (`GSC_BYTE1`... em `include/sys/gsc.h`, um `#ifdef` com a linha original no
    `#else` em cada um dos 24 lugares, 23 em `gsc.c` e 1 em `btl_script.c`). O rastreio já dizia: 1.779 posições do 00510 nos conflitos.
  - **Gancho em `src/` muda o `.o` da x86 mesmo dentro do `#ifdef`:** as linhas se deslocam, e a informação de
    depuração (DWARF, `-g`) muda com elas. A prova de que o código não mudou é o objeto sem ela
    (`objcopy --strip-debug` nos dois e `cmp`): na 9a, 321 de 322 iguais, só o `roteiro.c` diferente.
  - **Valor s32 lido pela metade baixa sai "com outra largura" no `--mapa`** (o rastreio viu 2 bytes, o conversor trocou
    4), e está certo **só se todo leitor estreito daquela posição lê a metade certa no big-endian** (`PS2_LOW` ou uma
    struct permutada); confira os leitores, não a posição. Num arquivo de constantes deduplicadas (o GSDT do roteiro
    de evento) a mesma posição serve a vários comandos, e um leitor novo sem a correção passaria. O `conv_tool` não tem
    classe para isso; o `roteiros.py larguras` aceita a posição só se ela estiver em `LARGURA_CONHECIDA`, uma a uma, com
    o porquê e as funções que a leem, e falha se o rastreio da rodada (os pcs do `rastreio.tsv`, pelo programa da x86r)
    mostrar outra função, ou a lista de pcs cheia. A primeira versão dava o porquê errado (dizia `SetStatus`; eram
    operandos do `SetMember`), e nada o conferia: o revisor achou pela análise do GSDT.
- **Extração de `.text` com o executável em uso (9c-1):** `objcopy --dump-section` sem arquivo de saída distinto
  também reescreve a entrada. Use uma cópia ou dê um arquivo de saída separado. Na primeira rodada de imagens da
  9c-1 houve SIGBUS interno do qemu depois dessa extração sobre o executável em uso; a repetição com a extração
  corrigida passou inteira. A prova dos objetos usa sempre arquivos de saída separados no `--strip-debug`.
- **Execução restrita não é diagnóstico do port (9c-1):** neste ambiente, compilar e ler o DWARF estático funcionou,
  mas a x86 nativa terminou com SIGSYS, o gdb recusou `ptrace` e o servidor do qemu recusou socket. A x86 emulada
  permitiu conferir rastro, rastreio, save e imagens contra a PPC. A memória completa pelo fluxo padrão ficou
  pendente, registrada assim no relatório, sem trocar falha por aprovação nem ampliar tolerâncias.
- **A etapa 9b da F4 (o Ultimate Battle e os pendentes da História), o que custou rodadas:**
  - **Os eventos de meio de luta da História pedem o R3.** Com o controle parado, a luta do primeiro episódio andou 45
    segundos e só a ação do KO rodou: o gatilho de tempo (evento 2, 20 s) põe a ação 10001 como pendente, mas ela só
    começa com o lutador do jogador livre para agir e o evento 0x50 novo, que é o R3 (`BTLB_R3`, 0x2000,
    `btl_char_mgr.c`; o aviso na HUD é o `BtlScript_UpdateHud`). O gdb mostrou o porquê (`dprintf
    BtlScript_AddEvent` com o gatilho e a ação, e na linha do `BtlScript_StartPending` o estado de cada lado). O roteiro
    `historia_novo` aperta R3 aos 20 e aos 40 segundos.
  - **Um KO no meio de uma ação de evento não termina a luta.** Derrubado durante a 10002, o adversário caiu, a ação
    seguinte pôs gatilhos novos e o KO já tinha passado: a luta seguiu sem fim (as ações 10003..10006 rodaram sozinhas,
    porque com um lado caído toda ação pendente começa) e o `termina luta` esgotou o `max`. O passo vem depois do fim da
    ação em andamento (o rastro das linhas `gsc` diz quando).
  - **O "diálogo do cartão" do Disc Fusion era a troca de disco.** O inventário da etapa 1 o chamou assim pela forma do
    arquivo (a de um diálogo do cartão); o código pede o disco do BT1 ou do BT2 na bandeja, lê o executável dele e só
    então grava `gProgress->discFlags` (da sessão, não do save; o desbloqueio não mexe nele). No port a unidade nunca
    abre a bandeja e o diálogo prende a tela para sempre, sem saída pelo controle. Os roteiros passam pelo passo `funde
    discos`, que grava o que o jogo gravaria ao achar o disco. Leia o leitor antes de confiar no nome que a forma sugere.
  - **Nem todo modo termina como a História.** O `termina luta` derruba cada membro que entra: na Missão 100 os quatro
    adversários da missão 0 e o jogo grava a missão cumprida; na Sobrevivência os 50 da fila entram um depois do outro
    (uns 14.000 vblanks de luta na x86, longo demais para o qemu), então o roteiro derruba três e depois o jogador
    (`perde apos 3`), e o jogo grava os três vencidos, porque a Sobrevivência grava também na derrota. Cada modo prova o
    fim pelo que o jogo gravou (`confere save`), não só pela tela seguinte.
  - **O resto da luta fica nos buffers de pacotes da GPU.** As cores dos efeitos gravadas byte a byte (o erro da F5,
    `SO_NA_LUTA`) eram aceitas só no fim; a Missão 100 (quatro adversários, 1.566 quadros de luta) deixou 1.050 e 1.061
    palavras nos dois buffers, e as mesmas no resultado e na seleção depois dele, que não as regravam: resto, não cor
    de menu. A memória das telas visitadas depois da primeira luta do rastro passa a aceitá-las com o teto
    (`--apos-luta`); antes da luta, nenhuma. Contagem igual em telas diferentes é o sinal de resto parado.
  - **Leitura de 4 bytes num deslocamento ímpar de um arquivo é o rastreio, não o jogo.** Os lutadores da Missão 100
    deram dez posições "não trocadas" no `--mapa` (bytes do file[0] que o rastreio diz lidos com 4 bytes, pelos
    leitores de vetor da luta), todas em 1 mod 4. No PS2 uma leitura de 4 bytes num endereço ímpar não existe (`lw` e
    `lwc1` dariam exceção, o `lq` ignora os bits baixos), e o arquivo é carregado alinhado: quem leu foi uma cópia para
    onde o rastreio levou a origem do byte. Desde a 9c-1 (resposta 5 da 9b), o `conv_tool` as conta à parte como
    "leituras de 4 bytes em deslocamento ímpar sobre byte (rastreio)": só largura 4, deslocamento ímpar e marca
    `CONV_BYTE`. Saíram as 22 entradas desse tipo de `LARGURA_CONHECIDA`; as duas metades baixas do GSDT continuam
    com a conferência de leitores. Visto falhando sobre cópias do mapa: deslocamentos pares (0 e 2 mod 4), larguras
    2 e 8, u16 convertido e continuação de número não entram na regra. 1 e 3 mod 4 sobre byte entram, com contagem.
  - **Campo opaco que começa no meio de uma palavra** (o `s16 unk29E[3]` do `SScore`, que outra visão do mesmo bloco lê
    como `PClock.ms`) era comparado byte a byte pelo `memdiff.py`, e um u16 trocado certo saía "fora do formato". Agora
    meia palavra opaca aceita o u16 invertido ou os dois bytes iguais (visto falhando com um byte estragado).
  - **A classe pelo tamanho pedido precisa da tela, e a tela do fim também conta.** O resto de 0x2A0 bytes depois de
    um retrato ou de um episódio (os dois descomprimem a 0x20560 bytes num buffer de 0x20800) aparece onde esse buffer
    vive: no `ModeMenu`, nas seleções e, depois de uma luta, com o heap já usado, com palavras de um conteúdo antigo. A
    primeira versão do aperto da 9a o aceitava só na tela 7 e nunca no fim, e os roteiros da História que terminam na
    lista de episódios (tela 7) caíram; a memória do fim agora usa a última tela do rastro.
  - **Buffer alocado e ainda vazio guarda o que havia antes.** O roteiro `ultimate` da etapa 4 termina no tabuleiro do
    Sim Dragon recém-aberto, com os buffers de retrato do anúncio já alocados e vazios: a memória do fim acusou 18.917
    palavras iguais sem inverter num deles, nada que o jogo leia antes de preenchê-los. Antes de mudar um teto, veja se
    o bloco tem algum conteúdo vivo (a linha "marcas heap#N" do memdiff); o roteiro de critério passa pelo anúncio.
    Na 9c (passo 0) virou classe, `BUFFER_IMAGEM_VAZIO` no `roteiros.py memoria`: num bloco em uso de 0x16800 ou
    0x20800 que nenhuma linha de marcas nomeia, as classes de troca valem até o bloco inteiro, e a memória diz por
    bloco quantos bytes aceitou assim. Ela é segura porque o conteúdo vivo se acha pelos bytes da x86 (o `.orig`), não
    pelos da PPC: um retrato mal convertido na PPC continua achado e conferido. O que ela não cobre, visto falhando
    numa cópia: um byte mudado num retrato vivo, um bloco com conteúdo vivo e resto acima do teto, o mesmo bloco vazio
    com outro tamanho pedido, uma palavra fora do bloco e uma palavra "diferente" dentro dele.
- **Evolution Z (9c-1): as seções sem leitor não são necessariamente vazias.** A seção 1 do EvoZ e a 23 da loja
  têm 14.016 bytes idênticos, sem a forma das peças conhecidas. Exigir vazio recusou os dois pacotes reais. Sem
  leitor, preservam-se como bytes (`Conv_RestoBytes`), como a seção 7 das Opções; não se inventa largura pela aparência
  de números. `DcSave_Init` recebe o diálogo da seção 11 do topo já convertido e chama `McFlow_Init(1)`, que passa
  pelo gancho `menu_mcflow` existente: o que faltava era o pacote do chamador.
  Na troca de pontos, a casa ativa vem de `cur[estado]` (estado 5), que começa zerada; o `cur[2] = 3` do código
  de entrada não a inicializa. Três DIREITA giram da unidade à centena: CIMA paga 100, não 1. O roteiro confere
  dinheiro e experiência, e no DcSave espera os estados 12 (salvar), 13 (substituir), 15 (gravação) e 0, sem aceitar o caminho do
  "não" como prova de save. Em ensaio manual, crie também a pasta pai de `BT3_SAVES`: faltar o pai leva ao estado
  17 de erro de gravação já no boot, não a um erro de conversão.
- **Data Center (9c-2): uma tabela de números segue até o fim da seção, não até o mínimo do leitor.** O PassChk
  indexa a primeira tabela só até 0xCA, mas ela tem 208 registros s32 e a seção acaba no último: exigir zero depois
  do mínimo recusou o pacote real. A forma é a da tabela inteira (todos os registros que cabem, com a largura que o
  leitor declara), o mínimo é só a recusa de uma tabela curta, e só o que sobra depois do último registro inteiro tem
  de ser zero. E um estrago de teste precisa cair onde a regra vale: o primeiro "enchimento estragado" do teste caiu
  num registro e passou, com razão.
- **Senha digitada pelo roteiro (9c-2).** Para alcançar um retrato que só aparece com um registro (a lista vazia
  depois do `desbloqueia`), o roteiro digita uma senha válida no teclado da tela: o texto sai do próprio codificador
  do jogo, chamado no gdb da x86 (`call ChrPass_Encode(p)` sobre um `malloc` zerado com o personagem, e
  `ChrPass_GetText()`; confira com `DcPass_Decode` antes), e os apertos saem de uma busca em largura que simula o
  `DcPass_Input` só pelas teclas de um caractere (sem teclas largas nem o anel das bordas, que leem fora da tabela
  antes do `WrapPos`). Funcionou de primeira na x86: 34 caracteres, 243 apertos.
- **O dono de uma timeline pode estar na pilha.** `EvoTop_Run` mantém `EvoTop m` local, e `FlashTl_Init` grava
  `&m.flash[0]` em `FlashTl.owner`: na raiz de 0x18 e no +0xCC de cada `FlashClip` de 0xE4 (18 no topo). Esses
  ponteiros nativos ficam fora da faixa imagem/heap reconhecida pelo memdiff. Não se troca um número do disco nem se
  muda o jogo para igualar endereços das pilhas. A explicação no `roteiros.py` exige tela 48, trecho de exatamente
  4 bytes no campo, tamanho pedido, tipo e a cadeia de alocação até `EvoTop_Init`. `campos.py --donos` preserva os
  três chamadores no TSV: só `Flash_Create` não distingue a raiz do EvoTop das raízes das janelas da mesma tela.
  No gdb, há visões diferentes chamadas `Flash`: busque o tipo no bloco de `Flash_Create`, em `gfxm_c.c`, antes de
  seguir `root` e `clips`. Compare cada `owner` com o endereço da variável local, não só com uma faixa de endereços.
  Na 9c-2 o mesmo apareceu em três telas do Data Center (o trabalho local de `DcMenu_Run`, `DcPass_Run` e
  `DcList_Run`), mais o `FlashClip.overArg` (+0xC8), que o `TextBox_AttachLine` aponta para uma caixa de texto do
  trabalho: só a conferência oficial com a memória por tela achou (o fim do roteiro passava). Antes de escrever o
  roteiro de uma tela nova, veja se o `Run` dela guarda o trabalho na pilha: se sim, a tela entra na tabela
  `OWNER_NA_PILHA` com os tamanhos exatos dos blocos, provados pelos valores dos dumps.
- **Dados gerados copiados de outro clone podem guardar caminhos absolutos.** O `.incbin` de
  `port/build/gen/data/vu1_micro.data.s` ainda apontava para o clone de outro usuário. Corrija apenas essa saída
  local para o caminho resolvido de `assets/`, sem escrever nos links de dados só leitura nem mudar o código.
  Refaça a build e confira a `.text` antes de usar os resultados.
- **`save_mc.sh` também precisa de um emulador por vez.** Os pares A/F e B1/B2 ainda eram lançados em paralelo
  na versão anterior à 9c-1. Rodam em sequência agora, como os roteiros: o `wait` interno de cada caso só espera o
  seu qemu. A simulação de falha e a recuperação do cartão não precisam de concorrência entre casos.
- **`pkill -f padrão`** pelo `wsl.sh` mata o próprio shell, cuja linha de comando contém o padrão.
- **Rastreio limitado por tempo:** `timeout` manda SIGTERM, que não passa pelo `atexit`; o `rastreio.c`
  trata o sinal e grava (os menus rodam em ciclo, sem fim próprio).
- **Relógio:** `QueryPerformanceCounter * 1e9` passa de 64 bits uns 6 minutos depois do boot
  (50 MHz). Divida antes: segundos e resto.
- **Console:**
  - o FTP só responde na FreeStyle;
  - descubra o IP pelo MAC (timeout curto demais em varredura perde o console);
  - nome e ícone vêm do SPA embutido no `.xex`.
- **Python no build:** a imagem do XDK não tem Python, então o SPA é gerado no host.
- **Lista de convertidos tirada do rastreio:** a PPC sem mapa só converte os arquivos da lista, e a lista vinha dos
  arquivos que a rodada rastreada leu. A rodada sem rastreio vai mais longe: depois da primeira demo o título volta, a
  segunda demo sorteia outra tela de carregamento (`Load_InitScreen`, 00960 em vez de 00961), o arquivo chega cru e o
  `Bpe_Decode` derruba o qemu uns 7.000 vblanks depois do quadro comparado. Agora:
  - o `inverter.c` para na leitura, com o nome, quando um arquivo que tem conversor não está na lista nem no mapa;
  - a lista sai dos arquivos que a x86 lê na rodada inteira (`dprintf` do gdb em `Port_FileReadAt`; o WSL não tem
    `strace`).

  No 360 isso não existe (`iso360.c` converte todo arquivo que tem conversor ao abrir). Com `TP` maior que o padrão
  a PPC do `menus.sh` passa do vblank 47.000 e para nessa guarda (o 00349, som, lido depois do vblank 30.000 da
  lista): para ir mais longe, aumente `ATE` junto.
- **Queda no qemu:** `qemu-ppc -g PORTA` e `gdb-multiarch` com `target remote` dão a pilha e os registradores na hora
  da queda (o WSL tem os dois); é mais rápido que bissectar com `BT3_HASH_AT`.
- **`/tmp` do WSL some entre sessões do `wsl.sh`** (a distribuição pode parar entre uma sessão e outra): o que tem de
  passar de um comando para outro fica em `~/`.
- **Rasterizador de software no qemu** (`BT3_GS=1`): uns 100 quadros por minuto nos logos e 30 no título; a x86 faz
  15 a 27 por segundo. Do boot ao fim do título (4.244 quadros) a PPC leva perto de 1 h 30. `BT3_SHOT=N` grava
  `port/build/shots/frame_NNNNN.ppm` relativo à pasta de trabalho: rodadas ao mesmo tempo, cada uma na sua pasta, com
  `BT3_DATA` absoluto. O número é o quadro do GS, não o vblank: as telas se acham pelo gdb (`dprintf` em
  `BootCard_Init`, `Logo_Init`, `Title_Init` com `gGsFrame`). Compare as imagens lá e traga só contagens.
- **Build com falha intermitente:** uma vez 8 objetos falharam e passaram na repetição sem
  mudança. O ciclo agora mostra as linhas `FALHOU` em vez de cortá-las com `tail`.
- **`subir.py --baixar NOME` tira o arquivo do lugar no console** (vira `NOME.lido`). Na etapa 7 da F4, para testar a
  conexão do WSL, baixei o `ambiente.txt`: o jogo abriu sem ele, com os padrões da F2 (a luta sem desenho), e a tela
  ficou azul e depois verde. Para testar a conexão, use `subir.py --achar` ou baixe um arquivo que não importa.
- **O `NLST` do FTP da FreeStyle devolve as linhas no formato do `LIST`** (permissões, tamanho, nome): pegue o último
  campo, como o `subir.py` faz com o `LIST`.
- **Capturas do console nos mesmos quadros da referência:** `BT3_SHOT_LISTA=G,G...` (até 32 quadros do GS) no
  `environment.txt` grava só esses quadros, com ou sem o `BT3_SHOT`. Os números vêm da linha "imagem: ... gs G" da build
  sem janela, e o `compara_quadros.py` mede uma contra a outra.
- **O WSL não tem numpy:** o `compara_quadros.py` tem um caminho em Python puro, mais lento. Não conte com o numpy em
  ferramenta que roda lá.
- **Fundo mais "serrilhado" na referência do que no console não é erro do console.** O jogo pede filtro bilinear
  (`TEX1`), e o fundo da seleção de personagem é uma textura de 1024 x 512 reduzida para 512 x 448. O console filtra; o
  rasterizador de software amostra no ponto e pula linhas. Isso derrubou a seleção para 82,3% de pixels iguais. Antes
  de procurar um erro numa tela com nota baixa, compare a nitidez (gradiente médio) só do fundo e só do resto. Os
  números da etapa 7 da F4: o `TEX1` pedido é 0x60 (bilinear); nitidez do fundo 35,6 no PC e 30,9 no console, o resto
  13,4 nos dois. Um protótipo do rasterizador que filtra como o GS (branch `investiga-filtro-gs`, commits `be5d764` e
  `1df9c3b`, fora da main) leva o fundo de 71,2% para 98,4% e as 36 imagens de 92,0% para 99,2% de média (mínimo
  98,6%): a diferença era toda o filtro. O mantenedor decidiu não ligar esse modo nas comparações; a regra é aceitar a tela
  com textura reduzida por volta de 82% e medir a nitidez separada antes de procurar erro. A arte dos personagens vem
  sem o meio texel e pela fórmula estrita do GS sairia um pouco macia (anotado, sem decisão).
- **Num efeito de alvo em alvo, o ponto do rasterizador não é só nitidez: ele muda o lugar do efeito** (F8, pendência 5,
  `plano/F8/05-brilho.md`). A cadeia do brilho (`GfxPost_DrawGlow`) borra o 64 x 64 com dez passadas em que a ida lê um
  texel adiante e a volta não: no GS, com o bilinear, cada passo faz a média de dois texels e anda meio texel para cada
  lado; no ponto, cada ida anda um texel inteiro. O halo do rasterizador sai 40 pixels à esquerda e 35 acima do do PS2 e
  do caminho de GPU, três vezes mais estreito. A H9 da F5 comparou o console com ele e leu um "brilho do 360 deslocado e
  fraco" que custou rodadas de console (`BT3_GLOW=100`) sem resultado. Antes de comparar um efeito de tela com o
  rasterizador: o `TEX1` dos desenhos dele (0x60 é bilinear), um modelo de uma dimensão da cadeia com as coordenadas do
  jogo (o deslocamento que ele prevê aparece nas capturas?) e, para medir, o `diag_bilinear.patch` (o bilinear do GS, o
  alfa preso do PC e o `BT3_GLOW` no rasterizador, só no WSL). O rasterizador também usa o alfa até 0xFF onde o PC e o
  360 o prendem em 0x80: ali ele soma até o dobro.
- **Teto de memória sem descarte vira textura branca para sempre.** Na sessão da F4, depois da tela de versus do
  Torneio, os menus seguintes ficaram brancos até reiniciar: o backend recusava textura acima de 128 MiB e o cache
  do frontend (`gs_draw.c`) só varre por idade com 8.192 entradas, então nada saía. Num console com memória fixa, o
  teto tem de vir com o descarte de quem é dono do cache (o frontend), contando também o que espera a GPU, e cada
  textura branca tem de dizer no log por que saiu branca (F5, etapa 1, plano/F5/01.md).
- **Triagem de defeito de imagem: leia o que o 360 NÃO faz antes de reler o shader traduzido.** Na segunda parte da
  etapa 6 da F5 os seis defeitos do cenário (lavado, borrado, preto, lutador por cima, sombra por cima e preta, HUD
  esquisito) pareciam da tradução dos shaders; a leitura lado a lado do HLSL com o `.vert` e o `gs.frag` não achou
  diferença (mesma escala de cor, sem névoa, sem mipmap dos dois lados) e todos os candidatos estavam no que o 360
  deixa de fazer em relação ao PC: profundidade zerada a cada entrada na EDRAM (42 trocas de alvo por quadro), as
  passadas nativas contadas e puladas (`nativos .../360/...` no log) e o alfa saturado. A ordem que poupou tempo:
  contadores do log, medidas das capturas (`ppm_stats.py`) contra a referência, e só então o shader. Nitidez e
  saturação medidas na área 3D (fora da caixa da pausa) dão ordem de grandeza; o viés do rasterizador de software
  (textura lida no ponto) é de uns 15% no gradiente, então 2 a 8 vezes é defeito. Quando a causa é uma passada de
  tela, `BT3_FX_OFF=8|16|24` no `environment.txt` (valem no 360 sem build nova; o 24 provou a triagem na rodada da
  etapa 7) a separa em uma rodada.
- **Profundidade presa por vértice não é o depth clamp: o chão perto da câmera some.** Na F5 (etapas 6 e 7) os
  programas da VU1 prendiam o z de recorte em 0..w por vértice, para imitar o depth clamp do PC (o D3D9 do Xenos não
  desliga o corte por profundidade). Com a câmera baixa, um triângulo do chão com um vértice atrás da câmera (w < 0, z
  preso em w) e outro na frente com z < w é cortado onde o z interpolado zera, muito antes de w = 0: um buraco escuro
  de borda em degraus seguindo os ladrilhos, que custou uma rodada (a abertura 2 da etapa 7 o mostrou; a persistência
  da profundidade não tinha nada com ele). A correção que reproduz o PC: o z de recorte vira `w - ε` (o único corte em
  z passa a ser o plano w = ε, o recorte pelo w) e a profundidade de verdade, z / w com z e w interpolados em
  perspectiva, sai pelo `DEPTH` do pixel shader, presa em 0..1 (`vu_pos` e `ps_gsz` em `gs_d3d.hlsl`). Custa o z
  antecipado nesses desenhos (o Hi-Z já estava desligado). Regra: prender o z por vértice só vale para primitivas
  inteiras na frente da câmera (o 2D do `vs_gs`, com w = 1).

- **Varredura sobre o `gamedata` inteiro: em fluxo, com `ulimit -v` e decodificador de BPE com limites.** Na
  investigação dos ícones (`pesquisa/04`) o primeiro script desceu em todo pacote e BPE, testou candidatos que não
  eram BPE e cresceu pilha e saída sem limite até 7,6 GB; o sistema o matou e o WSL (uns 7 GB) quase caiu. O que
  funcionou: `ulimit -v 1500000`, um arquivo por vez, o decodificador recusando `size <= 0`, exigindo a cauda
  depois do `packSize` de no máximo 128 bytes, com pilha de 254 e saída limitada ao `size`, e testes `in` de bytes
  antes de qualquer regex (20 regex por folha deixaram a varredura lenta demais; com os filtros, cerca de 5 minutos). Para achar o que o
  jogo "reserva" (um ícone, um texto), procure primeiro o consumidor no código (`FontTag_Handle` era a marca
  `<PAD=nome>`, não um código de caractere) antes de varrer os dados. E decodifique imagem do GS com as tabelas de
  `port/src/gs/gs_core.c` (T4 com a inversão `x^4` nas colunas ímpares), não de memória: a decodificação errada
  custou rodadas de folhas de contato. A volta (recodificar e comparar byte a byte) vale como verificador de
  que se pode trocar a imagem no lugar; viu-se falhar com um pixel mudado.

- **Posição de ferramenta externa: confira a unidade (bytes ou caracteres) antes de fatiar o texto.** O `clang` dá
  no AST em JSON deslocamentos em bytes do arquivo; o `c89.py` aplicava as reescritas sobre o `str` do Python, em
  caracteres. Cada acento (dois bytes em UTF-8) numa string ou num comentário antes de uma reescrita a deslocava de
  um: viu-se como "aligned sem valor" e como o `cl` recusando o `gs_draw.c`, mas o caso perigoso é o silencioso (um
  `for (int i...` depois de `"ação"` virou `for ({  = 0; i <; int in; ...`, e outro deslocamento podia formar C
  válido e errado). A correção: o `rebaixar` trabalha na vista de um caractere por byte
  (`encode("utf-8").decode("latin-1")`, e o inverso no fim), e o arquivo do AST sai nos mesmos bytes. A foto dos 317
  fontes antes e depois saiu idêntica: nenhum fonte da build tinha reescrita depois de um acento (os quatro com
  acento no corpo, `gs_core`, `hl_passos`, `hl_roteiro` e `pc_plat_mc`, não tinham). O verificador
  (fonte pequeno com `"ação"` antes de um `for` com declaração) foi visto falhando com o `c89.py` antigo.

- **Roteiro parando no boot em 1 s com "600 quadros sem mcflow 15": a pasta do `BT3_SAVES` não tem pai.** Na F5 (etapa 8,
  o `vu_plano`) as listas do `vu1_perfil.sh` no Deck pararam todas no boot (`tela 1, mcflow 17`), x86 e PPC, antes de
  qualquer código novo: o script aponta o `BT3_SAVES` para `~/perfil/sv_l`, e no Deck o `~/perfil` não existia. O jogo
  não cria a cadeia de pastas do cartão, o fluxo do cartão vai para o caminho de erro e o roteiro espera o passo que não vem.
  Custou uma rodada (o script em série seguiu para a PPC com as listas vazias). O `vu1_perfil.sh` agora faz `mkdir -p` da
  pasta; numa máquina nova, confira as pastas fora do repositório que os scripts pressupõem (`~/perfil`, `~/referencias`)
  e olhe o fim do log da primeira rodada antes de deixar a série correr.

- **Uma tela que para só no console, com o rastro igual até ela: ponha no log o que a tela espera antes de supor tempo
  real** (F6, etapa 1, `plano/F6/01.md`). A tela de resultado da História parou no console sem desenho e a F4 a deu
  como "espera em tempo real"; a F6 a deu como "estado do som ausente" porque leu o `getenv` errado (seção 1.3). As
  duas hipóteses caíram pelo código: o jogo conta tudo em vblanks e quadros, e o rastro do console era igual ao da x86
  até o vblank da entrada da tela. Quando o rastro é igual até uma tela, a diferença está dentro dela, e o que a tela
  espera se lê no código (aqui, quatro portas: o jingle no SE0 chegar a 5, o "pad true" da animação, o fim do
  `fl_out`, o `MPROG_FREEZE`). O `BT3_SOM_ESTADO=N` põe essas portas e o estado dos seis players numa linha por
  mudança, nas três builds, fora do rastro; o `som_estado.py parada` diz qual ficou fechada. Duas regras que saíram
  daí: um `getenv` do som que vira NULL no console muda o jogo em silêncio, então todo `getenv` e todo ramo de janela
  dos arquivos do som está no inventário do `som_ambiente.py` (rede 1, `--mutantes` com cinco estragos); e o início de
  um fluxo que não abre (`ADXT_StartAfs` com o `Port_FilePath` falhando) não deixa linha e deixa o player com o
  estado anterior, então um player "parado" numa tela que espera o fim pode ser um arquivo que não abriu.

### O som no WSL (F6, etapa 2, `plano/F6/02.md`)

- **Deriva de áudio não se mede por blocos enviados** (F6, etapa 8, `plano/F6/08.md`). Eles incluem até 42,7 ms
  ainda na fila, e `SamplesPlayed` também conta silêncio. Registrar a posição consumida com `GetState(..., 0)`,
  junto com vblanks e um relógio do BGM que conte saídas úteis sem voltar no laço. Exigir a mesma geração e a mesma
  luta por dez minutos; falta de dado, troca de música ou juntar lutas curtas não valem. `som_deriva.py` conserva
  a incerteza de um vblank no limite de 100 ms e recusa log sem os dados, em vez de inferir posição tocada.
- **Conferir o consumidor da Guide no código**, mesmo se o plano disser que ela pausa a luta. Em `3e1f34bd` não
  havia consumidor de `XN_SYS_UI` no port. A etapa 8 instalou o do som no vigia, consultado inclusive durante o
  tom longo; os handles BGM e MAP identificam música, e `user NULL` do sampler não pode ser confundido com um
  handle de música ainda não criado. O núcleo preserva fila e fase, mas só o console prova a pausa da luta.

- **As referências do `.dat` e do `.swap` do 360 mudaram em 22/10/2026** (main `a14c59a`, a etapa 3 da F6): de
  `6d30baaf87b1177fb2359a855f8befc0` e `a7cf723fbfaea860fcc3707ad288e755` para `fb489b2f6e00d0e4de7e394f7037540c` e
  `abbd7589c8425797c4a2639068c9bf54`. A `xaudio2.lib` entra em toda build do 360 (mesmo com o som desligado) e põe 0x90020
  bytes antes das tabelas do jogo; o `tools/dat_compara.py` confere que as 2.388 posições do `.dat` e as 7.062 do `.swap`
  andaram exatamente esse deslocamento. Uma build que der o md5 antigo não tem o som; uma que der outro precisa do
  `dat_compara.py` contra estes.
- **A referência da `.text` da x86 plana mudou em 22/10/2026** (main `a768ad2`, o merge das etapas 1 e 2 da F6): de
  `cc46fa0752f092fca305bc8bf2e2e54390763af0` para `ee54716ba7d86744152b9b71e6ac8e500f985d97`. A mudança é só de código de
  teste do `headless/` (o rastro de som `som.c` por `--wrap` e o `BT3_SOM_ESTADO` do `roteiro.c`); a etapa 2 comparou os
  objetos um a um (só o `x360_som.o` novo e o `x360_passos.o` do carimbo). Daqui em diante, a prova de que um corte não
  muda a x86 plana compara com a referência nova.
- **E mudou de novo em 22/10/2026, pela volta do laço do ADX** (decisão 25.10 revista, `plano/F6/02.md`, seção 7): de
  `ee54716ba7d86744152b9b71e6ac8e500f985d97` para `43444ea4d03a6d448aa1ae74a631e35b356a7caa`. Esta muda o jogo de
  propósito (o `snd_adx.c`); dos 326 objetos sem a depuração só diferem o `gs_snd_adx.o` e o `x360_passos.o` (carimbo).
  Uma build da x86 plana que der a `ee54716...` não tem a volta que restaura.

- **Endereço que vem de `malloc` do host não se compara entre builds.** O rastro de som gravava os endereços das tabelas
  do banco na memória do IOP; o `IopHeap_Alloc` do port é um `malloc`, e o rastro da x86 com o gravador saiu diferente do
  da x86 sem ele só por isso (custou uma rodada). Num rastro que se compara, endereço do PS2 (memória do jogo, do chip)
  fica como está; o do host vira um número pela ordem em que aparece.
- **Os stubs `static inline` não se desviam por `--wrap`.** O áudio da SDL de teste (`headless/SDL3/SDL.h`) é `static
  inline`: o compilador põe a resposta dentro do `snd_adx.o`. Para gravar o som sem mudar os objetos da build plana, o
  gravador é outra build (`--gravador`, `-DBT3_GRAVADOR` troca os stubs por declarações), e o rastro, que só olha as
  chamadas do jogo, fica na plana.
- **O `getenv` dos arquivos do `port/src/gs/` é o `Port_GetEnv`, guardado por ponto de chamada** (`gs_internal.h`): um
  teste que inclui esses arquivos precisa definir o `Port_GetEnv` e pôr a variável antes da primeira chamada, que a
  resposta não muda depois.
- **Dois agentes no mesmo clone do WSL: um worktree para cada.** `git worktree add --detach` com links para `asm`,
  `assets`, `disc`, `gamedata` e uma cópia de `port/build/gen/{data,gs}`: as builds de um não apagam as do outro (o
  `roteiros.sh` exige a build do HEAD), e o branch do clone principal não muda. A trava (`flock ~/wsl.lock`) continua
  para o emulador.
- **Num buffer de envio compartilhado, o rastro grava só o que o chamador escreveu.** O jogo manda todos os RPCs do som
  pelo mesmo buffer; o RPC 0xF escreve uma meia palavra de contagem e manda 0x18 bytes, e os RPCs sem argumento mandam 4.
  O resto é sobra do RPC anterior: ponteiros do host (outros a cada rodada) e palavras gravadas com 32 bits e lidas com 16
  (outras na PPC). Gravar o buffer inteiro deu 6 falhas de rede 2 numa rodada longa de 45 minutos que não eram nada. Pelo
  formato de cada mensagem (quem escreve o quê), nunca pelo tamanho enviado.
- **Numerar endereços do host pela ordem em que aparecem pede esquecer o endereço no `free`.** O `malloc` devolve de
  novo o endereço de um bloco liberado, e um bloco novo herdava o número do velho só numa das builds (a com mais
  alocações): `--wrap` da função que libera e a tabela marca o número como morto.
- **Toda rodada que passa pelo `boot.txt` precisa de uma pasta de saves só dela, vazia.** O New Game só existe com o
  cartão vazio; uma rodada nova que reaproveitou a pasta da rodada (a) carregou o save e ficou 4000 quadros sem o
  `mcflow 10`, em todos os roteiros, e tudo o que se comparava com ela (o mixer) falhou por tabela.
- **O limite de uma exceção se mede em todos os casos dela, não no primeiro.** A diferença da volta do laço do ADX foi
  medida numa música (10 LSB) e virou decisão; com os 72 ADX com laço na amostra deu 3951 LSB. E um verificador que
  pede uma janela fixa precisa do caso menor que a janela (laços de 36 amostras): o `som.py` parou com uma exceção do
  Python, que a rodada contou como "amostras diferentes".
- **Uma exceção no verificador esconde a variante que ela aceita.** Com a exceção do laço, o `som.py` passava o port que
  continuava o histórico, e passaria um que o fizesse por engano. Corrigido o port, a exceção sai no mesmo commit e entra um
  controle com a variante antiga (`--estraga continua`), para o verificador não voltar a aceitá-la calado. E o controle de
  um caso raro (laço) escolhe arquivos que têm o caso: os quatro primeiros da amostra podiam não ter laço nenhum.
- **O teste das amostras compila aqui, sem o WSL.** Os cinco fontes do `headless.py --teste-som` saem com o `gcc` do Linux
  (`-std=gnu99 -DBT3_GRAVADOR -Iport/x360/headless`, sem o `gen/gs`), e o `som.py amostras` roda sobre uma pasta
  `pzs3us2` de ADX sintéticos (`--n 0`): dá para provar o decodificador e o verificador, inclusive falhando com a versão
  da `main`, antes da rodada com os dados do jogo.

### A camada de áudio do 360 (F6, etapa 3, `plano/F6/03.md`)

- **A `xaudio2.lib` traz `sqrtf`, `cosf`, `floorf` e mais quatro** (as versões C++ da `crt/math.h`, `inline`: COMDAT
  "qualquer uma"), e o `math360.c` as define como função comum: 23 LNK2005 no primeiro link com o XAudio2 (custou uma
  build). Com `__inline` nas definições do `math360.c` e uma tabela global com o endereço de cada uma (sem ela o `cl` não
  emite as que ninguém chama no objeto), as dele também viram COMDAT "qualquer uma" e o link fica com a primeira que vê,
  a do objeto, antes das bibliotecas. Conferir no `.map`: cada uma com `math360.obj` (o corpo é o mesmo da `crt/math.h`,
  mas o jogo não pode depender de qual cópia o link escolheu). Mesma causa do comentário antigo sobre `fabsf`, `ceilf` e
  `powf`, que vêm da `d3d9.lib`.
- **Uma biblioteca nova desloca as tabelas: o md5 do `.dat` e do `.swap` muda sem nada ter mudado.** A `xaudio2.lib`
  pôs 0x90020 bytes antes dos dados do jogo, e toda palavra de endereço dos dois arquivos andou o mesmo tanto. O md5 de
  referência só vale entre builds com o mesmo lugar; quando o executável cresce, `dat_compara.py` confere o deslocamento
  único (e acusa um byte estragado numa cópia).
- **O retorno do XAudio2 não mistura.** A documentação do XDK ("XAudio2 Callbacks") pede que o retorno volte em menos
  de 1 ms, sem trava do programa, sem E/S e sem CPU pesada: o `OnBufferEnd` só conta (`BuffersQueued`) e dá `SetEvent`, e
  um misturador em thread própria (na 5, prioridade alta) enche o buffer e o devolve. A primeira versão misturava no
  retorno com a trava do jogo; a leitura da documentação antes do console a derrubou.
- **No C89 do `cl` o `long` tem 32 bits; no gcc do WSL, 64.** Um núcleo testado no WSL e usado no console faz as contas
  em `int` (32 nos dois), senão o teste prova outra aritmética. O `gcc -m32` não existe no WSL nem aqui (sem multilib).
- **O teste leve não precisa do clone do WSL.** O `teste_som360.sh` roda numa cópia temporária (`RAIZ=`), mandada por
  `ssh` num tar em base64: nada de `flock`, nada de build, nada de emulador, e o outro agente segue com o clone.
- **Mudar um header que a build plana do WSL também lê sem mudar as linhas dele.** O `headless/SDL3/SDL.h` ganhou o
  `BT3_SOM360` (só o `c89.py` do console o define) no mesmo número de linhas: o texto pré-processado do WSL fica igual e
  os objetos da x86 plana não mudam (nenhuma `.text` a refazer).

### A medição do decodificador dos filmes (F6, etapa 6, `plano/F6/06.md`)

- **Medir por diferença dos contadores que já existem, sem mexer no código do upstream.** O decodificador lê o `.PSS`
  dentro do `Mpeg2_Next`; os contadores de leitura da ISO do `iso360.c` (`gPicosIso*`, da F5) dão a parte da leitura
  por diferença, e a decodificação é o resto. Vale enquanto uma thread só lê a ISO (sem `BT3_SOM`).
- **Um modo de medida no 360 entra na `Jogo()`, antes do `__real_main`, e sai por `Port_Sair(0)`:** sem estado do jogo,
  na thread de hardware certa e com fim claro (tela verde). As linhas do vigia ("parada há ...") são esperadas: ninguém
  conta vblank.
- **O carimbo do `.xex` conta o que não está no commit, inclusive arquivo novo de documentação.** O `build_f2.sh` faz o
  sha1 do `git diff HEAD` mais os arquivos não rastreados: para o `.xex` da rodada sair com `diff:da39a3ee5e`, commitar o
  código, guardar o resto (`git stash`) durante a build e só depois escrever as notas (custou uma build).
- **Código novo só nos fontes do 360 não desloca as tabelas:** o `mpeg_mede.c` (e os 1,75 MiB dele vindos do `malloc`,
  não estáticos) deixou o md5 do `.dat` e do `.swap` igual, ao contrário de uma biblioteca nova.

### O filme direto à textura (F6, etapa 6, `plano/F6/06.md`, seção 5)

- **Um sinal "por quadro" do PC que nenhum backend do 360 limpa vale uma vez só.** O `gGsFbUploads` é zerado pelo `gs_gl.c`
  e pelo `gs_gpu.c` no fim do quadro; o `gs_d3d.cpp` nunca o zerava, então a marca do desenho do filme pelo bit do PC só
  sairia no primeiro quadro. Visto na leitura, antes do console: a marca vai pelo número da imagem, que só cresce.
- **O mesmo arquivo chega ao `Iso_Abrir` por dois caminhos.** O `.PSS` é aberto pelo `ADXF_Open` do jogo (pelo
  `plat_fcache.c`) e pelo `fopen` do decodificador, com o mesmo caminho. O que se liga pelo nome na abertura pega os dois
  (duas threads de leitura, o contador do filme trocado): o recurso caro se abre na primeira leitura, que o handle do jogo
  não faz com a leitura dupla cortada.
- **Conta inteira em 16.16 num shader, exata:** cada constante como 65536 vezes um inteiro mais o resto deixa as partes que
  vão ao `floor` abaixo de 2^24, inteiras num float, e a divisão por 65536 é exata. Prova sem console: refazer a conta do
  shader em float de 32 bits no teste, pixel a pixel contra a inteira, com um mutante de uma constante que tem de falhar.
- **`IsBusy` e `IsFencePending` só na dona do dispositivo.** A outra thread (a do jogo, que escreve a vaga) espera uma marca
  que a dona limpa no fim do quadro pela cerca, com teto (100 ms) e contagem: nunca trava, e uma imagem pulada (o desenho
  nunca chega) se solta quando uma mais nova é desenhada.
- **O controle do `gcc -E` tem de trocar um token fora do `#ifdef` novo.** O primeiro controle trocou o primeiro
  `STAT_READEND;` do `plat_file.c`, que agora é o da cópia nova sob `PORT_X360`, e a plana saiu "igual"; o `0x14` do
  `sceCdGetDiskTypeSafe` é de todas as builds.
- **Medir a leitura do disco por imagem com outra thread lendo:** os contadores do `iso360.c` somam todas as threads; com
  os blocos, a parte da leitura na thread do jogo é a espera dela no `Blocos_Ler` (os contadores do `blocos.c`), e só sem
  os blocos vale a diferença do `gPicosIsoTiques`.
- **Teste leve no WSL fora do `flock`.** O `teste_blocos.sh` pôs o `flock ~/wsl.lock` na frente e ficou na fila atrás de um
  `roteiros.sh` de outro agente, para uns minutos de CPU de um núcleo sem emulador. Como o `teste_som360.sh`: cópia
  temporária por tar em base64, sem trava; a trava é do emulador.

### O filme com som (F6, etapa 7, `plano/F6/07.md`)

- **O menu da História tem dois eixos de navegação.** `HistSel` usa CIMA/BAIXO no menu de duas opções, mas
  ESQUERDA/DIREITA na lista circular de sagas. O primeiro roteiro usou CIMA e terminou sem abrir o filme.
  Exigir o `start p0 fname zs3used.adx` no rastro, além do retorno ao menu, recusou essa rodada. O bit 1 do
  `gameRepeat` é `PADG_LEFT`, não o bit bruto de CIMA do controle; conferir `include/sys/pad.h`.
- **A trava não congela a árvore de fontes.** Uma build que ficou enfileirada pode começar enquanto a revisão
  ainda edita ou emenda o commit. Na primeira rodada desta etapa, x86/x86r ficaram num carimbo e PPC/gravador no
  seguinte; a conferência recusou a origem antes do roteiro. Fechar a revisão antes de enfileirar a rodada final,
  conservar a árvore e o HEAD até o fim e refazer todas as builds se a origem mudar.
- **A frequência do laço do jogo não é a frequência de origem do filme.** Os dois MPEG têm `frame_rate_code=5`
  (30 fps) e seus ADX duram exatamente N/30 segundos. O laço pede dois vblanks, nominalmente 29,97 fps. Para a
  deriva, usar o tempo de origem `imagem * 1000/30`; para o ritmo, os vblanks reais e o aceite do jogo. Usar
  29,97 nos dois lados esconderia até 140 ms no final. Não zerar o atraso na primeira amostra.
- **`SamplesPlayed` da voz única inclui o silêncio e todos os sons; a posição decodificada do ADX inclui a fila.**
  Guardar por buffer a posição do BGM que entrou na mistura, depois buscar o buffer que estava tocando no vblank
  mostrado. A identidade é o `user` do retorno, o handle adxt. Troca de fluxo ganha uma geração. Falta da voz,
  silêncio de recuperação ou histórico vencido invalidam a extrapolação para o vblank.
- **A imagem 0 do filme não é o quadro 0 do GS e pode estar sob o fade.** `BT3_FILME_SHOTS=1` escolhe o índice local,
  captura a conversão da GPU antes do fade e nomeia pelo filme e índice. A rodada de captura fixa escala 1 para a
  redução ser a identidade. Medir ritmo e deriva em outra abertura, sem capturas.
- **Esperar a thread do GS não consome um DMA da GIF ainda armado.** Na rodada de 27/10 a imagem 0 da primeira
  abertura não chegou ao desenho e a captura global 1 esperou 2 s. `MovieTag_Send` só arma CHCR; o port executa no
  próximo `Port_DmaChcr`. Sem consumi-lo no `sceGsSyncPath`, o próximo envio já tinha publicado outra imagem e
  reescrito TADR. No 360, consumir DMA 2 antes de esperar a gravação. O teste `teste_filme_envio.py` liga o DMA
  real ao corpo extraído do SyncPath e exige falha por asserção sem a correção e com a ordem invertida.
- **Uma captura faltante não deve esconder as outras nem virar aprovação parcial.** `filme.py compara` continua
  pelas quatro imagens, mostra as três presentes idênticas e sai com 1 se a 0 faltar. Dois conjuntos da abertura
  deram essa recusa; os quatro do final deram igualdade exata. Já `filme.py log` recusou boot e final por BGM sem
  geração na primeira observação, apesar da escuta normal. Não descartar o começo nem preencher com zero.
- **Pasta por abertura aceita nome, não um segundo volume.** `BT3_SHOT_PASTA` aceita também `game:\nome`, tirando
  o prefixo uma vez. Nome simples até 30 caracteres, inválido com erro e sem captura; não cair silenciosamente em
  `shots`. O mesmo caminho serve ao filme. Saves e capturas têm nomes únicos na pasta `ambientes/f6-etapa7b`.
- **Memória física livre não conta os buffers retirados de um heap já reservado.** O teto do filme soma também
  `Movie_Open`, o `sFrame` estático e o ES do decodificador; a diferença de `dwAvailPhys` sozinha subestima o custo.

### Efeitos e fluxos no 360 (F6, etapas 4 e 5, `plano/F6/04.md` e `05.md`)

- **O estado que o jogo vê pode esperar uma leitura sem deixar de ser determinístico.** A duração de um fluxo vinha do
  cabeçalho lido na thread do jogo no início. Para tirar a leitura dali sem mudar o que o jogo vê, a vista começa com um
  valor grande conhecido (`VISTA_PENDENTE`) que o tique de sempre desconta; quando o cabeçalho chega, a duração menos o
  que já foi descontado é o mesmo estado da leitura no começo. Só o caso "chegou depois do fim" difere, e ele se conta.
  Serve para qualquer dado assíncrono que o estado do jogo consulta.
- **Leitura assíncrona que se autocorrige esconde o adiantado errado.** Uma falta pede o bloco certo e o dado chega certo:
  um teste só de bytes passa com o adiantado quebrado (o do começo do laço, a sobra do bloco). O teste do `fluxo.c` conta
  as faltas numa leitura em sequência com folga e exige zero; os mutantes desses dois só foram acusados assim.
- **Uma espera fixa num teste de tempo é falha intermitente.** A folga de 1,5 ms antes de cada bloco deu uma falta em
  uma de três rodadas (o escalonador); com 5 ms, quinze seguidas sem falta. Asserção de "chegou antes" pede folga larga,
  e o teste roda três vezes no `teste_som360.sh`.
- **Uma tabela de fluxos precisa de lugar para os que estão fechando.** O fechar é da thread de leitura (o arquivo se
  fecha lá); com 20 abertos e a tabela de 24, os fechamentos pendentes a enchiam no teste. 32 lugares para 16 players.
- **Comparar avisos do `cl` entre duas builds: tirar as linhas do `wine`.** A primeira build num prefixo novo escreve
  `wine: created the configuration directory '/root/.wine'` nos `.txt` de alguns fontes (os que compilaram primeiro);
  sete "avisos diferentes" eram isso. `grep -v '^wine: '` dos dois lados.
- **Provar que a build plana do WSL não muda pelo texto pré-processado (`gcc -E -P`), sem as marcas de linha.** Código
  novo só dentro de `#ifdef` muda os números das linhas, não o texto; com `-P` o md5 do antes e do depois é o mesmo, para
  cada combinação de definições do WSL (com e sem `BT3_GRAVADOR` e `PORT_BIG_ENDIAN`). A comparação dos objetos sem a
  depuração na rodada do WSL confirma. Um `#else` que repete o original evita o `{ }` a mais que mudaria o texto.
### O 16:9 no WSL (F8, etapa 1, `plano/F8/16x9.md`, seção 9)

- **Medir o custo de uma chave de imagem na x86gv antes do console.** O mesmo roteiro com a chave desligada e ligada, sem
  limite de quadros (`BT3_UNCAPPED=1`), leva uns 30 s por rodada; cada linha do rastro do roteiro traz o vblank e o quadro, e
  o rastro igual linha a linha prova que os quadros dos dois logs se correspondem um a um (o hash do estado não serve entre
  4:3 e 16:9). `custo169.sh` é o modelo.
- **A coluna `texturas` da linha `gpu_falso: quadro` é o acumulado**, não as do quadro: por quadro é a diferença com a linha
  anterior (a medida estaria errada por milhares sem isso).
- **Um contador de teste no `gs_draw.c` atrás do `BT3_GPU_FALSO` não toca na x86 plana** (ela nem compila o `gs_draw.c`) nem
  no 360: a `.text` confere igual sem rodada a mais.
- **Uma chave de ambiente só de um lado, sem mexer no `roteiros.sh`:** o `qemu-ppc` passa o ambiente inteiro ao programa e
  lê `QEMU_UNSET_ENV` (e `QEMU_SET_ENV`) antes; `BT3_WIDE=1 QEMU_UNSET_ENV=BT3_WIDE` deixa a chave só na x86. É o controle
  negativo de uma comparação entre a x86 e a PPC numa forma.
- **Worktree no Deck:** o clone do Deck não tem `port/build/gen/gs`; o worktree leva links para `asm`, `assets`, `disc` e
  `gamedata` e cópias de `port/build/gen/data` e `port/build/gen/src`.
- **Tirar a leitura da thread do jogo não basta se a trava da leitura continua no caminho dela** (F6, `05.md`, "A thread
  do jogo sem esperar"). Com o ADX em blocos, o início de um fluxo na thread do jogo só abria e fechava a entrada da ISO,
  mas o `afs()`, o `novo()` e o `Iso_Fechar` pegavam a trava que a thread de leitura segurava durante o `ReadFile` de um
  bloco (até 98 ms no console): inícios de até 59 ms. Procure toda trava que a thread do jogo pega e pergunte quem a
  segura durante E/S. A correção deu um handle próprio à thread de leitura (cada handle com a sua trava), a tabela do AFS
  lida sem trava e a tabela dos abertos com uma trava só dela. Um handle aberto sem `FILE_FLAG_OVERLAPPED` serializa as
  leituras no próprio objeto de arquivo no Windows [lido, não medido no 360]: tirar só a nossa trava, com um handle só,
  não garantiria nada.
- **O código do console com trava se testa no Linux com um `xtl.h` de teste.** O `iso360.c` compila de verdade sobre
  `port/x360/src/som/teste/xtl/xtl.h` (as seções críticas como mutex recursivo, o `ReadFile` por `pread`), com a leitora
  lenta dentro do `ReadFile` (50 ms dormidos com a trava de quem lê pega) e uma ISO de mentira feita pelo teste. Os
  mutantes de trava põem de volta um `Enter`/`Leave` da trava comum no trecho, em vez de trocar a trava: trocar só o
  `Enter` deixa um `Leave` de trava não pega e o teste trava em vez de falhar.
- **Antes de pôr um pico na conta de uma correção, ver no log o que acontecia naquele quadro** (F6, `05.md`, "A rodada do
  console" das correções). O quadro 234 do título (98 ms de jogo, `disco 0 leituras`) entrou na lista do que A e B
  resolveriam; na rodada continuou igual (116 ms). O log anterior já dizia que não: nenhum fluxo abre antes do vblank 1750
  e o quadro cai no `mcflow -1`, a procura do save. Ler as linhas de evento logo antes do pico (`mcflow`, `tela`, `iso:`,
  `roteiro:`) separa as hipóteses sem gastar o item da rodada.
- **Dois handles no mesmo disco tiram a espera da trava, não a do disco.** Com a leitora dos fluxos no handle dela, a
  thread do jogo parou de esperar (pior início de fluxo de 59 ms para 0,4 ms), mas as cargas do jogo nos menus somaram 862
  contra 565 ms e os blocos acima de 50 ms passaram de 6 para 14 [medido numa abertura de cada; a causa estimada: os dois
  `ReadFile` disputando o disco]. O ruído do disco do 360 é grande (a mesma primeira carga, sem concorrência, levou 72 e
  25 ms): uma abertura de cada não separa. E um contador de tempo de leitura somado entre threads passa a contar tempo
  sobreposto: o `disco` dos picos pode passar do quadro.

---

### As filas e o console em 04/11/2026 (o dia das cinco frentes do Codex)

- **O WSL desliga quando ninguém está conectado, e as filas do Codex morrem junto.** O que o mantinha ligado eram duas
  tarefas agendadas do Windows de prazo fixo (`sleep` de 16 h e de 3 dias); expiraram em 03/11, e a fila do VU0 lançada
  às 06:00 de 04/11 parou em 42 s sem ninguém ver. Agora a tarefa `bt3-wsl-sempre` (`sleep infinity`, no logon e a
  cada 15 min, sem limite) faz isso; quem cria tarefa agendada no Windows é o mantenedor (o modo automático recusa). Depois
  de lançar uma fila, confira numa conexão seguinte que ela segue rodando (`status_wsl.sh`); o `uptime -s` do WSL
  escorrega com o acerto do relógio e não serve para isso.
- **A `fila_espera.sh` encerrava a tarefa no meio** quando a sessão do Codex batia o teto de 4 h, e desistia depois de
  20 tentativas de cota (uma cota semanal derrubaria tudo em menos de um dia). Agora continua nos dois casos e, na cota,
  dorme até 5 min depois da hora da mensagem ("try again at 7:31 PM", com ou sem data). Fila já rodando usa a cópia
  antiga do script (o `bash` segue lendo o arquivo velho; troque o script com `mv`, nunca editando no lugar); para
  acordar uma fila dormindo na cota, mate só o `sleep` filho dela.
- **Sem `BT3_LOG=1`, nenhuma chave de diagnóstico vale** (`diagnostico360.h`): nem `BT3_SHOT*`, nem o log, nem as medidas.
  Os ambientes da rodada do desfoque não tinham a chave, e a primeira sessão no console não gravou nada. Todo
  `environment_*.txt` de rodada de console leva `BT3_LOG=1`, e o pedido diz como conferir que as capturas saíram.
- **Teste visual no console: jogar costuma render mais que assistir o roteiro.** O modo livre é o mesmo ambiente sem
  `BT3_ROTEIRO`, com `BT3_SHOT=300` (uma captura a cada 300 quadros do GS, uns 10 s) no lugar da lista; as capturas não
  se alinham entre sessões, então cada variante roda no mesmo estágio, e o veredito de quem joga vale como resultado. Foi assim
  que o embaçado do cenário apareceu como o desfoque da distância (`StgFog_Draw`).
- **O `link /dump /disasm /range` percorre o executável inteiro a cada faixa** (2 a 3 min por faixa no `default.exe` de
  1,5 MB): junte as faixas numa chamada só, com tempo limite longo, ou desmonte o `.obj` da função.
- **O `cl` do 360 com `-fp:precise` não funde `a*b + c` em `fmadds`** (testado em 04/11 com as opções da nossa build, com e
  sem `#pragma fp_contract(off)`, que ele aceita). Separar as multiplicações numa função `noinline` para impedir a fusão
  só acrescenta load-hit-store; confira a fusão na desmontagem, com uma guarda no build.
- **Vez do emulador com 3 vagas (`~/vez.sh`, testada e adotada em 04/11; substitui o "um ciclo por vez").** Um emulador
  usa uns 20 MB e pouco mais de uma thread; três juntos, com compilações, ficaram com o WSL respondendo em 0 a 1 s e a
  memória em até 5,6 GB dos 7,8 do WSL. O que travava antes eram dois ciclos soltos, sem vaga controlando. A
  trava antiga vira a vaga 1, então script que ainda faz `flock ~/wsl.lock` disputa só ela. Script de rodada não pode
  ter guarda que recuse outro `qemu` rodando.
- **Quatro vagas (testadas em 05/11, adotadas em 06/11).** O `vez.sh` lê o número de `~/vagas` a cada volta. Com quatro
  juntas a PPC ficou 25 a 38% mais lenta por rodada (com rodadas no PC ao mesmo tempo), mas a vazão total sobe quando há
  várias filas. Uma regra escrita com o número antigo prendeu a vaga nova por um dia: as rodadas do Codex recusavam a
  vaga 4 (`BT3_VAGAS=3`, `vaga-ate3.sh`) porque o `AGENTS.md` ainda dizia 3. Ao mudar a capacidade, mude a regra junto,
  e script de rodada não fixa o número: aceita a vaga que o `vez.sh` der.
- **Rodada do tamanho da mudança (07/11).** A regressão final do Tag Team (e0cc340c) refez 19 roteiros, saves, equipes e
  boot numa chamada só do `vez.sh`: uma vaga ocupada por umas 14 horas (estimativa no 8º roteiro, 6 horas depois do início), com duas livres, quando o produto tinha mudado
  6 linhas de `battle_load.c` só na PPC (o banco da arena 34) e os objetos x86 eram idênticos aos da rodada aprovada,
  provado pela própria rodada nos primeiros minutos. A banca de verificação estava certa; o tamanho, não. Desde então
  (regra no `AGENTS.md`): roteiros repartidos entre as vagas, o lado provado igual reaproveitado (`REUSA=x86` numa cópia)
  e correção localizada com rodada localizada, mais controles.
- **O `ext4.vhdx` cresce mais do que se grava (07/11).** Com o C: em 76 GB livres, duas horas de três rodadas gravaram
  uns 19 GB e o arquivo cresceu 36 GB (a hipótese é o ext4 ocupar blocos novos antes de reusar os liberados; não medida). Apagar 193 GB de rodadas
  superadas devolveu na hora só uns 24 GB ao C:; o resto pede a compactação. Meça o C:, não o `df` de dentro.

- **Cintilado no cenário só com a câmera em movimento é serrilhado de textura sem mipmap** (05/11). O sintoma que separa:
  dentro das superfícies, não nas bordas, nunca nos lutadores (textura ampliada), parado não cintila. Seis rodadas de
  console foram gastas descartando efeitos (distância, panorâmico, nitidez, antitremulação, profundidade, 16:9) antes de
  perguntar onde e quando ele aparecia: pergunte isso primeiro. O BT3 nunca pede mipmap (sonda no `gs_core.c`: MXL 0 em
  toda a luta); o PS2 escondia na saída entrelaçada e analógica, e a 720p digital mostra. O `BT3_MIPMAP` gera os níveis.
- **Mipmap gerado só em textura que é imagem, nunca em tabela** (06/11). O lutador do BT3 é desenhado duas vezes: o
  material e, por cima, a rampa do sombreado lida em (0,5 + 0,5 N.L, 0) e subtraída da cor (programa 0 da VU1,
  `ALPHA_2 0x62`). Numa tabela o nível sai da variação de N.L na tela e muda por triângulo: listras na sombra que mudam com
  o ângulo. Antes de gerar níveis para todas, separar as texturas pelo uso (no BT3, pelo bloco: `BtlObjMdl_BindFiles` fixa
  os lutadores em 0x3480, paletas em 0x3C00, rampa e fade em 0x3D40) e lembrar que textura com paleta que muda na luta é
  textura nova a cada troca, com a geração dos níveis junto.
- **Uma worktree nova no WSL precisa preparar os dados antes da build sem janela**: `port/tools/gen_data.py --asm "$PWD/asm"`
  e o `portsrc.prepare` de cada fonte, como os scripts das tarefas fazem; sem isso a x86 sai com 326 objetos e 450 stubs e
  cai. E os links `asm`, `assets`, `disc` e `gamedata` vão no `info/exclude`, senão o carimbo tenta ler a pasta como arquivo.
- **Teto de compilações simultâneas: `BT3_JOBS` (padrão 8).** Cada `cl.exe` roda num wine próprio no Docker e dez ou
  doze juntos, com outras frentes na máquina, esgotam a memória (14 GB no notebook, 7,8 GB no WSL) e deixam tudo lento.
  `cl_jogo.sh` e `survey.sh` (`JOBS` só pede menos que o teto) e as filas Python (`c89.py`, `headless.py`, por
  `teto_jobs.py`) obedecem à mesma variável. Em máquina folgada, `BT3_JOBS=12` devolve o comportamento antigo no WSL (12
  núcleos). `teste_teto_jobs.py` confere (e falha na árvore anterior).
- **Por que uma rodada do `roteiros.sh` demorava, e os três cortes (23/11).** Na tol_luta_latino a PPC era 81% das 2 h 26
  da rodada, e dessa só 6% era o qemu rodando o jogo: 27% era o hash da memória inteira por vblank (XXH3 de ~89 MB, 82 ms
  no qemu) e 66% o GS ligado (`BT3_GS=1`, processando GIF e VU1 sem pintar) só para poder tirar imagens. Medir antes de
  otimizar: a PPC pura (sem hash, `BT3_GS=none`) fez a tol_luta em 450 s. O que entrou, cada um com a chave que desliga:
  - `BT3_HASH_MEMORIA=0` (`port/src/gs/state.c`, só em `PORT_BIG_ENDIAN`): a coluna 2 do `BT3_HASH` sai 0 e não se calcula.
    Antes, conferido que nada a compara (`compara.py` lê `p[3:]`; a memória é provada pelo `.dump` de `BT3_HASH_AT` e pelos
    pontos de `BT3_MEMORIAS`; `f1.sh`, `menus.sh`, `guarda_menu.sh`, `save_mc.sh`, `f7_dividido.sh` e `f5_final.sh` também
    só usam a luta ou os dumps). Só o `roteiros.sh` liga a opção (`HASH_MEM=1` devolve). Cuidado ao mexer: as regiões
    continuam sendo montadas no primeiro blank, porque o `.dump` as usa e antes era o checksum que as montava.
    `teste_hash_memoria.sh` (visto falhar com `--mutante`).
  - `BT3_GS_ATE=imagens` (`headless/imagens.c`): com as imagens, o GS roda só até a última da lista; no quadro do roteiro
    dessa imagem (o mesmo nas duas builds, ao contrário de um vblank) as duas chamadas do GS passam a voltar sem fazer
    nada e o programa diz `gs corte: quadro Q vblank V`. **Depois do corte a memória e os quadros não incluem o estado do
    GS**; o `roteiros.sh` imprime o ponto ("corte do GS") e falha se a x86 e a PPC cortaram em pontos diferentes. Quem
    precisa de imagem no fim do roteiro (a `marca ponto resultado` da luta) não ganha nada: o corte vem depois dela, e o
    ganho existe com `IMG=menus` ou quando a última imagem vem antes da luta. `GS_CORTE=0` desliga.
    `teste_gs_ate.sh` (visto falhar com `--mutante`).
  - Pipeline (`PIPE=1`, padrão): a x86 a, b, sob o gdb e a x86r correm juntas, e com `ISO=` a PPC, a x86 da memória e os
    donos começam já com o rastro da x86 (a). Tudo dentro da vaga do `vez.sh` (só a PPC usa o emulador), e `PARALELO=N`
    (padrão 6) limita quantas rodadas do jogo correm juntas. Sem `ISO=` a PPC espera a conversão, que vem da x86r, e só a
    x86 da memória e os donos correm junto com ela. Os julgamentos seguem na ordem de sempre (cada um espera o seu
    `espera NOME`). A repetição a e b em paralelo é um teste um pouco mais duro (a carga muda a corrida entre threads).
  - **Prova de equivalência**: `compara_rodadas.py PASTA_A PASTA_B` (veredito, rastro, leituras, saves, imagens, quadros da
    luta, memórias, tempos de duas rodadas do mesmo roteiro). Rode a ponta antiga e a nova com a mesma ISO e as mesmas
    chaves (e `DESENVOLVIMENTO=1` nas duas, porque o carimbo exige o commit de agora).
  - **Medido (USA, `duelo`, 1 vaga, outras frentes rodando ao lado)**: sem ISO, 1706 s para 1278 s (a PPC sem mapa, de 1181 s
    para 519 s); com ISO convertida, 1438 s para 817 s (PPC de 1001 s para 542 s, o resto da x86 sobreposto à PPC);
    `duelo_time` com ISO, 704 s. Veredito, rastro, leituras, saves, imagens e quadros da luta iguais entre antes e depois
    (`compara_rodadas.py`); a memória em byte não é comparável entre builds (as globais deslocam e a raiz da rodada fica
    em caminhos), o julgamento do memdiff saiu o mesmo. Pico de memória: ~3,4 GB nossos (o memdiff, não a sobreposição) e
    nunca menos de 3,9 GB livres no WSL com as outras frentes na máquina.
  - **A `duelo` da USA pela ISO convertida reprova a memória das telas, antes e depois destas mudanças** (os dois
    `base-duelo-iso` e `novo-duelo-iso` com o mesmo veredito: `pzs3us1_00004.bin.marcas fora-do-formato 9321` e trechos do
    heap#29). **Explicado em 25/11 (junção 3): é a troca dos ícones.** A ISO que o console usa leva `--icones360` em
    `pzs3us1/00004.bin`, e a x86 crua lê o arquivo do PS2: a memória dessa região difere por construção. Com a ISO
    `--sem-icones360` o `duelo` com `ISO=` dá "tudo certo pela ISO" (memória igual, 9 de 9 imagens) tanto no conv-global
    quanto na 1.2.0, e com a ISO com ícones reprova igual nos dois (mesmo `fora-do-formato 9321`, heap#29). Não é regressão
    do conv-global. Critério: roteiro com `ISO=` compara contra a x86 crua só com a ISO `--sem-icones360`.
  - Worktree nova no WSL: além do `gen_data.py` acima, `BT3_LIBSTDCXX32` para a build da x86 e o `gen_data.py` de novo
    antes do primeiro `roteiros.sh` (sem ele o `campos.py --globais` recusa: "tabelas das globais ausentes").

## 7. Lista de passos para um port novo

1. Fork da decomp (ou do port de PC dela, se existir), `upstream` como remote, merge só de
   propósito.
2. `CLAUDE.md` com as regras do projeto (idioma, commits sem atribuição, visibilidade do repositório, nada do
   jogo no repositório), o console, a toolchain e o deploy. Use o deste repositório como modelo.
3. Três agentes de estudo (seção 4) e `docs/<alvo>/pesquisa/`.
4. F0: sonda no console (toolchain, log em arquivo, filtro de exceção com `Iar`/`Lr`, FPU,
   memória, nome e ícone). Os resultados entram nas decisões.
5. Se a origem é little-endian: a F1 deste repositório quase inteira se reaproveita
   (`headless.py`, `rastreio.c`, `layout.py`, `memdiff.py`, `tipos.py`). O que muda por jogo são
   o alocador (magic dos blocos no `memdiff`), o ponto de entrada da luta ou da demo de teste e
   onde o jogo lê arquivos (`--wrap` da função de leitura e da descompressão).
6. Antes de cada etapa grande, um agente revisor (seção 4).
7. Cada aprendizado novo entra neste guia no mesmo commit da correção.

- **Shenlong (9c-4): dinheiro continua livre com tudo desbloqueado.** `Shen_IsOwned` e
  `ShenCfm_IsOwned` devolvem zero para `SHEN_WISH_MONEY`; todos os três dragões têm esse desejo na primeira
  posição. Não é necessário alterar o sorteio nem os desbloqueios. O passo de teste `libera desejo` só zera
  `SaveData.money` no menu principal, com `so_teste` (permissão de desbloqueio e cartão vazio no início),
  deixando espaço para os prêmios. O dragão 1 do roteiro concede três vezes 5.000 e chega a `ShenSave_Init`.
  Como no DcSave, o McFlow abre as duas perguntas em Não: espere 12 e 13 e aperte ESQUERDA antes do X em cada
  uma. Só X recusa salvar, vai ao estado 18 e nunca chega ao 13. As esferas são os bits de um s32 em +8 do save:
  confira `s32 8 0`, não um byte desse número, que muda de posição na PPC.

- **Simbolização local dos roteiros (9c-4).** O host exportava `DEBUGINFOD_URLS=https://debuginfod.ubuntu.com`,
  e o `llvm-symbolizer` ficou parado na rede ao gerar o mapa da Referência, embora a build tivesse DWARF.
  O pai e o filho estavam em espera, sem gastar CPU, e o simbolizador tinha um socket aberto. O `roteiros.sh`
  agora exporta `DEBUGINFOD_URLS=` para os filhos: usa apenas o executável e o DWARF locais. Uma rodada
  interrompida por essa espera não conta como aprovação e precisa ser refeita.

- **Referência (9c-4): a memória exige duas provas além dos conversores.** O esqueleto reserva só quatro
  ponteiros para `gCharRefState`, mas `CharRef_Init` grava nove: os cinco seguintes ocupam nomes de globais
  do Ultimate Battle. Confirme os nove endereços de handlers e a posição dos símbolos nas duas builds antes
  de usar a visão sobreposta, sem liberar toda a faixa de ponteiros. `ChrView_Init` também aloca dois buffers
  de 0xCE000 e só zera a primeira palavra: sem `ChrView_Show`, o restante não foi inicializado. Só fica fora
  da comparação com trabalho vivo e dono provado, tela 60, estado inativo, slot size 0/id -1, buffer vivo
  apontado pelo slot e primeira palavra zero nas duas. `menus-ref.md`, seção 6, registra valores e limites.
  Não trate esses restos como conteúdo convertido nem aumente uma tolerância genérica pelo tamanho.
- **Consulta de processos ao iniciar roteiros.** Grave o script de conferência e o execute em outra chamada.
  Se o mesmo `bash -c` contém o texto `roteiros.sh` ao criar um script e depois o executa, `pgrep -af` encontra
  o próprio shell pai e a proteção recusa começar. Isso não indica outro emulador; mantenha a proteção e separe
  a gravação do script da chamada que o executa.
- **ShenWish copiado inteiro (9c-4).** A x86r instrumenta `*destino = *origem` de uma struct de oito bytes
  com `__asan_loadN_noabort(N=8)`, mesmo que gere dois `mov` de 32 bits. `ShenList_Fill` copia id e kind
  assim; a PPC tem dois `lwz` e dois `stw`, sem trocar as metades. Não mude o conversor para u64 por causa
  do mapa. Prove a cópia nas duas arquiteturas e limite a explicação às posições e ao leitor alcançados,
  com testes que recusem outro leitor e uma lista de PCs cheia. Prova e limites em `menus-ref.md`, seção 7.
- **Shenlong não avança da carga sem os modelos dos atores (9c-4).** Os ids 0xD3C/0xD3D/0xD45 e
  0xD46/0xD47 são slots file[0] de `BtlRes_Request` usados por `BtlObj_Create`, no mesmo formato de 252
  entradas dos personagens. Eram exceções antigas do rastreio, sem conversor, e a PPC ficava no vblank 3.000.
  O conversor `personagem` já cobre os cinco inteiros. Associá-los à tabela de faixas resolve a carga sem
  trocar o sorteio, simular a cena ou mudar o jogo. Prova dos leitores e cobertura em `menus-ref.md`, seção 8.
- **Shenlong: a lista também aponta para a pilha.** Além de owner e overArg do filme, o `prev` do primeiro
  nó e o `next` do último apontam para a cabeça em `Shen_Run.work.list`. O comparador prova os seis nós,
  a raiz e os 19 owners, calcula a cabeça como owner + 0x370 e as caixas como owner + 0xE4 + k*0x8C.
  Só esses valores nativos correspondentes recebem normalização. A cena também produz 48 palavras de
  cor `3C 3C 3C 80` por buffer da GPU, o erro conhecido da F5, antes de qualquer luta. A exceção é só
  na tela 70 e com teto 48, sem liberar o teto da luta nas outras telas. `menus-ref.md`, seção 9. A F5, etapa 4,
  corrigiu essas cores e retirou a exceção (`plano/F5/04.md`).

- **Imagens compostas do Shenlong (9c-4).** A lista e a recompensa são desenhadas sobre a cena 3D do
  dragão. Nas duas capturas dos mesmos quadros as builds diferiram em 40.950 e 27.650 pixels; a cena usa
  o motor da luta, com o erro de cores da F5 visto também na memória dos pacotes. Pela exceção da tarefa,
  essas duas imagens ficam para a F5. O roteiro confere saldo 0 e 5.000 no lugar das marcas, conservando
  os quadros, a cena executada e sua memória. O modo 71 continua nas imagens. Não use uma tolerância de
  pixels nem apresente a imagem composta como prova da UI sobreposta: ela também fica sem essa prova.
  **F5, etapa 4:** com as cores dos efeitos corrigidas, as duas saíram idênticas e as marcas voltaram ao roteiro
  (`plano/F5/04.md`): a diferença era a cor invertida dos efeitos, não outra causa da VU1.


### Memória da luta na F5, etapa 5

- **Um tamanho de alocação não identifica seus elementos.** `BtlPool` reserva uma arena, mas também entrega
  blocos pelo heap no slot 8. O testemunho de cada build registra slot, geração (reinício), ordem, endereço,
  tamanho e PC do dono. Compare os testemunhos e confira cursores/capacidades no dump antes de aplicar tipos.
  Resolva a PC por `addr2line`, incluindo a função interna: o clang incorpora `EftHitArena_Init` em
  `EftHit_Init`, enquanto o GCC mantém a chamada. O nome pelo símbolo externo sozinho acusa um dono falso.
- **A vista do header pode ser parcial, mesmo com sizeof conhecido.** Os trabalhos de 0x2000 dos slots dos
  lutadores usam a classe ativa; `EftEmit_LoadSet` completa as vistas parciais pelo `EftSet`. Os recursos do
  disco juntam `EftODiscRes` e a fila do `EftDiscMgr`. `EftRibbon_SetTexPair` grava dois u64 por entrada,
  embora outra vista os declare como `Vec4`. O tipo do leitor completa a vista, sem afrouxar a comparação.
- **Lista livre não é conteúdo vivo.** Corpos rígidos liberados, tarefas, partículas e formas de colisão
  conservam dados antigos. Confira nas duas memórias os links, índices, contagens e dono antes de excluir
  seus conteúdos. Um `w` sem inicialização só sai quando o consumidor usa xyz e remonta w: a aura faz
  `Vec3_Copy` no offset e força `pos.w=1`; as correntes usam só `BObj.push.xyz`. Argumentos copiados
  carregam enchimento de pilha: os pad3C de partícula/billboard e o fim do argumento de `EftAnimPart`
  não têm leitor. As coordenadas, cores e números ao lado continuam comparados.
- **Não confunda ordem de bytes com a libm já conhecida.** A concessão da F4 de até 64 ULP para as direções
  de `EftGlow_BuildTables` fica nos campos y/z produzidos por cosf/sinf, com código de tipo próprio e
  contagem `libm-host`. Sai o teto genérico da arena; nenhum outro float ganha essa concessão.
- **Duas declarações do mesmo trabalho: compare pela união, nunca escolha uma.** (F7, a transformação) O trabalho
  de 0x4C0 bytes da tarefa de disco é `EftODisc` para `EftDisc_Init`/`Update` e `EftDisc` para os outros seis
  callbacks; o `memoria_luta.py` recusava as duas e o fim da luta não chegou a ser julgado. `uniao_vistas` junta as
  marcações: cada campo de uma cai inteiro sobre opacos (0xFE) da outra ou é o mesmo campo; largura ou tipo
  diferente recusa. O negativo é um campo que as duas tipam igual virando dois u16.
- **A cópia por valor de um argumento leva o lixo da pilha junto, e cada build tem o seu.** O `FxHitArg2` de
  `BtlFx_FireKiBlast` não grava `unk40` nem `unk42`, e o disco copia os 0x50 bytes; os leitores (a vista
  `EftHitAtk` de 0x34 bytes e os callbacks até +0x2B) nunca passam de +0x33. `sem_leitor` aceita
  `(deslocamento, bytes)`, para deixar comparado o byte gravado no meio (+0x41).
- **Buffer fixo reaproveitado guarda o resto do arquivo anterior.** Os três buffers do slot fixo do lutador
  (modelo 0xCE000, anim0 0x160800, anim1 0xCE800) são zerados no `BtlObj_Init` e recarregados no lugar pela troca de
  forma; um arquivo menor deixa depois dele o fim do maior, já convertido e com os campos que o jogo gravou. O
  `memdiff.py` confere essa cauda pelas marcas do arquivo anterior (achado pelo conteúdo da x86 só naquele trecho, em
  camadas) e exige o resto depois dele igual byte a byte. Uma linha de `CLASSES_CONHECIDAS` com teto teria aceitado
  as 15.514 palavras sem provar nada. Voltará em toda troca para um arquivo menor.
- **A "libm do host" entre a x86 e a PPC era a dobra de constantes do clang.** As duas builds usam a mesma newlib do
  PS2 em float por software; o clang da x86 desenrolou o laço do `EftGlow_BuildTables` e calculou o `tbl` na
  compilação, ao mais próximo, enquanto o GCC da PPC e o executável do PS2 o calculam em execução, truncando a soma.
  Antes de aceitar ULP entre as builds, procure a conta no objeto de cada uma (as chamadas `__addsf3`/`__mulsf3`/
  `__divsf3`/`__floatsisf` da função) e no executável original. A chave `BT3_SEM_DOBRA=1` do `headless.py`
  (`-frounding-math`) tira a dobra: o perfil da x86 sai igual ao da PPC nas 80 palavras
  (`docs/x360/pesquisa/06-libm.md`).
- **A fonte do menu mede também o cabeçalho de sprites.** Itens negativos chamam `Font_GetWidth` sobre
  o count u32 da folha. O ramo big-endian de `BtlMenu_GetWidth` reconstitui as duas metades como u16
  temporários; converter o cabeçalho como texto estragaria a relocação. As posições do `--mapa` têm
  leitores conferidos. Uma atribuição de `EftOColor` é cópia de quatro bytes: a nova coluna pcc do
  rastreio guarda a PC da cópia, inclusive quando nenhum byte teve uso numérico posterior.
- **Arquivo convertido pode receber números depois da carga.** A seção 8 do `00004.bin`, folha dos ícones,
  é usada pela HUD como `HudCRes`: `HudRes_UploadTex` grava mark como s32. A marcação desse trecho usa
  a variante HUD de `Conv_TexFile`; o antigo mapa de bytes falha quando mark fica 1.
- **Dump de memória não precisa repetir o fim da luta.** `BT3_MEMORIA_SAIR=1` no teste termina logo após
  gravar o dump e o testemunho no vblank pedido. Só as rodadas próprias de memória das telas/pontos usam
  essa saída; a rodada que compara rastro, arquivos e luta completa continua até o fim do roteiro.

- **O detalhe de continuação do mapa tem uma terceira forma.** Uma metade dentro de um u32 marcado
  aparece como marca 128 e "no meio de outro número", somada a "não trocadas". O `roteiros.py conv`
  precisa guardar esse detalhe antes de consultar `LARGURA_CONHECIDA`; só reconhecer "outra largura"
  e "tratou como byte" rejeitava as duas posições do HUD mesmo com o leitor correto registrado.
  A forma nova continua exigindo posição, largura e leitores da entrada específica, sem aceitar o resto.

- **Marca de carga não garante arena criada.** Em `f5_treino`, o ponto 4166 ainda tem zero subalocações
  de `BtlPool`, embora os pools GSC já existam. Combate 4560 e técnica 4722 têm 350. Preserve os pontos
  acordados e registre a vida útil observada, sem declarar uma arena viva só pelo nome da marca.
- **Existir o arquivo não significa terminar o veredito.** O redirecionamento cria `memoria.txt` antes
  de o julgador escrever. Um acompanhamento em paralelo deve aguardar a linha final `memória igual`
  ou `memória diferente`; ler o arquivo recém-criado causou uma recusa de relatório vazio, com o
  resultado oficial correto logo depois. A prova faltante foi rodada sobre o relatório fechado.
- **Hash precoce exige conferir o rastro anterior.** Repetir `historia_novo` sobre um cartão já criado
  muda o boot; um `BT3_MEMORIA_SAIR` anterior ao prazo do roteiro pode sair com 0 no fluxo errado.
  Apague apenas os cartões gerados da própria sonda e seus produtos antigos, confirme o início GSC
  e o evento esperado antes de aceitar o dump e exija os estados vivos que a prova pretende alcançar.
- **Teste reinício com reutilização do endereço.** O contrato de `x360_memoria.o`, ligado ao objeto
  real da build, conferiu geração 1 após reset e reutilização, remoção no free do slot 8, fim vazio e
  nova inicialização em geração 0 nas duas arquiteturas. Tamanho inválido aciona a falha do testemunho.
- **O pgrep pode encontrar o próprio comando inline.** Ao criar e executar no mesmo `bash -c` um
  controlador cujo texto contém `qemu` ou `roteiros`, a busca encontra esse bash. Confira os PIDs e
  os comandos completos; execute o controlador por arquivo em outra chamada, mantendo a regra de
  um emulador por vez. Não trate uma linha do shell como um segundo emulador real.

### Menus 3D na F5, etapa 9 (o `ChrView` e o Shenlong)

- **A cena de menu não é a luta.** `BtlScene_Init(8)` (no `ChrView_Init` e no `ShenScene_Init`) monta o `BtlPool`, o
  `EftHit` e a câmera de efeitos, mas não cria o gerente da aura (`EftAuraMgr_Init` é uma tarefa da luta) nem o `BtlCam`
  (o `ChrView` não cria câmera nenhuma; o Shenlong cria só a `DemoCam`, pelo `DemoCam_Init`). O `memoria_luta.py` que
  exigia dono para tudo recusava as duas telas com "gerente da aura sem dono" e "câmera demo sem gerente de câmeras":
  a recusa certa de um dado que não existe é o ponteiro nulo **nas duas builds** mais a prova de que nenhuma
  subalocação do gerente (`EftAura*`) está viva; a `DemoCam` sozinha é tipada como na luta. Visto falhando: um
  ponteiro da aura só na x86, e o teste de subalocação trocado por um dono que existe (`EftHit`).
- **O buffer de modelo do `ChrView` tem duas vidas.** `ChrView_Init` aloca dois buffers de 0xCE000 e grava só a primeira
  palavra (o resto nunca foi escrito: o `memdiff.py` o excluía pelo `contexto_charref` com o `ChrView` parado). Com o
  modelo aberto (`loading` 0, `stageOn` e `visible` 1, `cur` o slot que recebeu o arquivo, com tamanho e id de modelo
  `0x590 + chara * 10 + traje`) o slot do modelo é conteúdo vivo, conferido pelas marcas do arquivo (`01423.bin`), e só
  o **outro** slot segue como não inicializado. Qualquer outro estado do `ChrView` volta a comparar tudo.
- **`ponteiro-port` no cenário.** Com o `ChrView` desenhando, 22 palavras dos blocos do cenário de fundo (`00406.bin`:
  ponteiros para `gStgDepthTint`, `gGfxDepthFog`, `D_002BF6B0`...) valem endereços diferentes nas duas builds, ambos
  dentro da imagem: é a classe `ponteiro-port` do `memdiff.py` (não é classe suspeita, não leva teto).
- **Girar o modelo é um passo do roteiro.** `gira LX LY N` inclina o direcional esquerdo (o `OrbitCam_Update` lê
  `gPad[0].gameLeft` com zona morta de 50). A tela do visualizador é a pseudo-tela 600 (`roteiro.c`: Referência com
  `CharRef.state` na carga ou no modelo), entra em `TELAS_MEM` e `TELAS_IMG`, e o `TELAS_MEM_ARQUIVOS` exige o
  arquivo do modelo vivo e conforme (`fora-do-formato 0`). O `IMAGENS_DISTINTAS` recusa o modelo girado igual ao
  aberto (um `gira` que não girou daria duas imagens idênticas nas duas builds, e a comparação passaria).

### A gravação da VU1 na F5, etapa 8 (o perfil no WSL, `plano/F5/08.md`)

- **As builds de teste não rodavam o caminho do 360.** Sem janela o GS rasteriza por software e a VU1 roda pelo
  interpretador: `hle_program*` e `GsGpu_DrawVu0/4/6` (o que o `GsVu1_Call` faz no console) nunca executavam no WSL, e
  qualquer mudança nelas só podia ser conferida compilando. A `headless.py --gpu` liga o GS em modo gpu com um
  backend falso que só guarda a lista do quadro e faz o hash dela por seção: com isso o `gs_draw.c` de verdade é medido
  e provado. A prova de uma otimização é a lista igual quadro a quadro (`vu1_perfil.sh lista` e `compara`) na mesma
  arquitetura, antes e depois; entre x86 e PPC compare só as seções da VU1 (`SECOES=2,4,5,6`), porque 1/16 de pixel
  de um sprite de CPU difere em 11 quadros do `f5_duelo` entre as duas (já era assim).
- **Um verificador de lista só vale visto falhando**: a otimização foi estragada de propósito (a tabela sem olhar a
  época) e a lista saiu diferente em 8.358 de 8.380 quadros, com o hash do jogo mudado.
- **A contagem de instruções no `qemu-ppc` é uns 15 a 20 vezes mais lenta que a corrida normal (e o `-dfilter` só
  corta o que se imprime, não o custo de seguir cada bloco.** O filtro tem de listar só o que roda na janela:
  qualquer função que o jogo também chama antes dela (libc, `Gs_Gif`, `GsVu1_UnpackWords`, `GsGpu_FrameEnd`) enche o
  log de centenas de milhões de linhas e a rodada passa de uma hora sem chegar à janela (quatro tentativas assim). A
  saída certa: pular as chamadas da VU1 e os desenhos de CPU até o quadro A (`BT3_PERFIL_JANELA=A,B`, que sai em B),
  `-one-insn-per-tb` com `-D` numa FIFO e um `awk` que conta por endereço sem guardar o log, e o filtro gerado do
  `.map` (`vu1_perfil.py faixas`). O que fica de fora (libc, hash de página) entra na estimativa por contas.
- **A `texture_get` entra em linha na `draw_state`**: a parte que decodifica uma textura nova (rara em regime, mas a
  janela parte do zero e decodifica as 63 da luta) vale 75% das instruções da janela. O `vu1_perfil.py ppc` separa pela
  linha do `addr2line` (o fonte tem de ser o da build, `--fonte`), senão o "maior custo" é falso.
- **Cada rodada pede o save vazio**: a rodada que reaproveita o save da anterior para em "4000 quadros sem mcflow
  10". Cada rodada usa um `BT3_SAVES` novo. A `ppcg` pede a x86 normal do mesmo carimbo (o carimbo inclui o hash do
  diff): refaça a x86 antes da PPC a cada mudança.
- **Amostragem de programa**: `setitimer` e o relógio de CPU só disparam a cada uns 4 ms neste kernel (5 mil amostras
  em 20 s); `timer_create` com `CLOCK_MONOTONIC` e sinal dá 100 mil.
- **O hash de página custa mais que o pedido dele.** 107 milhões de pedidos para 1,4 milhão de recálculos, e os
  recálculos (8 KB cada, 351 por quadro de luta) são o laço quente; só 21% deles dão o hash antigo. Cortar os pedidos
  (cache por `t0` com época) rendeu 7% na x86 e uns 13% das instruções; o recálculo só cai com outro algoritmo ou
  menos páginas, e isso se decide com a medida do console (`tempo por quadro: gravação`).

### Os logs do console travavam o jogo (F5, etapa 8, `plano/F5/08.md`, "Os logs e os engasgos")

- **No FATX do HD, `WriteFile` + `FlushFileBuffers` custa uns 30 ms por linha, e o diário de antes pagava isso dentro da
  thread do jogo.** O relatório do backend (8 a 12 linhas a cada 60 quadros) era um quadro de 200 a 430 ms por segundo,
  e os "19 a 20 ms de média nos menus" eram esse quadro dividido pelos 60: tirado ele, a média dos outros quadros era
  16,6 ms. O custo ficou escondido nas rodadas de desempenho da F5 porque o medidor era o próprio log. **Antes de otimizar a
  lógica, tire o pior quadro de cada trecho da média**: se o resto está no tempo do vblank, o problema é um evento
  periódico, e o periódico mais provável é o que o próprio medidor grava (`picos_log.py`).
- **Onde o medidor mede muda o que ele vê.** O `frame_end` lê o relógio do quadro antes de escrever o relatório, então o
  custo da escrita cai no quadro seguinte e aparece como "pior quadro" do trecho seguinte: o pico de 360 ms sai
  deslocado de um quadro do relatório que o causou, e o primeiro trecho (sem relatório antes) não tem pico.
- **Diário no console: anel em memória, thread escritora de baixa prioridade em outro núcleo, `FlushFileBuffers` por
  lote, e descarga síncrona só no filtro de exceção e na saída.** A regra "numa queda o que foi escrito está no disco"
  vale para a queda com exceção (o filtro chama `Diario_Descarregar`); para um travamento sem exceção ela passa a valer
  até a idade do último flush (250 ms). Mantenha a chave que volta ao jeito síncrono (`BT3_LOG_SINCRONO`): é o que
  permite medir um contra o outro com a mesma build. O hiddriver (`referencias_log`) foi o modelo; o CollectionUI faz
  como o 360 fazia, e aguenta porque não tem lógica pesada por quadro.
- **O arquivo "c" da CRT (`output.txt`) também é um flush.** Cada `fflush` de um arquivo aberto com "c" chama
  `FlushFileBuffers` (também vazio); o `printf` do port dava um por chamada, e o vblank um por quadro. O commit passou
  para o gancho da thread do diário.
- **Um arquivo de log que o jogo grava por quadro (`hash.txt`) tem de ser opt-in no console**: ele estende o arquivo do
  FATX na thread do jogo, e a comparação que ele servia (F2) é coberta pela F1 (decisão 17).
- **O diário vale uma bateria de teste no Linux**, mesmo sem o compilador do 360: uma API de brinquedo sobre pthreads
  pega a emenda do anel, a ordem e o anel cheio (`teste_diario.sh`). Os laços do teste precisam de limite de tempo: um mutante
  que paga o disco por linha levaria minutos (ou travaria) sem ele.

### A gravação do GS numa thread (F5, etapa 8, degrau 1, `plano/F5/08-threads.md`)

- **O detector de corrida não vê tudo; a lista quadro a quadro vê.** Sem a espera do `sceGsSyncPath` 3.316 quadros saíram diferentes e
  nenhuma linha `race:`. A prova de uma divisão em threads é a lista igual à da build sem thread (`divergencias.py`), não a falta de aviso do detector.
- **Atrasar a thread de gravação de propósito (`BT3_GS_ATRASO_US`) é o que dá chance a uma espera que falta de aparecer.** Com a gravação
  mais lenta que o jogo, o jogo chega ao ponto sem espera com a lista ainda em andamento; as provas negativas desta etapa usaram 5 ms.
  (Não se mediu o mesmo estrago com 0 ms.)
- **O jogo refaz pacotes persistentes na lógica do quadro seguinte, antes de qualquer espera do PS2.** O CLUT em tempo de execução
  (`GfxClut_InitPacket`, REF de 73 quadwords) só se cobre copiando o dado na entrega; os REF pequenos da lista (até 128 quadwords, uns 200 KB por quadro) se copiam todos.
- **A saída de uma thread com `atexit`: o resumo do backend falso rodava antes da drenagem** (o `atexit` do backend é registrado depois, no primeiro
  `GsVu1_Call`) e saía com um quadro a menos e o hash do jogo diferente. O resumo espera a thread (`Port_GsEspera`, referência fraca).
- **Nunca restaurar um arquivo de teste com `git checkout` com trabalho sem commit nele.** Uma prova negativa (estragar uma linha e
  restaurar) apagou três arquivos de trabalho não commitados; commite antes de estragar. E uma sabotagem por `sed`/`python` que não casa o texto
  passa em silêncio como "a prova não viu falhar": confira com `assert` que a troca aconteceu (a primeira da espera do `ADXF_ReadNw` não casava por uma linha em branco).
- **Uma queda do WSL no meio de uma prova negativa deixa a sabotagem no arquivo.** Depois de uma queda, `git diff` antes de tudo.
- **Gravação e dispositivo de uma thread só.** O que o frontend faz ao gravar (textura, alvo, shader) é D3D: o canal da GIF (o clear do quadro) também grava, então
  vai para a thread de gravação como trabalho que o jogo espera; no 360 isso evita criar recurso fora da thread dona.
- **O `environment.txt` de uma rodada de menus começa com `-BT3_DEMO`.** A build sem janela liga a luta de demonstração por padrão
  (`posix360.c`); sem a linha, o jogo abre direto na demo e sai com a tela verde. Copiar o bloco de uma nota antiga sem ela custou uma abertura.
- **Medição de tempo fina custa no Xenon o que não custa na x86.** A medição por família da gravação (umas 24 mil leituras do
  `mftb` por quadro) custou uns 3 ms da luta no console (39,3 contra 36,2 ms). Compare desempenho sempre com a medição desligada
  nos dois lados (`BT3_TEMPOS=0`) e ligue-a só para o rateio. E um corte que tira contas pode não render no Xenon se o laço espera
  a memória: o envio PSMCT32 caiu 38% na x86 e quase nada no console.
- **Medir a luta pela janela de passos, não pela média dos trechos de 60 quadros.** Na rodada do degrau 2 a média dos trechos com
  lutadores deu 49 ms e quase descartou o ganho; a mediana da janela (`passos: janela ... trabalho p50`, fechada pela pausa) deu
  38,4 ms. Os trechos misturam a pausa e as cenas paradas. E sair pela pausa com uns 3 s de espera, para a janela fechar.
- **Tela preta depois das logos, com o jogo vivo, é o filme de abertura:** o 360 ainda não desenha os filmes (contados, não
  desenhados, `gs_d3d.cpp`) e ele dura uns dois minutos. START o pula. Na rodada da etapa 2 do degrau 2 pareceu trava e custou uma
  abertura; o sinal no log é um desenho por quadro com o resto idêntico à rodada anterior.
- **Área estática que recebe dados de quadword: alinhe pelo tipo, não por `aligned`.** O `uint8_t sCopia[]` da cópia dos REF não tinha
  alinhamento garantido no `cl` (o `Gs_Gif` lê em 8 bytes; no Xenon o não alinhado pode falhar). E o `__attribute__((aligned(N)))` não passa
  no `c89.py` antigo num fonte com acentos (a posição do `clang` é em bytes, o texto em caracteres: "aligned sem valor", corrigido
  depois, seção 6); um vetor de `uint64_t` resolve.

### A divisão entre gravação e desenho (F5, etapa 8, degrau 2, etapa 3, `plano/F5/08-degrau2.md`)

- **O `c89.py` conta as posições do AST em caracteres e o `clang` em bytes: todo literal de string com acento desloca as
  reescritas que vêm depois no mesmo fonte.** Não é só o `aligned` do degrau 1: seis mensagens novas com acento no `gs_draw.c`
  puseram o `{` da declaração depois de comando do `GsGpu_FrameEnd` nove caracteres adiante (`uint64_t { t0 = ...`) e o `cl`
  recusou o fonte. Os comentários não contam (o `clang -E` os tira). Nos fontes que o `c89.py` prepara, acento em string vai por
  escape octal (`"divis\303\243o"`), ou a mensagem sai sem acento (até o `c89.py` passar a trabalhar em bytes, `72c13bc`,
  na mesma época; com ele o escape deixa de ser preciso). Um deslocamento que ainda compile seria um erro silencioso:
  depois de mexer em string de um desses fontes, olhe o `.c` gerado em `build/x360/f2/c89` perto das reescritas.
- **Na build sem janela, símbolo que não existe vira stub, e escrever nele cai.** O `gGsVu1Ms` só existe no 360 (`gs_vu1.c`,
  `#ifdef PORT_X360`); a entrega o zerava e a `x86gv` caiu no primeiro quadro, com o ligador calado. O sinal é a contagem de
  stubs subir (104 para 105): compare a linha `N stubs` do `headless.py` com a de antes a cada build.
- **A prova de uma fila de liberação precisa de liberação que a use.** Nos dois roteiros nenhuma textura solta é do quadro que o
  desenho ainda desenha (no `f5_treino`, nenhum pedido de soltar): soltar sem a fila passa limpo. Com o cache pequeno de
  propósito (`BT3_GS_TEX_MAX=256`, só nas builds `--gpu`) a varredura solta texturas do quadro anterior, e a sabotagem aparece
  como milhares de desenhos com textura já solta.
- **Na divisão, o atraso que mostra a corrida é o do desenho, não o da gravação.** A entrega sem a cópia e o `cleared` ligado pelo
  desenho saíram limpos sem atraso (o desenho do falso termina antes de a gravação chegar lá); com `BT3_GS_DESENHO_ATRASO_US`
  de 5 ou 20 ms, falharam. Cada prova negativa de uma thread nova precisa da chave que atrasa essa thread.
- **No WSL, processo deixado por `nohup ... &` dentro do `wsl -- bash -s` morre quando a sessão do ssh fecha.** Use
  `setsid nohup ... < /dev/null &` (ou um serviço). E `git fetch BUNDLE ramo:ramo` recusa o ramo que está em uso: `git fetch
  BUNDLE ramo && git reset --hard FETCH_HEAD`, só com a árvore limpa.
- **Antes de mandar commit novo ao WSL, `pgrep` pelos trabalhos do anterior.** Um `reset --hard` e uma build nova no meio de uma
  rodada põem dois emuladores juntos e podem trocar o binário de uma rodada em andamento; custou refazer a última da matriz.
- **Linha de log que um verificador lê sai numa escrita só, sobretudo quando outra thread escreve no mesmo arquivo.** A linha
  `gpu_falso: quadro N` saía em nove `fprintf` no `stderr` sem buffer; com a divisão quem a escreve é a thread de desenho, e na
  PPC a do jogo escreve ao mesmo tempo as linhas `LEU arquivo` (`BT3_LEU=1`, que a x86 não tem) no mesmo arquivo. Uma `LEU` no
  meio da linha a cortava: o `divergencias.py` via quadros faltando e quadros "com a lista diferente", e a PPC parecia ter uma
  corrida que a x86 não tinha. Antes de caçar corrida no código, compare o hash da lista (o campo do começo da linha, que sai
  inteiro) e procure texto de outra linha no meio (`grep -c '.LEU '`): aqui os dois bastaram. Monte a linha num buffer e escreva
  com um `fputs`; o verificador passou a contar as linhas misturadas e a falhar com elas.
- **A build `ppcg` (`headless.py --alvo ppc --gpu`) pede a x86 plana do mesmo commit pronta antes** (o mapa das tabelas sai dos
  `.i` dela): num script que leva commit novo ao WSL, a x86 vem primeiro, ou ele para na build com "a build x86 é de outra origem".

### A thread de desenho no 360 (F5, etapa 8, degrau 2, etapa 4, `plano/F5/08-degrau2.md`)

- **Não edite fonte com o `build_f2.sh` rodando.** O passo 1 (`c89.py`) lê os fontes e o carimbo (`commit diff:sha1`) guarda a
  diferença daquele instante; uma correção feita no meio da build ficou fora do `.xex` e a build teve de ser refeita. Para
  conferir que uma build é de um estado, compare o carimbo da linha 2 do `build_f2.log` com o do estado (ou faça o commit antes).
- **Thread ociosa que faz trabalho próprio precisa de um estado de ocupada que quem posta trabalho espera.** O desenho ocioso do
  360 repete o último quadro sozinho (a Guide); o primeiro `desenho_init` punha o pedido de init (`sDesTem = 3`) sem esperar, e
  uma repetição em andamento (`sDesTem = 2`) o apagava ao terminar (`sDesTem = 0`): o init "falhava" sem ter rodado. Achado na
  revisão, antes de rodar. Regra: todo ponto que posta trabalho espera o estado livre (0) sob a mesma trava, como a entrega já
  fazia.
- **No 360, a decisão de dividir vem antes do init do backend.** O init pega o dispositivo (`AcquireThreadOwnership`) e só a
  dona o chama: com o desenho numa terceira thread, o init tem de rodar nela, então a thread nasce antes e a gravação espera o
  init por um trabalho dela. No PC e no falso a ordem de antes não muda nada (a divisão segue no fim do `GsGpu_Init`).
- **Para dividir um backend em duas threads, um ponto de troca com o outro lado parado vale mais que travas por campo.** No
  `gs_d3d.cpp`, tudo o que passa da gravação para o desenho (as texturas das vagas por versão, a conta da VU1, os contadores do
  log) passa na entrega, com o desenho esperando; o resto tem dono único, e o que os dois mexem de verdade (os bytes pendentes)
  é atômico. O inventário campo a campo (`08-degrau2.md`, seções 1 e 2) é o que mostra quais campos sobram para esse ponto.

### O perfil da thread de gravação no WSL (F5, etapa 8, `plano/F5/08-gravacao.md`)

- **O `perf` do WSL (`/usr/lib/linux-tools/6.18.54.1-microsoft-standard-WSL2/bin/perf`) não tem unwinder** (feito sem libdw e
  sem libunwind): `--call-graph dwarf` grava dezenas de MB e não desenrola nada. E o `perf report` não resolve os símbolos da
  x86 de teste (estática, i386, ligada em `0x20000000`): mostra deslocamentos. O caminho que deu certo: `perf script -F tid,ip`
  e o `addr2line -a -f -i` sobre os endereços (somando `0x20000000` aos que vierem abaixo dele); para pilha, uma cópia da build
  com `-fno-omit-frame-pointer` (uma cópia do `headless.py` fora do git, pasta própria) e `--call-graph fp`. A primeira rodada,
  com `dwarf`, se perdeu.
- **Com frame pointer, a folha sem quadro perde o chamador**: o `memcpy` da libc não monta quadro, então a pilha pula para o
  chamador do chamador. A **linha** do endereço de retorno diz qual chamada era (`run_chain:1821` é o `GsGpu_FrameEnd`, logo a
  entrega). E o frame pointer **infla os laços quentes** no i386 (o `transfer_data` foi de 20% para 31%): a build com pilha só
  reparte; as porcentagens vêm da build normal.
- **O clang `-O2 -g` não dá ao `addr2line -i` o nome da função em linha** (`transfer_data` dentro do `Gs_Gif`, `texture_get`
  dentro do `draw_state`), só as linhas: classifique pela faixa de linhas do fonte.
- **Cortar o perfil num trecho do roteiro**: `perf record ... --control fifo:ctl,ack -D -1` e um leitor da saída do binário (com
  `stdbuf -oL`) que escreve `enable` numa linha do roteiro (`roteiro: seq 3`, o combate) e `disable` noutra (`roteiro: seq 4`);
  `/proc/PID/task/*/stat` nas duas pontas dá a CPU de cada thread na janela.
- **`nohup setsid` numa sessão `wsl` aberta pelo ssh morre quando a sessão fecha**: a rodada tem de manter o ssh aberto (rodá-la
  em segundo plano do lado de cá).
- **O log do console na janela do `passos` fica mudo** (`log_quadros` volta cedo com `Passos_Medindo()`), e a `entrega média`
  do `gs: divisão` é cumulativa desde o boot: o valor de um trecho sai da diferença das somas (média × retratos).

### Cortes e medição na gravação (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 7)

- **Não alargar uma cópia de 4 para 8 bytes em código que roda no Xenon sem provar o alinhamento da origem.** O envio PSMCT32
  em grupos saiu primeiro com quatro `memcpy` de 8 bytes; o pacote do jogo é alinhado a 16, mas o grupo começa num pixel que
  pode ser ímpar, e uma leitura de 8 bytes alinhada a 4 no Xenon pode cair numa exceção de alinhamento. Custou parar o serviço
  de provas já disparado e refazer o commit. O ganho do corte era a consulta de tabela por pixel, não a largura da cópia.
- **Medir por evento custa o relógio vezes os eventos.** A linha por família lê o relógio umas 24 mil vezes por quadro de
  luta (o `Unpack` roda uns 7 mil vezes, a VU1 uns 4 mil). Na x86 do WSL, com o `clock_gettime` do vDSO, isso já é 10% do tempo
  da rodada; na PPC do `qemu` cada leitura é uma chamada de sistema emulada e a rodada das listas da `ppcg` dobrou (121 para
  232 s). No 360 o certo é o `mftb` em linha: o `cl` aceita `uint64_t __mftb();` declarado à mão (o mesmo do
  `ppcintrinsics.h`) e emite uma instrução, sem símbolo no `default.map`; o `clang` do `c89.py` (alvo `powerpc`) aceita a
  declaração. Fora do 360 a medição fica desligada por padrão (`BT3_TEMPOS=1` liga).
- **Toda medida nova vista medindo o que se põe nela**: 5 us de espera ativa em cada envio subiram o envio da linha em 1,33 ms
  por quadro, com 274 envios por quadro (o esperado era 1,37).
- **Uma sabotagem pode passar num roteiro e falhar no outro.** A memória do `clut_texture` sem a geração das páginas deu 0
  quadros diferentes no `f5_treino` (nenhuma tabela reescrita no mesmo `cbp`) e 3.416 no `f5_duelo`: rode a prova negativa nos
  dois roteiros, não num só.
- **Uma mudança só no 360 depois das provas do WSL**: confira com `gcc -E` (nas definições da `x86gv` e da `ppcg`) que o
  pré-processado das fontes não mudou fora do 360; se não mudou, as provas valem sem refazer as rodadas.

### A entrega sem cópia (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 8)

- **Confira no código o contador que a tarefa cita antes de pô-lo no roteiro do console.** O "sem espaço" do log do `gs_d3d`
  parecia ser o desenho que não cabe nas listas do `gs_draw.c`; não é: lá o desenho que não cabe volta sem gravar e sem contar,
  e o "sem espaço" do `gs_d3d` é dos buffers da VU1 dele e do cache de texturas. O sinal de lista cheia é o `CHEIO` da linha
  `buffers, o maior quadro do trecho`.
- **Um divisor só de capacidade não enche todas as listas.** Com `BT3_GS_CAP_DIV=40` os índices enchem antes e os desenhos da
  VU param ali, então as constantes e os desenhos nunca chegam ao teto: a prova pediu mais uma rodada com 8 e 5 para as
  constantes. Leia o "maior quadro" de cada rodada para saber que lista de fato encheu.
- **A pasta de dados dos roteiros (`port/build/roteiros/ROTEIRO/dados`) fica vazia depois de uma rodada do `roteiros.sh`.** Antes
  das listas da PPC, refaça-a pelo passo que a gera (como no `~/provas-pingpong.sh`).
- **Com dois jogos de listas, a falta da troca aparece mesmo sem atraso** (1.582 quadros diferentes no `f5_treino`): a gravação
  zera e reescreve o jogo logo depois de acordar o desenho. No retrato copiado a mesma sabotagem só aparecia com a chave de
  atraso.

### O custo do `Unpack` (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 11)

- **Antes de cortar uma cópia, divida o tempo pelas vezes, não pelos bytes.** O `Unpack` parecia "2 MB a 0,6 GB/s, preso à
  banda"; dividido pelas chamadas (uns 9 mil por quadro, 264 bytes cada) dá uns 440 ns por chamada, perto de uma falta de memória
  com página de 4 KB (345 ns): o custo é a primeira linha de cada cópia, e o remédio é pedir adiante, não copiar menos.
- **O `/range` do `link /dump` do XDK só aceita endereço com `0x`** (`/range:0x822468A8,0x82255154`); sem ele, `LNK1147:
  invalid number` e saída 1. A guarda de fusão da VU0 (`guarda_vu0_fusao.py`) nasceu sem o `0x`, com o dump simulado no
  autoteste, e reprovou a primeira build no XDK em 05/11; o dump simulado agora recusa endereço sem `0x`, como o real.
  Ferramenta que chama o XDK e foi testada sem ele: o simulado tem de copiar as recusas do real.
- **O código que o `cl` gerou se lê sem console:** monte o `bin/win32` do XDK no contêiner (`-v $XDK/bin/win32:/xbin:ro`) e rode
  `wine /xbin/dumpbin.exe /disasm /range:0xINICIO,0xFIM build/x360/f2/default.exe`, com os endereços do `default.map` da mesma build
  (os de outra build não servem). Assim se viu que o `memcpy` do CRT escolhe o caminho pelo alinhamento (8 bytes, 4 bytes ou
  byte a byte), já faz `dcbt` até 8 linhas adiante só dentro da própria cópia, e que a `vu.mem` está em 4 módulo 8 (o endereço
  da estrutura sai do `lis`/`addi` do começo da função; variáveis `static` não aparecem no `.map`).

### A VU1 por dentro e a rodada pelo roteiro (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 14)

- **Para medir por dentro de algo que roda milhares de vezes por quadro, meça uma amostra e encadeie as marcas.** A VU1 tem uns 5
  mil lotes por quadro de luta; seis leituras do relógio por desenho dariam uns 60 mil `mftb` a mais por quadro, e a medida mexeria
  no que mede. Um lote em cada quatro, e cada marca fecha uma parte e abre a seguinte com a mesma leitura (nenhuma leitura de
  "início" à parte): a soma das partes é o tempo dos lotes da amostra, e cada parte vai ao total pela proporção. Sobram umas 3
  leituras por lote em média.
- **Alinhar um campo de uma estrutura `static` no 360:** o `__attribute__((aligned(N)))` no campo, num `#ifdef PORT_X360` com a
  declaração de antes no `#else` (o pré-processado de fora do 360 fica o mesmo); o `c89.py` o passa a `__declspec(align(N))`. Como a
  variável não aparece no `.map`, confira no `dumpbin` pelo `lis`/`addi` do endereço da estrutura e pelo deslocamento de um campo
  vizinho (o `ori` com o deslocamento do `tops` mostrou a `vu.mem` passando de 668 para 768).
- **A rodada de desempenho pelo roteiro no console** (`BT3_ROTEIRO`): o `boot.txt` faz o New Game e o `desbloqueia`, que só aceita o
  cartão vazio, então **cada abertura precisa de uma pasta de saves nova** (`BT3_SAVES=game:\saves_rsem`; a segunda abertura com a
  mesma pasta para em vermelho no boot: troque o nome, não apague no console), mais `BT3_DESBLOQUEIO=1`, `-BT3_DEMO` e
  `BT3_NOMOVIE=1` (sem janela os filmes não tocam, e o roteiro foi feito assim). O `subir_f2.sh` põe os extras na raiz, então o
  roteiro e o `boot.txt` vão juntos para `game:\` (o `inclui` é relativo à pasta). **Os passos por janela e o resultado iguais aos
  da referência do WSL** (`roteiro: janela K passos N`, `roteiro: resultado`) provam que o console jogou a mesma luta; os vblanks
  não precisam bater.
- **Um bundle para o WSL vai dentro do script, em base64** (`base64 -d > ~/x.bundle <<'FIM'` ... `FIM`, e o script pelo stdin do
  `wsl -- bash -s`): no `ssh <host do WSL> "wsl ... bash -c 'cat > ~/x.bundle'"` o `>` é do `cmd` do Windows, que responde "The system cannot
  find the path specified".

### O estado e o fecho da VU1 (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 15)

- **Antes de desenhar uma memória de resultado, conte por qual campo a chave falha.** A memória de uma vaga do `draw_state` acertava
  49% das chamadas; a contagem por campo mostrou que 88% dos erros eram só o contexto do GS (as duas camadas dos programas 0 e 1
  alternam entre o 0 e o 1 a cada chamada). Uma vaga por contexto passou a 86%. Sem a contagem, o caminho óbvio era alargar a chave
  ou desistir.
- **Uma memória de resultado se prova com uma chave que roda o caminho completo em todo acerto e compara** (o
  `BT3_VU_ESTADO_CONFERE`): a lista igual só diz que nada mudou nos roteiros de prova, a conferência diz que todo acerto daria o
  mesmo. Sabote tirando um campo da chave (o TEX0 tirou 1,3 milhão de acertos certos para errados).
- **No Deck, o `pkill -f PADRÃO` dentro do mesmo `ssh` cujo comando contém o PADRÃO mata a própria sessão** (sai com 255): use a
  classe de um caractere (`pkill -f "provas-estad[o].sh"`) ou os PIDs.
- **O `git fetch REPO RAMO:RAMO` recusa o ramo que está em uso** ("refusing to fetch into branch ... checked out"): o script faz
  `git checkout -q --detach` antes. E envie os commits ao remoto `deck` antes de disparar, ou o script roda o HEAD velho.
- **A `ppcg` pede a x86 plana do mesmo commit** (o mapa das tabelas sai dos `.i` dela; sem isso o `headless.py --alvo ppc --gpu` sai
  com 1 dizendo "a build x86 é de outra origem"): nas provas de antes e depois, `--alvo x86` antes do `--alvo ppc --gpu` de cada lado.
- **A pasta de dados dos roteiros para as listas da PPC sai do `roteiros.sh f5_treino f5_duelo` sem `PPC`, `SEMMAPA` nem `IMG`** (as
  duas x86, o `gdb`, o rastreio, o mapa e o `conv_tool`), com as builds `x86` e `x86r` do HEAD: uns 10 minutos no Deck.

### Os índices da VU1 (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 16)

- **No `cl` do 360, um laço que escreve por um `uint32_t *` e conta num global do mesmo tipo relê e regrava o global a cada
  escrita** (o ponteiro pode apontar para ele): o `gsVuIdx[gsVuIdxCount++] = gsVuVertCount + i + k` tinha 30 instruções por
  triângulo, nove leituras de globais e três escritas do contador, cada escrita seguida da leitura do mesmo endereço (no Xenon, a
  leitura espera a escrita). Com o ponteiro, a base e a posição em locais e o contador gravado uma vez no fim, 12 instruções e
  nenhum acesso a global. Procure o padrão em todo laço quente que escreve numa lista global e conta num global.
- **O `dumpbin` não está na imagem do XDK: `wine /xdk/bin/win32/link.exe /dump /nologo /disasm OBJ`** é o mesmo. No `.obj` os
  endereços dos globais aparecem como `lis rN,0` (a relocação não é mostrada): ache o global pela constante com que o código o
  compara (o `lis r9,8` do teste de capacidade dos índices, 0x80000, marcou o registrador do `gsVuIdxCount`).
- **Ao tirar uma variável do laço novo, tire-a da declaração dentro do mesmo `#ifdef`** (a linha de antes no `#else`): uma local sem
  uso é o C4101 do `cl`, e os avisos por fonte deixariam de bater com os da base.

### O tamanho dos alvos em variáveis (F5, etapa 8, 720p, etapa 2, `plano/F5/08-720p.md`, seção 7)

- **O controle de um `gcc -E` tem de mudar um token que sobrevive à expansão.** O primeiro controle do pré-processado trocou `GS_W`
  por `GS_H` numa cópia do `gs_draw.c` e saiu "igual": as duas valem 1024. Troque um número escrito (`0.5f` por `0.25f`). E o
  `gs_draw.c` só pré-processa com `-Iport/x360/headless` (o `SDL3/SDL.h` de mentira); sem ele o `gcc` para no include e, com o erro
  jogado fora, as três configurações dão o mesmo arquivo truncado.
- **Uma constante de tamanho que vira registrador não muda a conta se o recíproco for potência de 2:** `x / 512.0f` e
  `x * c14.x` com `c14.x = 2 / 1024` dão o mesmo `float`. Ao trocar um literal de shader por constante, escolha a forma em que o
  padrão é exato.
- **Um alvo de tamanho variável com o `gs_draw.c` normalizando por 1024:** o backend leva o uv à textura de verdade no shader (um
  fator por textura, com os gradientes do `tex2Dgrad`), e o que passa da área sai pela borda preta do amostrador (o Xenos aceita
  `D3DTADDRESS_BORDER` com a cor 0), que é o que a parte limpa do alvo grande dava. Nada portável muda.
- **`Clear(0, NULL, ...)` limpa a viewport:** com a superfície da EDRAM do tamanho da área, a limpeza de toda troca de alvo encolhe
  sem mexer no código dela.
- **Para trocar um `#define` usado em umas 50 contas, um script com a contagem esperada de cada troca** (o `assert` do número de
  ocorrências antes de substituir) achou na hora as duas linhas que pareciam iguais e não eram; o `grep` do nome velho no fim
  confere que nada ficou.

### A escala no backend (F5, etapa 8, 720p, etapa 3, `plano/F5/08-720p.md`, seção 8)

- **A borda de um retângulo escalado segue o rasterizador, não o arredondamento comum.** Com os centros dos pixels em .5
  (`HALFPIXELOFFSET`), o pixel x do GS cobre de `floor(x * s)` a `floor((x + 1) * s) - 1`; o `floor(x * s + 0,5)` do plano também
  não deixa fresta entre tesouras, mas na escala 1,5 põe a tesoura um pixel fora da borda da primitiva. Uma regra só (`esc_px`) para
  tesouras, retângulos de passada e redução de captura, e o teste confere cada pixel de saída contra `(2k + 1) / meios`.
- **Levar o desenho à escala sem tocar no lado portável:** a posição pelo `c14` em pixels do GS com a viewport do alvo inteiro, e os
  retângulos convertidos uma vez, onde a tesoura do GS entra no backend (`prepara`, `nat_ret`). Tudo que já era guardado em pixels
  do alvo (sujo, conteúdo, Resolves, restauros, DATE) fica certo sem mudar: procure as entradas de coordenada do GS, não as saídas.
- **Um shader que usa a mesma constante para "pixel para uv" e "passo ao vizinho" quebra na escala.** O contorno lia os dois do
  `natEsc.xy`; separados, o passo vai em texels e cada leitura cai no centro de um texel (`floor`), senão um passo de 1,5 texel lê a
  borda entre dois no ponto e o resultado depende do arredondamento da GPU. O autoteste continua com passo 1.
- **Capturas comparáveis entre escalas:** reduzir para o tamanho da escala 1 pela média dos pixels de saída de cada pixel do GS, e
  pedir os buffers maiores só quando a escala os usa: um buffer estático novo mudaria a memória livre da build sem a chave.

### A retomada do 720p (F5, etapa 8, `plano/F5/08-720p.md`, seção 9)

- **A borda `floor(x * s)` só serve enquanto a fração de `x * s` não passa de 0,5.** A regra do rasterizador com os centros em .5 é
  `ceil(x * s - 0,5)`, em inteiros `(2 x num + den - 1) / (2 den)` com a escala em fração; nas escalas 1, 1,5 e 2 as duas dão os
  mesmos números, e na 1,6 a `floor` põe o pixel de saída 1 no pixel 1 do GS, quando o centro dele é do 0. Ao trocar a conta, um
  programa que imprime tudo o que o header antigo calcula e o mesmo pelo novo (`diff` das duas saídas) prova que as escalas de antes
  não mudaram; uma cópia do header com a regra velha tem de falhar só nas escalas novas.
- **O `fxc` do XDK estima o custo de cada shader:** a listagem `/Fc` termina com os ciclos por vetor de 64 pixels, as instruções,
  os registradores e as threads. Compare as variantes de um shader por ela antes de gastar uma rodada (o `ps_gs` 74 a 80 ciclos, o
  especializado 16, limitado pelo interpolador). A mesma listagem mostra a ordem das multiplicações: duas variantes que têm de dar o
  mesmo byte precisam da mesma ordem, porque o `fxc` reassocia (o `t * cor * k` sai `(t * k) * cor`).
- **O `tex2Dgrad` custa no Xenos:** sai `getGradients`, `serialize` e `setGradientH`/`V` antes da leitura. Com um nível de textura,
  sem filtro de mip e o mesmo filtro de perto e de longe, o gradiente não escolhe nada, e o `tex2D` lê o mesmo texel; o que só o
  console prova fica dito como tal no plano.
- **Variante de shader por desenho sem mexer no resto:** o `prepara` só trocava o pixel shader quando mudava a família do desenho;
  o shader escolhido fica guardado ao lado (valendo só enquanto a família não muda) e, com a chave, é comparado a cada desenho.
- **O Resolve exige retângulos em múltiplos de 8 também nas cópias "inteiras":** a cópia dos ids de 640 x 448 na escala 1,6 tem
  717 linhas e vai a 720.
- **Imagem do jogo não vem para cá, mas a comparação pode:** com o FNV-1a de cada captura no log do console, duas aberturas que
  têm de dar as mesmas imagens se conferem pelo `grep` do log; o `compara_quadros.py` no WSL só entra se algum número diferir.
- **O `git stash` é um só para todos os worktrees do repositório:** apareceu na lista um stash de outro agente (`f5-envio-rapido`).
  Um `stash pop` no momento errado aplicaria o trabalho dele no seu worktree. Para tirar um pedaço de um commit, guarde a cópia do
  arquivo no scratchpad e volte com ela.
- **A estimativa de ciclos do `fxc` não prevê o ganho no console** (a rodada de 23/10): o especializado de 16 ciclos contra 74 a 80
  tirou 2,3 a 3,5 ms na 1,5, um quinto do que o shader trivial tira (11 a 16 ms), e nada no `vu4`, onde o trivial tira dois terços.
  O que pesa é a leitura da textura, que o trivial não faz. Rode o diagnóstico do teto (o trivial) antes de investir numa variante, e
  uma variante "só a leitura" separa a leitura da conta.
- **Na luta, a GPU por classe só existe em três trechos:** o relatório de 60 quadros do `gs_d3d` não sai dentro das janelas do
  `passos` (o começo, a pausa e o fim do combate, quadros 4.619, 5.399 e 7.799 no `f5_duelo`). Compare as aberturas trecho a trecho
  (os desenhos por quadro iguais confirmam o mesmo conteúdo), não pela mediana de muitos trechos.
- **O número de capturas do `BT3_SHOT` depende de quanto o console ficou ligado depois do `fim` do roteiro:** uma a cada 600
  quadros até o jogo sair. Compare só os quadros que as duas aberturas têm.
- **Logs de rodada não moram no scratchpad:** um reinício da máquina o limpa (os logs da 1 e da 1,5 de 22/10 se perderam). Guarde
  em `build/sessao_<data>/<nome>` e escreva na nota os números que a próxima comparação vai usar.
- **Adiar o Resolve "para quando a textura for lida" exige olhar a ordem das chamadas** (`08-720p.md`, seção 10, a rodada de
  23/10): a conferência da leitura rodava antes da troca de alvo, então o alvo que ainda estava posto, e que o desenho seguinte lia,
  passava como "o posto" e ficava sem Resolve. Três sintomas de uma vez (imagem duplicada, partes pretas, a silhueta de uma página
  de trabalho somada à tela) e um contador "esperado 0" em 31 por quadro, que o desenho tinha dado como impossível. Antes da rodada,
  para cada Resolve que sai do caminho, escreva quem lê aquele alvo e em que linha do laço, e ponha um contador que confere a
  leitura no ponto em que ela acontece (depois da troca, antes do desenho), com uma chave de sabotagem para vê-lo acusar.

### A escala 1,4 e o sem textura (F8, `plano/F8/09-escala.md`)

- **Uma escala fracionária só fecha na grade da EDRAM com a área certa:** com `num / den` e lados múltiplos de 32 na escala,
  o lado do GS tem de ser múltiplo de `32 x den / mdc(num, 32)`. A 1,4 (7/5) pede 160: 640 x 480 (448 não fecha). A 1,375
  (11/8) pede 256 e a 1,45 (29/20) pede 640: escalas "redondas" podem custar uma superfície bem maior que a vizinha. Faça a
  conta da menor área num teste antes de prometer uma escala.
- **`BT3_ESCALA` sem `BT3_ALVO_AREA` cai na escala 1 com 1024 x 1024**, o caminho mais lento, quando a área padrão não vale
  na escala pedida: o ambiente de rodada leva as duas chaves.
- **Leia o perfil fino antes de escolher a otimização:** o `BT3_ESCALA_FX` (os efeitos na escala 1) estava estimado em 3 a 5
  ms pela GPU grossa de 22/10; o perfil por classe e por alvo de 28/10 deu 2 ms para tudo o que ele encolheria e 5,8 ms
  para o desenho sem textura pelo shader geral, que lia uma textura branca e jogava a leitura fora.
- **Um `if` com um `uniform bool` muda o microcódigo dos shaders de sempre:** pôr o bloco da textura dentro de `if
  (!semTex)` trocou um `mul` por `mulsc` e desfez um par no `ps_gs`, no `ps_gsz` e no `ps_gs_af`, com `semTex` falso. Pôr
  o `semTex ? 0 : tex2Dgrad(...)` na própria linha da leitura deixou os 25 headers byte a byte iguais. Compare os headers
  com o mesmo comando do `build_f2.sh`: o header traz a linha do `fxc` no comentário, e um `/Fc` a mais já a muda.
- **Tirar código morto de um shader deixa o `fxc` dobrar contas:** sem o ramo da função da textura (nunca tomado no modo 0),
  o `cor.a * k` e o `* 128 + 0,5` do teste de alfa viraram um `mad` só com 255. Mantenha o ramo e confira na listagem `/Fc`
  que as contas do que tem de dar o mesmo byte saem com as mesmas instruções.

### O MSAA completo (F8, `plano/F8/10-msaa.md`, seção 9)

- **A superfície de 2 amostras do Xenos é a de 1 amostra com o dobro das linhas:** a documentação do `D3DRS_MULTISAMPLEMASK`
  diz que cada pixel do MSAA 2x é um bloco vertical de 1 x 2, e o `XGSurfaceSize` dá os mesmos tiles para `W x H` com 2
  amostras e `W x 2H` com 1. Uma vista de 1 amostra com o dobro das linhas na mesma base guarda e devolve as duas amostras com
  um Resolve e uma cópia (o "parque" da volta exata), sem saber a ordem delas dentro do tile: a ida e a volta são pela mesma
  vista. O autoteste do boot confere bit a bit pelos dois fragmentos e tem um controle (a cor limpa sem a volta). **Mas ele
  só prova o que testa:** com o alvo inteiro, a ida e a volta pela mesma vista acertam com qualquer arranjo das amostras
  dentro do tile; um retângulo que corta um tile (x em múltiplos de 8) já depende do arranjo. Guarde e devolva em tiles
  inteiros (x em múltiplos de 80, y de 8), o mesmo caso do autoteste (a revisão de outro agente achou o furo).
- **Exatidão que passa por um cache herda a origem dele:** um parque guardado depois de uma volta pela média guarda a média
  nas duas amostras; a volta seguinte por ele é "crua" mas não exata. O parque leva a marca de onde veio, e a textura do
  alvo, a de ter recebido a média.
- **A máscara do `D3DRS_MULTISAMPLEMASK` tem 4 bits por pixel da quadra de 2 x 2:** com 2 amostras, "só a amostra 0" é
  `0x1111` e "só a 1" é `0x2222`. Um `1` ou um `2` escreveria só o pixel de cima à esquerda de cada quadra. Qual bit escreve
  qual fragmento do Resolve, o autoteste mede (desenha um padrão por bit e compara os fragmentos com a referência de 1
  amostra).
- **Um contador "depois de uma volta" que dá tudo não diz nada:** no BT3 a primeira entrada de cada quadro já é uma volta (o
  alvo traz o que mostrou dois quadros antes), então todo DATE e toda cópia dos ids do quadro contavam "depois de uma volta".
  Conte pelo caminho (a volta exata, pelo parque, e a pela média), não pelo fato de ter havido uma volta.
- **Uma cópia adiada para a entrada no alvo é exata quando nada desenha nele entre o pedido e a entrada:** o marcador de DATE
  de um alvo que não está posto lia a textura dele (a média das amostras); a cópia do fragmento 0 feita na entrada seguinte
  nele, antes do primeiro desenho com DATE, lê o mesmo conteúdo, da EDRAM.
- **Na EDRAM cheia, escolha quem sai pelo que cada visita usa, não pelo tamanho:** com a cor e a profundidade de 2 amostras
  ocupando 2.016 de 2.048 tiles, o protótipo pôs A e B dentro da cor de 2 amostras e cada entrada da cadeia do brilho
  despejava o alvo principal (5,7 voltas inteiras por quadro na 1,4). A cadeia do brilho não usa profundidade: com as
  pequenas sobre a profundidade de 2 amostras, quem sai é a profundidade (uma vez, e volta só nas visitas com z), e o alvo
  principal fica na EDRAM o quadro todo. A regra que mantém isso certo é de mão dupla: a pequena que entra com a
  profundidade na EDRAM a entrega ao dono, e a profundidade que volta (limpa ou restaurada) despeja as pequenas de cima dela.
- **Uma passada de tela que decide por pixel continua serrilhada com o MSAA:** o contorno do BT3 compara os ids da cópia do
  alfa e escurece o pixel inteiro. Para ele seguir as amostras, uma cópia dos ids por fragmento (os Resolves pelo fragmento 0
  e pelo 1) e a passada uma vez por amostra, com a máscara daquela amostra e os ids dela; a média do fim faz o resto. Volte o
  `D3DRS_MULTISAMPLEMASK` a `0xFFFFFFFF` logo depois: ele vale para tudo o que vem a seguir, inclusive a volta de outro alvo.
- **A arte 2D numa superfície com MSAA sai igual à de 1 amostra com `D3DRS_MULTISAMPLEANTIALIAS` falso:** as amostras todas
  pelo centro do pixel, a cobertura e a leitura da textura como sem MSAA. Na escala fracionária as bordas das peças do HUD
  caem no meio do pixel e, com MSAA, ganhariam meia cobertura; o estado posto e tirado em volta de cada desenho de arte 2D
  mantém o afiado e o texto como eram.
- **O alfa para cobertura do Xenos soma um desvio fixo ao alfa antes de contar as amostras:** `alfa + desvio / N`, com N = 8
  no MSAA 2x e os desvios de 2 bits por pixel da quadra (`D3DALPHATOMASK_SOLID` é 0xAA, +1/4; `DITHERED` muda por pixel e
  pontilha). Com 2 amostras e 0xFF (+3/8): abaixo de 1/8 nada, de 1/8 a 5/8 uma amostra, de 5/8 em diante as duas. Num jogo
  em que o alfa gravado é dado (ids, o bit 7 do DATE) e o "opaco" do PS2 é 0x80, um texel de alfa 0x40 com teste de alfa e
  sem mistura vira meia cobertura em toda a peça, não só na borda: por isso fica atrás de chave desligada até a imagem
  aprovar.

### O bilinear afiado (F5, etapa 8, `plano/F5/08-720p.md`, seção 10)

- **O header do `fxc` traz a linha de comando no comentário:** dois headers do mesmo shader compilados com caminhos de saída
  diferentes (`/Fh`, `/Fc`) diferem só ali. Para provar "o mesmo microcódigo", compile o `.hlsl` da main com o mesmo caminho de saída
  do build (numa pasta à parte que reproduz `build/x360/f2/shaders`) e compare com `cmp`; ou compare sem as linhas `//`.
- **Uma variante de shader sem duplicar o corpo:** um parâmetro `uniform bool` na função comum, `false` nos pontos de entrada de antes
  e `true` no novo. O `fxc` resolve o desvio na compilação: os 21 headers de antes saíram byte a byte iguais. Dentro do ramo novo, a
  leitura com `tex2Dlod` (sem gradiente), que o `fxc` aceita em desvio.
- **Leituras nos centros dos texels com o sampler no ponto deixam a mistura exata e independente do filtro do jogo:** com o
  bilinear do hardware, um ponto calculado para cair no centro pode sair um tico antes e levar o vizinho com o peso mínimo do filtro.
  Quatro leituras no ponto e a mistura no shader custam pouco quando só a arte 2D passa por ali.
- **No modelo de um filtro em float, "pixel misturado" é peso acima de meio passo de byte (1/512):** o centro de um pixel a
  exatamente meio pixel da borda dá peso 0 na conta exata e uns 1e-4 em float, e um critério de 1e-6 acusava "2 misturados por borda"
  que nenhum byte mostra.
- **Ler a arte 2D por pixel de saída exige a grade que o GS mostra, não o uv contínuo.** O GS lê no canto do pixel dele e fica com
  o texel inteiro; o HUD manda o uv no centro do texel (`(u << 4) + 8`), e essa fração some no console. O afiado lido no centro
  do pixel com o uv do vértice ficou meio texel deslocado: a última linha da peça puxava a linha de baixo da folha e, com um
  texel por pixel e a borda em pixel inteiro, a leitura caía na fronteira entre dois texels (uma rodada do console, 23/10). O
  modelo sintético passou porque punha o uv inteiro na borda: **o modelo usa as convenções de coordenada do jogo** (procure o
  `<< 4) + 8` e o `+ 8` no desenho) e uma folha com vizinhos de outra cor.
- **Um dado por peça quando a lista junta peças num desenho:** uma constante por desenho não serve (o `same_state` junta texto e
  HUD num desenho só). Um atributo a mais por vértice (a caixa da primitiva no TEXCOORD1), montado no backend num vetor próprio
  para o `DrawPrimitiveUP`, com uma declaração e um vertex shader à parte e uma chave a mais no cache do estado, não toca o
  portável.
- **Duas aberturas com as capturas de mesmo `fnv` têm o mesmo alvo:** o que a tela mostra de diferente vem só da cópia para a
  tela. Foi o que separou a gauge de ki do bit 2 (a suspeita) do bit 1 (a causa).


- **Arte 2D reduzida pelo próprio port vaza a peça vizinha da folha (13/11/2026, Tag Team).** O mod reduz o HUD de cada
  vista a 0,5 (`tagHudViewport`, `port/src/gs/gs_draw.c`): cada pixel cobre dois texels, e o bilinear do jogo (TEX1
  linear) passa a ler a primeira linha da peça de baixo na folha do HUD, uma linha embaixo da barra de vida e do
  retrato. A correção da peça do BT3 vivia só no afiado, e a linha continuou com `BT3_AFIADO=0`, o que provou que não era
  ele: os dois caminhos vazavam, cada um pela sua conta. Hoje a arte reduzida (marcada no `orig[2]`) lê presa à caixa
  de texels da peça nos dois caminhos (`ps_gs_red`, `ps_gs_red_af`; `BT3_VISTA_PECA=0` volta ao antigo). Antes de
  culpar um filtro, desligue-o no console: uma ida com a chave em 0 separa as hipóteses.

### As texturas novas (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 17)

- **Antes de montar um cache para não redecodificar, classifique as redecodificações pelo conteúdo decodificado.** Um hash dos
  pixels por textura, com a chave do cache ao lado, separa a primeira vez, o descarte, a página que mudou sem mudar a textura e a
  mesma imagem noutro endereço. A hipótese de partida (o descarte por uso do 360) deu zero; quatro quintos dos pixels da luta eram
  imagens já vistas com outra chave (a página de 8 KB mudou por causa de outra textura, ou o jogo reenviou o conjunto a outro
  endereço). O cache certo é pela origem, não um que sobreviva ao descarte.
- **Um acessor genérico por pixel custa no Xenon umas 9 vezes o que custa na x86** (110 contra 12 ns por pixel na decodificação das
  texturas): duas chamadas, um `switch` e leituras de globais por pixel. Um laço por linha com as tabelas por página e a paleta
  expandida uma vez fez 10 vezes menos na x86, com 12 instruções por pixel no `cl`. Procure o mesmo padrão onde o custo é por pixel
  ou por vértice.
- **Depois de tirar uma causa de pico, olhe o que sobrou antes de atacar a seguinte** (F5, etapa 8, 22/10): com as texturas a
  10 ns por pixel, os piores passos da luta que restaram não tinham textura nenhuma e tinham uma leitura de disco de 40 a 98 ms
  na thread do jogo, que outra frente (o ADX em blocos da F6) já resolvia. Medir as duas juntas numa abertura só poupou uma
  rodada.
- **Um teste de unidade da ordem dos bytes tem de rodar na PPC de verdade** (`powerpc-linux-gnu-gcc -static` no `qemu-ppc`, um
  arquivo de teste que inclui o `.c` e liga com `-Wl,--unresolved-symbols=ignore-all`). Na x86 com `-DPORT_BIG_ENDIAN` o `GS_LE32`
  troca os bytes mas a memória segue little-endian: o acesso por byte à VRAM saiu "errado" em 1.179 de 1.500 casos que na PPC
  estavam certos.
- **As listas do `gpu_falso` veem o conteúdo das texturas** (a seção 0: o `fake_tex_upload` hasheia os pixels enviados): uma
  decodificação errada nos 4 bits mudou 141 quadros. Mesmo assim, uma conferência por textura (a decodificação nova refeita noutro
  buffer contra a de antes, `BT3_TEX_CONTA`) diz qual textura e qual formato, e vale para os quadros em que a textura errada não
  chegaria a ser desenhada.
- **A chave de um cache pelo conteúdo tem de ter exatamente o que a decodificação lê, nem mais** (seção 26). A primeira versão do
  cache pela origem hasheava 1 KB a partir da paleta e o `TEXA` sempre: reusou 1.549 texturas no `f5_duelo` e deixou de fora
  justo o alvo, o Blast 2 (65 texturas que voltam com outro `TEXA`, que as cores de 32 bits não leem) e os quadros de página (as
  16 cores dividem o bloco com paletas que o jogo reescreve). Confira o alvo na contagem por quadro (`tex_conta.py --quadro`)
  antes da rodada longa; uma chave a mais não erra a imagem, só não pega, e as provas de igualdade passam do mesmo jeito.
- **Um reuso que funde recursos muda a contagem de desenhos sem mudar a imagem** (seção 26): o `same_state` junta dois desenhos
  pelo número da textura, e com o recurso partilhado 21 quadros do duelo saíram com desenhos a menos. A lista normal só via a
  diferença na seção das contagens (o `drawCount`), que ela inclui. O `BT3_GPU_NORMAL=2` junta pelo conteúdo antes de contar.
  Ao trocar a identidade de qualquer recurso, pergunte quem compara a identidade (junções, memórias de estado) antes de rodar
  as listas: custou duas largadas da rodada do WSL.

### O envio de imagens para a VRAM (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 18)

- **Conte o que passa por um caminho antes de otimizá-lo.** O pedido partiu da leitura do `transfer_data`: os envios de 8 e de 4
  bits iam pixel a pixel. Feito, provado na x86 e na PPC, e a contagem por formato (`BT3_ENVIO_CONTA`, `envio_conta.py`) deu 0 bytes
  nesses formatos: o jogo envia tudo em PSMCT32, com as texturas indexadas já arrumadas em imagens de 32 bits. Uma rodada de
  implementação perdida; a contagem leva um minuto na `x86gv`.
- **Uma sabotagem que as listas não veem pode ser um caminho que não roda.** Os meios bytes trocados no envio de 4 bits deram
  `divergencias.py` 0 nos dois roteiros: nenhum pixel passava por ali. Ponha na contagem quantos itens foram pelo caminho novo
  (a última coluna do `BT3_ENVIO_CONTA`) e confira que não é zero antes de ler a prova negativa.
- **A razão console sobre x86 diz se o custo é conta ou memória.** A decodificação das texturas, presa às instruções, custava 9
  vezes a x86 no Xenon; o envio custa 20 vezes (2,6 contra 0,13 ns por byte) com 4 instruções por pixel no `dumpbin`. Acima da
  razão das contas, o remédio é a memória (`dcbt` na origem, `dcbz128` no destino escrito inteiro), não menos instruções.
- **O `cl` faz um `memcpy` de 4 bytes de um `uint8_t *` byte a byte** (quatro `lbz` e quatro `stb`): ele não sabe o alinhamento. Onde
  a origem é garantidamente alinhada a 4 (os dados de um pacote da GIF, em quadwords), leia e grave como `uint32_t`. Confira no
  `dumpbin` toda cópia pequena de um laço quente.
- **`dcbz128` só numa linha escrita inteira e numa memória alinhada a 128**: a variável com `__attribute__((aligned(128)))` no
  `#ifdef PORT_X360`, o endereço conferido no `dumpbin` (o `lis`/`addi`), uma guarda em tempo de execução, e no teste de unidade o
  `dcbz128` trocado por um `memset` da linha, para uma linha zerada e não escrita aparecer como diferença.
- **Compare um corte da gravação entre aberturas por pares de quadros, não pela mediana de cada uma** (seção 19). O `BT3_PICOS`
  só registra os quadros acima do limiar, e as linhas de 60 quadros do `gs_d3d` não saem dentro das janelas do roteiro: os quadros
  que aparecem mudam de uma abertura para a outra (14 contra 30 no combate), e a mediana de cada conjunto deu 3,6 ms de ganho
  onde o par dava 2,2. Como o roteiro é determinístico, junte o mesmo quadro nas duas, com os mesmos KB de envios e sem texturas
  nem disco: 103 pares deram 1,8 ms, de 1,3 a 3,1. Para medir o quadro típico do combate, que fica abaixo do limiar, a abertura
  precisa de um limiar menor ou do `BT3_TEMPOS=1`.
- **Antes de estimar o ganho na apresentação, classifique os quadros lentos pelo que esperava** (seção 19). O envio tirou 1,8 ms
  da gravação e a apresentação do combate não mudou: os quadros acima de 36 ms já eram o jogo esperando o vblank com a gravação
  parada (80 de 89), não a gravação ocupada (4). A conta "menos trabalho, menos picos" só vale para os quadros presos ao trabalho.

### A espera de vblank e a tela (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 18)

- **Antes de ler uma global como acumulado, procure todos os que a escrevem.** O `passos.c` tirava a espera de vblank do passo
  pela diferença do `gPortSleptNs` entre duas leituras do controle, mas o `gs_core.c` zera essa global a cada entrega da lista:
  a espera saía 0 e o "trabalho" de todas as rodadas da F5 era o intervalo inteiro (média 33,37 ms por construção). Ninguém viu
  porque o número parecia plausível. Um medidor que lê por diferença precisa de um contador dele, que só cresce.
- **Meça a apresentação onde a tela troca, não na CPU depois do `Present`.** Com `D3DPRESENT_INTERVAL_ONE` a imagem entra no
  vblank de hardware; o instante em que o `Present` volta na CPU tem a fase do relógio do jogo, não a do vídeo. A callback de
  vblank do D3D (`SetVerticalBlankCallback`) diz por `D3DVBLANKDATA.Swap` qual troca está na tela: quantos vblanks cada imagem
  ficou, contados ali, são o que a pessoa vê.
- **Callback de vblank (e de troca) roda numa DPC**: só `Interlocked*`, `SetEvent` e afins com handle válido, sem float, sem
  espera, sem o dispositivo. Guarde o `mftb`, some inteiros, sinalize um evento que nunca se fecha (assim ele segue válido numa
  queda) e tire a callback antes de soltar o dispositivo (`SetVerticalBlankCallback(NULL)`, pela dona).
- **Marcar o tempo do jogo pelo vblank de hardware, não pelo `Sleep`.** O `Sleep` do 360 é em milissegundos inteiros e não tem
  fase com o vídeo: o jogo acordava até 2,5 ms tarde e a imagem às vezes perdia o vblank. A espera por um evento sinalizado pela
  callback de vblank, com a mesma conta de antes (um alvo por chamada; o vblank que já passou não se espera; muito atrás,
  recomeça) não soma espera nenhuma e deixa a fase fixa. Deixe o `Sleep` de reserva para antes do dispositivo, para a Guide (um
  evento que não vem em 50 ms) e para a saída, e uma chave que volta a ele para medir um contra o outro na mesma build.
- **Uma espera que deixa passar o alvo atrasado guarda a dívida, e outra fila pode travá-la para sempre.** Na rodada do console
  (seção 19), o alvo da espera pelo vblank de hardware ficou de 1 a 5 vblanks atrás numa cena lenta, abaixo dos 6 que o
  recomeçam; depois, a fila da gravação e do `Present` segurou cada passo em exatamente 2 vblanks, o alvo andou junto com o vídeo
  e a janela inteira teve 0 esperas (a espera de vblank 0,0 ms e o "trabalho" igual ao intervalo de novo). Com o `Sleep` isso se
  desfazia sozinho porque a grade (16,683 ms) é mais lenta que o vblank do console (~16,64 ms). Um contador "chamadas com o alvo já
  passado" na linha da janela teria mostrado na hora; ponha um em toda espera com recuperação de atraso.
- **A apresentação medida na CPU exagera o tranco que a tela mostra.** No mesmo log, 10,33% dos intervalos acima de 34,37 ms na
  CPU depois do `Present` contra 0,86% de imagens com 3 vblanks na tela. Aceite pela tela (a callback de vblank), a CPU só como
  diagnóstico.
- **Para destravar uma espera presa atrás de outra fila, recomeçar o alvo não basta: espere já.** Na trava da seção 19 o jogo
  fica um passo à frente da tela, parado na entrega à gravação; um alvo novo sem espera nesta chamada devolve o jogo à mesma
  fila, e ele trava de novo (a simulação: 52 a 61 recomeços, 7 esperas em 684 passos). Esperando o próximo vblank na hora, a fila
  esvazia um passo sem mudar a tela, e o controle passa a ser lido um vblank mais perto dela (seção 20).
- **Um modelo de fila do 360 tem de segurar o desenho no `Present` até a imagem entrar na tela.** Sem isso o desenho adianta a
  imagem seguinte, sai uma de 1 vblank que paga a dívida, e a simulação nunca reproduz o que o console mostrou (685 imagens de
  exatamente 2 vblanks com o desenho de ~17 ms). Antes de provar uma correção numa simulação, ela tem de reproduzir o defeito com
  a conta de antes (a cena A do `teste_vblank.c` confere isso: a conta de antes sem espera em pelo menos metade das fases).
- **A troca que a callback de vblank conta não é a imagem que a pessoa vê.** O `GsD3d_Repete` apresenta a mesma imagem de novo
  depois de 50 ms sem quadro; a callback vê uma troca nova e conta duas imagens de 2 vblanks onde a tela ficou parada 4. Assim o
  engasgo de 64 a 75 ms do Blast 2 passou como "nenhuma imagem de 4" em 9 de 10 aberturas (seção 25). Some as repetições à imagem
  que repetem antes de aceitar pela tela.
- **Para chegar a zero, conte por imagem e ligue a imagem ao quadro.** A porcentagem de imagens longas não diz qual quadro nem
  que lado atrasou, e o filtro do `picos` (o intervalo na CPU) não é o da tela. O `QuerySwapStatus` logo depois do `Present` dá
  o número da troca, o `D3DVBLANKDATA.Swap` na callback diz quando ela entrou: com os `mftb` dos três lados, cada imagem longa
  sai com o quadro e a distância de cada lado ao prazo (`BT3_PICOS_TELA`, seção 25).
- **Imagens de 3 e de 1 aos pares, com os vblanks da janela exatamente 2 por passo, são quadros isolados que perderam o vblank**,
  não um passo lento: o seguinte entrou no tempo. Procure o quadro, não o passo.
- **Uma repetição pode estar somada na duração, mas ainda reiniciar o prazo do diagnóstico** (F5, etapa 8, seção 27).
  O `tela_troca` soma os 4 vblanks do Blast 2, mas calcula as folgas a partir da última troca, a repetição: GPU 5,5 ms
  antes desse prazo corresponde a cerca de 27,8 ms depois do prazo da primeira entrada da imagem. Confira a âncora do prazo
  antes de concluir que uma imagem longa tinha folga; na janela sem repetições, a leitura direta vale.
- **O quadro que deixa uma imagem longa na tela é o seguinte ao número inicial da linha da tela.** Em 23/10, a imagem 6959
  ficou 3 vblanks porque o 6960 terminou tarde. As imagens curtas também precisam ser listadas: as duas de 6911/6912 vieram
  antes das longas, não como recuperação imediata de cada uma. Histogramas iguais não provam pares consecutivos.
- **O filtro dos picos não mede o que deixou de imprimir.** Depois do cache pela origem, 5338 e 7017 somem tanto das linhas
  da tela quanto das linhas `picos`; isso prova a apresentação, mas não mede a gravação ocupada depois nem lhe dá teto de
  36 ms, pois o filtro consulta períodos de apresentação e do jogo. Não apresentar a subtração dos custos antigos como ganho
  medido. E a partida livre tinha `BT3_TEMPOS=1` por padrão: comparar seu p99 com uma rodada sem marcas mistura duas mudanças.

### A correção da colisão das tabelas (F5, etapa 9, `plano/F5/09.md`, "A correção da colisão das tabelas")

- **Uma correção em duas camadas pede uma sabotagem por camada.** A correção confere o conteúdo e também melhora o hash. A
  sabotagem óbvia (a busca de volta só pelo hash) não foi acusada: o hash novo sozinho já evitava as colisões do roteiro.
  Valeram três: as duas camadas tiradas juntas (acusada, e igual à main), e a conferência sozinha com o hash antigo e com um
  hash de 4 bits (iguais ao branch: é ela que corrige).
- **Desfazer um patch de diagnóstico pelo que ele toca, não pelo que se lembra.** O `diag_tabela.patch` mexe no `gs_core.c`
  além do `gs_draw.c`, e o `git checkout` só do segundo deixou o primeiro alterado e dois `.orig`: a ppcg da main recusou a
  x86 "de outra origem" e as listas dela foram refeitas num segundo serviço. Use `git checkout -- .` e apague os `.orig` (ou
  `git stash -u`), e confira `git status --porcelain` vazio antes de cada build de referência.
- **Uma correção que cria texturas onde a main reaproveitava muda a lista crua desde a primeira.** Os números das texturas
  andam: no `shenlong`, 2.337 quadros diferentes na crua contra os 271 da colisão na normal (`--normal`). Para dizer onde
  está a diferença, um hash normal com a textura suspeita mascarada (`clut_mascara.py`, 0 quadros diferentes) e a lista dos
  quadros diferentes igual à dos quadros com colisão do diagnóstico.

### A VU1 gravada direto nos buffers da GPU (F5, etapa 8, `plano/F5/08-gravacao.md`, seção 18)

- **Escrever direto onde a GPU lê pede um jogo de buffers a mais que a troca entre as threads.** Os dois jogos de listas bastam
  entre a gravação e o desenho (a entrega espera o desenho), mas a GPU lê o quadro depois do `frame_end` dele, e a gravação começa o
  quadro N+2 no jogo de N logo que o `frame_end` N acaba. Com três em rodízio, o jogo regravado é o de três quadros atrás.
- **Uma thread que não é dona do dispositivo sabe que a GPU largou um recurso por uma marca, não por `IsBusy`/`IsFencePending`:**
  o desenho põe `InsertCallback(D3DCALLBACK_IDLE | D3DCALLBACK_CPU1)` com o número do quadro antes do `Present`, o callback o grava
  num volátil, e a outra thread compara. A espera fica com quem vai escrever, nunca com o desenho.
- **Antes de mudar uma lista para escrita combinada, procure quem a relê.** A gravação lia dois índices por desenho de volta (a
  faixa do `vu_plano`), uns 10 mil acessos por quadro que iriam à memória; o valor saiu de quem gera os índices. E a escrita
  combinada de uma thread só chega à GPU depois de um `__sync` no núcleo dela (o `lwsync` das travas não a ordena).
- **Uma GPU falsa com atraso prova o rodízio no WSL:** o falso relê cada jogo uns quadros depois de desenhá-lo e compara com o
  hash do fim do quadro. A lista quadro a quadro (`divergencias.py`) só vê o que foi regravado antes de o fim do quadro lê-la;
  um jogo regravado enquanto a GPU ainda o lê só a releitura atrasada vê.
- **Um corte no desenho só encurta o intervalo se a gravação esperava o desenho.** A cópia da VU1 (3,8 ms por quadro nas cenas
  pesadas) saiu inteira e o `frame_end` caiu 4,8 ms, mas o `quadro inteiro` ficou igual ao centésimo e os intervalos da luta não
  mudaram: nos picos, a gravação esperou o desenho em 3 de 72 quadros; o que estoura é o jogo mais a gravação. Antes de gastar uma
  rodada num corte de uma thread, contar nos `picos:` da rodada anterior quantas vezes a thread seguinte esperou por ela
  (`esperando o desenho`, `espera da gravação`); perto de zero, o corte só dá folga. Num trecho limitado pela GPU, tirar trabalho
  da CPU do desenho só vira espera no anel de comandos (o trecho da pausa: 24 ms com e sem a cópia).
- **A prova que roda noutra máquina tem de voltar para a principal no fim.** A rodada do Deck deixou o resumo só lá, e a análise
  do console encontrou o Deck fora da rede: a prova ficou sem leitura. O script da rodada copia o resumo e as saídas que ele cita
  para a máquina principal (ou o resumo vai no relatório de quem disparou) antes de o branch ir à análise.

### As 16 cores no clut_hash (F5, seção 26 de `08-gravacao.md`)

- **Um diagnóstico não pode copiar a coordenada suspeita do hash.** O `diag_clut.patch` lia as paletas de 16 cores como
  16 x 1, repetindo o defeito do `clut_hash`, e não via a segunda linha. O `clut16.py` usa a leitura da decodificação,
  8 x 2, compara palavras exatas e roda antes de qualquer retorno do cache. Sua prova negativa muda isoladamente cada
  uma das 16 cores e restaura a chave antiga numa cópia: as oito da segunda linha precisam ser acusadas, inclusive na PPC.

### O preparo da rodada final da F5 (`plano/F5/10.md`)

- **Código 0 do `save_mc.sh` não é julgamento de todos os casos.** O script imprime estados diferentes e testes da
  camada, mas não agrega cada falha. A rodada final usa `f5_final_confere.py save-mc`: término dos dois testes,
  estados A/B1/B2 contra x86, erro de escrita F, chegada ao menu e arquivos recuperados. Esse julgamento também
  precisa recusar cópias estragadas, mesmo se o comando anterior saiu com 0.
- **A captura interna não vê o FXAA.** No `frame_end`, `captura()` vem antes de `fxaa_passa()`. `BT3_SHOT_CHEIA=1`
  muda a resolução capturada, não essa ordem. As PPM provam o alvo anterior ao filtro; imagem final com FXAA exige
  captura da saída ou instrumentação específica depois dele, com medição de fps em outra abertura.
- **Não aninhar a trava do CLUT16.** `teste_clut16.sh` abre `~/wsl.lock` e toma `flock` sozinho. Rodá-lo dentro de
  outro `flock` sobre o mesmo arquivo bloqueia a própria fila. O `f5_final.sh` usa trava por etapa, deixa a do
  CLUT16 com ele e recusa outro qemu/roteiro antes de iniciar. `FIM` só diz que o serviço terminou; verificar o
  código de saída e a linha de sucesso antes de aprovar a rede do WSL.
- **Cópia negativa de save sem arrastar os dados.** `port/build/save_mc/dados` contém links para os dados do jogo.
  Copiar só estados, logs e cartões necessários, ou preservar os links e excluir `dados`; um `copytree` que segue
  links duplica gigabytes sem acrescentar prova. Usar diretório próprio em `~/` e conferir o tamanho antes.
- **Ambiente de um filho não volta para o executor.** O `roteiros.sh` exporta os padrões do teste só para seus
  próprios filhos. Antes do `som.sh controles`, o executor precisa definir também `BT3_SOUND_TICKS=1`,
  `BT3_DESBLOQUEIO=1`, `BT3_NOMOVIE=1`, `BT3_MENU_ITEM4=0`, `BT3_GS=none` e `BT3_SETTINGS=`; sem isso a rodada
  nova do gravador pode ter outro estado. As listas GPU sobrescrevem o desenho apenas no seu subshell.

### O rateio pontual da gravação e da GPU (F5, cortes)

- O perfil de GPU antigo fica mudo em `Passos_Medindo()`. `BT3_CORTES_GPU=A,B` seleciona quadros nessa janela,
  guarda o número do quadro emitido junto das marcas e drena os dois buffers mesmo depois da faixa selecionada.
  Sem o dreno, selecionar só o 6960 nunca publica a sua GPU. Não chamar o quadro leitor de quadro medido.
- O rateio de `BT3_CORTES=A,B` usa uma pilha de etapas exclusivas. A VU1 também chama o GIF; subtrair de tempos
  inclusivos sem considerar esse aninhamento conta envio duas vezes. A soma das etapas deve conservar o total.
  Os tempos incluem o relógio e a instrumentação por chamada; comparar ganhos com o perfil desligado também.
- **Escrever sempre os dois números em `BT3_CORTES=A,B`.** Com um número só, o `sscanf` de `cortes_impl.h` troca o
  A e deixa o B no padrão 7025 (e `1` volta o A a 6900): `BT3_CORTES=7100` dá uma janela vazia, sem erro, e a
  abertura sai sem nenhuma parcela.
- A comparação binária dos uniformes admite agrupar quatro palavras com XOR/OR sem mudar a igualdade. Não usar
  comparação numérica de floats: sinais de zero e NaNs precisam manter os bits. Os uniformes só garantem quatro
  bytes de alinhamento, portanto uma leitura de 64 bits seria uma hipótese adicional sobre o Xenon.
- Nos programas 4 e 6, o bloco uniforme tem 304 bytes, mas 76 e 152 bytes recebem valores logo depois da limpeza.
  Uma limpeza parcial precisa provar também os campos que o shader não lê: eles entram no hash binário da lista.
  Preencher a vaga com bytes não nulos antes do teste encontra os campos esquecidos que uma área estática zerada esconderia.
- `BT3_GPU_LISTA` e `BT3_GPU_NORMAL` no backend falso são chaves por presença: `=0` ainda grava as listas e calcula
  o hash normal. Para uma medida sem esse trabalho, retire as variáveis do ambiente. Registre separadamente o tempo
  total do roteiro e o das parcelas instrumentadas, sem chamar a entrega do falso de tempo de desenho do Xenos.
- O `save_mc.sh` preserva sua saída antiga, em que estados diferentes só são impressos. Ao integrá-lo numa rodada
  automática, não basta aceitar RC 0: o serviço dos cortes confere os estados A/B1/B2 contra a x86, exige dados não
  vazios e compara o save recuperado de B2. A comparação adicional foi vista recusando estados adulterados.
- A limpeza parcial e a comparação em grupos cortam centésimos de ms na x86gv, mas não demonstram ganho de ritmo.
  Para o cenário, o uniforme só depende de `consts[0..15]`, XYOFFSET e ZBUF.PSM. Uma memória desses valores evita
  montar o bloco e converter inteiros para float em cada lote. Sua vaga é da gravação: o fecho precisa copiá-la
  para a lista antes do próximo lote quando abre um desenho. Conferir cada acerto contra a montagem completa.
- Uma vaga estática não é identidade suficiente para pular a igualdade de uniformes: seu endereço não muda quando
  a matriz muda. A cópia gravada precisa do endereço da lista, do quadro e da versão da entrada; o teste troca cada
  um separadamente. A versão só avança numa falha da chave completa, e a lista recebe os 304 bytes antes da marca.
- O diagnóstico de gravação do 360 calibra o mftb contra o relógio do sistema mesmo com `BT3_TEMPOS=0`.
  Não depender da calibração de `Gs_FamTrecho`: ela volta cedo quando as famílias estão desligadas e deixa o valor
  inicial de 49,875 MHz. As duas leituras do sistema ficam fora do intervalo exclusivo, não em cada lote.

- **As marcas podem deslocar a imagem longa sem mudar sua contagem** (F5, gravação, seção 29). Marcando o
  antecessor e o alvo juntos no console, a imagem longa passou para o antecessor: duas longas continuaram duas,
  mas o prazo do alvo mudou de fase. Perfil pontual não certifica apresentação, mesmo descontando o trecho vazio.
  Para localizar custo, medir o alvo sozinho em outra abertura e manter uma referência sem marcas; para certificar
  zero, tirar as marcas. O rateio da gravação também acrescentou uma terceira longa nesta rodada.
- **Medianas só se comparam com a faixa explícita e o backend identificado.** O rateio x86gv do combate inteiro
  tinha mediana 4,635 ms; nos mesmos 126 quadros medidos no Xenon, 2,633. Entrega no falso inclui leitura/hash da
  lista, não desenho do Xenos. `cortes.py` exige o rodapé do falso: a extração de console precisa conferir o fim
  real e conservar as parcelas sem fabricar esse rodapé. O contador da parcela hash inclui acertos, enquanto o
  dos picos conta recálculos de página. `Gs_PageHash` já guarda o resultado por geração: medir invalidações e
  escritas repetidas antes de propor outro cache por geração.

### Identificação e avisos da ISO (F8, `plano/F8/01-avisos.md`)

- **Identificar antes da marca evita orientar a conversão de outra região.** O volume e o `SYSTEM.CNF` distinguem a
  USA conhecida; tamanho físico diferente do volume é truncamento. A marca só é consultada depois. Os hashes
  continuam no instalador do PC: metadados iguais não autenticam a imagem inteira.
- **Um registro ISO inválido precisa estar no caminho que o teste percorre.** A primeira tentativa de testar um
  registro cruzando o setor ainda deixava o `SYSTEM.CNF` antes dele, então a busca já tinha terminado. A imagem
  sintética agora coloca oito registros inventados de 254 bytes antes da quebra, que deixa só 16 bytes no setor.
  Não ler comprimento do nome nem os outros campos antes de conferir o tamanho mínimo e o intervalo do registro.
- **Ao endurecer a identificação, atualizar também a ISO de mentira do áudio.** O `teste_fluxo.c` compila o leitor
  real e precisa de PVD, volume, ordens de bytes e `SYSTEM.CNF` coerentes. Completar o arquivo de teste com um byte
  no fim o torna esparso, com o tamanho esperado de 3 GB sem gravar 3 GB. O `teste_som360.sh` segue passando com os
  mutantes das travas acusados; falhar só na identificação não provaria as travas.
- **GCC com `-m32` pode não achar `asm/errno.h` neste WSL.** Na repetição do teste da ISO em 32 bits,
  `-isystem /usr/include/x86_64-linux-gnu` fornece os headers de sistema que faltavam na busca. O invólucro externo
  também usa `-D_FILE_OFFSET_BITS=64` para o `stat` e o `pread` da imagem esparsa de 3 GB; os `long` continuam com
  32 bits, como no `cl`. Não instalar `gcc-multilib`, que remove o cross da PPC (armadilha acima).

### Abrir a classe comum da GPU (F5, gravação, seção 30)

- A marca de `desenha_comum` vem depois de `prepara`. O intervalo atribuído ao desenho inclui o preparo do
  seguinte, até a próxima mudança de classe. As subclasses de `BT3_COMUM_GPU` preservam essa fronteira para
  substituir só `comum`; o líquido continua uma estimativa com o custo do trecho vazio descontado. Não chamar
  o resultado de tempo isolado do shader, nem somar de novo as linhas detalhadas às classes agregadas.
- O backend falso começa em `gsScale=2`, enquanto o 360 força 1. Para analisar tesouras e `misc.w` do console,
  usar **`BT3_SCALE=1`** na x86gv/PPCg. Não dividir as posições por dois: elas já estão em pixels lógicos do GS.
  `gpu_comum.py` recusa uma lista de outra escala. A escala de saída 1,33 é a fração **4/3**, não 133/100.
- `BT3_GPU_LISTA` contém hashes, não os desenhos completos. `BT3_GPU_COMUM=pasta` e
  `BT3_GPU_COMUM_QUADROS=6929,6930,...` exportam os estados e as posições comuns em JSONL, somente no falso.
  Dados fora do git. Cobertura dos triângulos não é contagem exata de escritas: alfa, DATE, Z e máscara podem
  recusá-las. O censo separa fragmentos, união por alvo e intervalo de escritas; não soma a segunda passada FBA,
  a VU1, as nativas, limpezas ou Resolves à área comum.
- Esperar a build terminar antes de lançar o roteiro: o executável anterior continua no caminho enquanto se
  compila. Uma rodada iniciada antes do fim pode terminar normalmente sem o exportador novo. Juntar build e
  execução num script sequencial sob a mesma trava; conferir carimbo e arquivos selecionados, além do fim.
- Os quadros próximos de uma troca de cena podem mudar de fase entre arquiteturas. Na x86gv desta análise,
  a segunda cadeia de brilho já entra no 6959; o perfil do console só muda no 6960. Comparar a estrutura
  e os quadros vizinhos, sem transportar o tempo do 6959 do console para a lista 6959 da x86.
- No censo de escritas comuns, FBA em duas passadas retira o alfa da primeira máscara. Um desenho que só
  escreve alfa pode ter cobertura positiva e nenhuma escrita de cor na primeira chamada, ficando todo em
  `T_FBA`. O teste deve incluir esse caso com área não nula: no Duelo analisado o único caso sem testes tem
  área zero, o que escondia um mínimo incorreto em entradas futuras. O máximo do censo permanece um limite
  conservador; não se acrescenta a área da segunda chamada à família comum.

### Julgar o perfil fino do console (F5, gravação, seção 31)

- Começar pela variação entre aberturas iguais. Nos três pares alternados de 28/10, os alvos da base variam até
  0,1 ms de folga GPU e os de ambos 0,0, na precisão do log. O efeito de 0,3 a 0,4 ms da combinação se repete,
  mas as duas imagens longas permanecem. Melhorar trabalho mediano ou uma parcela não certifica o prazo da tela.
- `comum_console.py` seleciona **só um quadro por abertura**. Os quatro perfis finos de 28/10 não contêm subclasses
  dos vizinhos 6929/6931/6959/6961; o perfil agregado desses vizinhos é da rodada anterior. Publicar a ausência
  e a origem dos números antigos, em vez de interpolar custos ou tratar repetições como medição dos vizinhos.
- Marcar só o alvo ainda altera os quadros seguintes. As duas aberturas do 6930 acrescentaram uma longa em
  6931 → 6932, e as do 6960 pioraram seu atraso para 14,7 ms. O desconto vazio de cerca de 3,1/3,7 ms é menor
  que a piora de prazo observada, cerca de 3,8 a 3,9/4,8 a 4,9 ms. Calibração não desfaz fase e esvaziamento
  residual; o zero se julga exclusivamente sem essas marcas.
- No perfil fino, a classe comum antiga fica zerada e as oito subclasses a substituem. Conferir os detalhes
  contra cada subclasse, e depois as subclasses junto das outras famílias contra o total. No 6930/6960 são
  69/90 trechos comuns; as 70/91 linhas incluem uma linha API. Não somar detalhes e agregados de novo.
- Contar chamadas efetivas resolve uma ambiguidade, não demonstra redundância: 36/53 chamadas Resolve na rodada
  fina não são os 21/36 segmentos da classe de cor. O custo de uma classe inclui preparo e não é ganho de um
  shader novo. As duas cadeias de brilho somam cerca de 2,35 ms comuns no 6960, com conteúdo diferente entre elas;
  o comum inteiro tem 12,3 ms, dominado por sem textura geral (5,76) e leitura de alvos (3,45).

### Projetar a cadeia inteira antes de acrescentar threads (F5, gravação, seção 32)

- O orçamento é a distância entre entrega do jogo e fim GPU contra o prazo da imagem anterior. Em 28/10,
  42,7 ms para 32,8 disponíveis deixam 9,9 de atraso, ou 10,9 de corte com margem. A cauda pós-Present
  já exclui o trabalho GPU sobreposto ao envio CPU: não somar GPU total novamente. Identificar A, a imagem
  retida, e B, o próximo quadro atrasado, antes de atribuir a causa.
- `BT3_CADEIA_CPU=Q,Q` abre CPU por família e etapa sem comandos GPU novos, independente de `BT3_TEMPOS`.
  `cadeia_cpu.py LOG --quadros Q` confere total, parcelas, soma e fim do Duelo. O teste nativo
  `teste_cadeia_cpu.py --saida ~/prova --base bbc07118` compila o código C++03 real, conserva aninhamento e
  retornos, prova ausência de leituras do relógio desligado e exige os controles negativos. Isso não compila
  o backend XDK inteiro. Não ativar CPU fina junto da GPU fina para atribuir ganho ou aprovar apresentação.
- A classe antiga `outros` contém a varredura estatística `alfa_alto`, antes do primeiro envio GPU; sua
  contribuição foi medida em ~5,4 ms no 6930 da rodada rp32a2810 (seção 33). A VU0 do perfil de desenho
  é a família dos lutadores produzida pela VU1, não evidência de outro interpretador. Tempo de API pode incluir bloqueio/preempção;
  não chamar a diferença CPU menos GPU de espera medida. GetLevelDesc fica em preparo no diagnóstico novo.
- Envio à VRAM GS é trabalho CPU; envio de comandos D3D é outra coisa. Hash por geração, cache pela origem,
  listas alternadas, VU1 direto e shaders compilados no build já existem. Qualquer cache novo precisa mostrar
  trabalho ainda repetido. Nos alvos não houve textura nova/XG; não creditar criação evitada a eles.
- Para consumir prefixos antes do fim da gravação, não basta acordar o desenho cedo: `ed_plano`, `usa_z`,
  `date_area`, `vu_plano` e a entrega de versões dependem do quadro integral. Publicar só prefixos fechados,
  com vida de recursos e última escrita comprovadas, adaptar as consultas ao futuro e conservar uma única
  ordem D3D e um Present. A callback de rodízio VU1 e as liberações têm de ficar depois do último consumidor.
- `reprojeto_console.py DIR --rodada ID` prepara 34 aberturas separadas: controles, CPU, rateio de gravação e
  complemento gf29b. Saves distintos localmente não provam pastas vazias no console. Conferir inexistência
  antes de usar e trocar o identificador inteiro se qualquer pasta já existir. Começar pelos controles e
  CPU dos alvos; analisar antes de gastar os vizinhos. Todas as saídas ficam fora do git.


### Perfil CPU rp32a2810: desligado também precisa de controle (F5, seção 33)

- Zero leituras de relógio com a chave 0 prova esse contrato, não desempenho igual. Os escopos inativos
  ainda podem custar testes por chamada e mudar o código gerado. Nesta rodada as três bases ganharam
  `7169 → 7170` de três vblanks, ausente nos controles antigos, e `frame_end` do 7170 subiu de 15,9 a
  16,1 para 17,8 a 17,9 ms. Não certificar ausência de regressão pela melhora dos dois alvos conhecidos
  ou pelo teste nativo. Alternar as duas builds na mesma sessão, com saves novos; a causa continua por isolar.
- `alfa_alto` confirmou ~5,4 ms no 6930. É estatística periódica por trecho de 60 quadros, não compilação
  de shader de primeira vez. Em VU1 direto ela pode reler índices/vértices de escrita combinada; produzir
  metadados exatos na passagem que já gera os dados precisa de oráculo por desenho e medida sem marcas.
  Mover a leitura para depois de Present pode apenas atrasar o quadro seguinte.
- As 22.303 entradas de escopo no 6960 elevam a amostra CPU a ~8,5 ms, contra 6,5 a 6,6 no controle,
  mas U perde só 0,1 ms. Não descontar a diferença inteira de uma família nem comparar o total com
  os ~4,2 ms de outra instrumentação como regressão do produto. Preparo exclui seus filhos; estado
  contém as APIs de pipe/sampler. CPU menos GPU não isola espera.
- Aquecimento só recebe crédito depois de comparação controlada: zero criação/decodificação/XG nos
  alvos dá zero ms de criação a retirar. O perfil histórico conserva VU0 em 6961 (3,822 contra 3,859 ms),
  sem isolar cache/driver. Aberturas _1/_2 não são a mesma carga antes/depois de aquecer dentro da abertura.
- Guardar SHA256 dos bytes originais, mas recortar no primeiro fim para aplicar o aceite. Continuação
  longa depois do roteiro não é janela adicional. Uma longa marginal, até `-0,0` ms arredondado, continua
  longa se a permanência foi três vblanks. Não trocar permanência na tela por intervalo CPU de apresentação.

### Vizinhos e rateio da gravação rp32a2810 (F5, seção 34)

- Os perfis CPU finos de 6960 e 6961 mantêm 1.220 desenhos VU0 e cerca de 5,96 a 5,98 ms nessa família,
  contra 48 desenhos e 0,17 ms no 6959. O custo persiste no vizinho seguinte, sem ganho de aquecimento
  demonstrado. Não confundir primeira submissão de uma carga maior com um custo transitório removível.
- Um total estável não torna estável sua atribuição a APIs: no 6959, comum/UP passa de 1,275 a 0,260 ms
  entre aberturas e quadro/resto de 0,216 a 1,258, com total 3,131/3,167. Não chamar essa diferença de
  shader frio ou espera localizada sem outra marca que identifique a causa.
- Um par grav b/a por alvo localiza parcelas, não certifica ganho isolado nem ganho de tela. Fecho cai
  ~0,42 ms, constantes crescem ~0,08, saldo ~0,34; total cai 0,327/0,411 no 6930/6960. No 6930, U fica
  -3,4 ms nos dois, apesar de a gravação diminuir. Não recalcular o déficit do produto com marcas ativas.
- No console, uma abertura com `BT3_CORTES=Q,Q` tem só um quadro e não tem rodapé `gpu_falso`.
  Conferir o formato das onze parcelas de `cortes.py`, soma e alvo, sem fabricar rodapé para fazer o leitor
  aceitar. Chamadas de hash incluem acertos; não são os recálculos de página dos picos.
- Nos dois grav*_a, j2 de picos conta 2.335 trocas, contra 2.334 em passos, apenas uma imagem de dois
  vblanks a mais na fronteira. Publicar os dois denominadores; as duas longas são as mesmas. A ausência
  de longa marginal no 7170 desses dois a não restaura F antigo nem dispensa controles entre builds.

### Builds alternadas no 7170: regressão do diagnóstico inativo (F5, seção 35)

- A rp33a2810 alternou três pares c57e807/8c1ec1d na mesma sessão, com saves novos. A longa
  7169 → 7170 apareceu em 3/3 novas e 0/3 antigas; F foi 16,0 a 16,1 contra 17,8 ms, e a folga
  mediana perdeu 0,6 ms. Isso fecha a dúvida entre build e sessão das seções 33 e 34. Não continuar
  atribuindo a ocorrência a variação de sessão nem aprovar um corte pela melhora de outros alvos.
- As únicas fontes de execução alteradas nesse diff são o diagnóstico CPU e seus escopos no backend.
  Retirar as marcas numa cópia recupera byte a byte o backend antigo, com controle negativo de chamada.
  Zero relógios desligado continua insuficiente: construtores/destrutores inativos podem mudar
  instruções, inlining, registradores e pilha. Restaurar produção sem essas marcas e selecionar perfil
  na compilação. Antes de integrar alfa/prefixos, provar código, dados e relocações com o XDK contra o
  controle antigo, fora do console; a prova nativa e a igualdade dos fontes não substituem essa comparação.
- O perfil exato do 7170 mede alfa em 4,723/4,781 ms e VU0 em 14,037/13,980, num total de ~22,3,
  com 37.499 escopos. Alfa já existia na antiga; não confundir seu custo com os ~1,8 ms de regressão,
  nem usar o total instrumentado para ratear o acréscimo desligado. Continua sem prova de shader frio,
  espera eliminável ou troca de cena. O controle novo sem marcas é ~17,8 ms.
- Passos e imagens têm denominadores distintos: nesta rodada as antigas registram 2.335 imagens para
  2.334 passos, tanto em passos quanto em picos, com histograma conservado. Publicar ambos e conferir
  as associações. Não corrigir automaticamente a contagem nem fabricar uma imagem longa adicional.
- **Como provar que a build normal voltou ao código antigo (feito em 28/10):** compilar o `gs_d3d.cpp` de cada
  versão no XDK com as opções da `build_f2.sh` (a cópia numa pasta `gs/` com `som` ligado ao do port, por causa do
  `#include "../som/..."`), desmontar com `link.exe /dump /disasm` (a imagem `collectionui-xdk:light` não tem
  `dumpbin.exe`) e comparar com os rótulos `$M`/`$LN` normalizados, que mudam de número sem mudar o código. Funções
  `inline` vazias ainda saem como COMDATs de um `blr`; conferir no `default.map` que o `-OPT:REF` as descartou.
  Diagnóstico de tempo no caminho do desenho fica atrás de uma chave de **compilação**, nunca só de ambiente.

### A preparação da rodada final da F6 (`plano/F6/09.md`)

- **Serviço de usuário precisa do barramento da sessão.** Neste WSL o systemd está ativo, mas a sessão do agente
  pode chegar sem `XDG_RUNTIME_DIR`. `systemctl --user` então diz `No medium found`; usar
  `/run/user/$(id -u)`, sem elevar usuário nem criar outro serviço root. `f6_final.sh` define essa variável e
  mantém uma única chamada bloqueante de `flock` para a fila inteira, com logs em `~/`.
- **A rede do filme não se reduz às quatro capturas.** O escopo pede hash RGBA por imagem nas duas arquiteturas:
  `f6_filme_hash.c` decodifica os 7010 índices, `f6_final_confere.py filmes` recusa corte, índice repetido e hash
  diferente. O modelo inclui o decodificador real, sem mudar upstream. O `mpeg2test` citado no escopo não está
  neste clone; a referência independente fica explicitamente reprovada, sem renomear o mesmo código como oráculo.
- **Finalizar a fila não significa aprovar a rodada.** O conferente F6 exige todos os casos, códigos, logs íntegros
  por SHA256, carimbos, SHA1 da `.text` e filmes completos. Continua as redes independentes para diagnosticar,
  mas sai 1 em qualquer falha. `FIM` sozinho é término. As propostas antigas de p99 de trabalho não substituem
  o zero de imagens longas no combate da decisão 27; a soma de custo do som ainda tem limite próprio.
- **No WSL, espaço livre no ext4 não mede o espaço do Windows.** Em 28/10 a rodada F6 encheu o disco do
  Windows e morreu após quatro roteiros, apesar de `df` mostrar centenas de GiB livres no volume virtual.
  Guardar todos os rastreios, partes, convertidos, dumps e imagens acumulou cerca de 16 GiB só nesta rodada.
  Após julgamento, conservar logs textuais, gdb, rastro de som para negativos, carimbos e hashes; apagar os
  intermediários de cada caso imediatamente. `f6_final_arquivo.py` não segue links e registra o descarte em
  `retencao.json`. Isso impede repetir `REUSA=1` sobre o caso compactado; os logs conservam o julgamento,
  não os insumos de uma nova comparação. Reservar provisoriamente 16 GiB adicionais no disco físico para
  um caso ativo e a ISO, sem contar os dados existentes; `espaco.json` mede o pico amostrado a cada 20 s.
  Os 40 GB disponíveis nesta retomada bastam para essa reserva, sem acumular saídas entre casos.
- **Retomar conserva reprovações e proveniência.** `f6_final.sh COMMIT BASE DESTINO --retomar` valida a
  origem, os SHA256 dos logs, worktrees limpos e os cinco carimbos. Pula todo caso já registrado, inclusive
  falha; uma interrupção sem registro refaz só esse caso. Metadados são publicados por troca atômica.
  O executor pode mudar apenas ferramentas/documentos/ambientes, mantendo os fontes ensaiados. Sua revisão
  fica em `executores.txt`; não chamar builds antigas de builds do executor novo. Novas durações usam
  `$SECONDS`: o relógio civil recuou 1 s na rodada original e deixou `filme-build` com duração negativa.
  Esse registro é preservado e recusado pelo conferente. Um `.sh` versionado sem bit executável deve ser
  invocado por `bash`; a tentativa original recusada permanece na tabela, com novo caso explícito para o teste.
- **Medida final da retenção da F6:** 21 roteiros, 47,6 GiB de intermediários descartados ao longo da
  fila; pico amostrado da pasta 4.940.568 KiB (4,712 GiB), 2.035 amostras de 20 s, final cerca de 0,67 GiB.
  Essa medida da retomada não inclui temporários externos nem um pico entre amostras. Manter reserva de
  16 GiB físicos adicionais para uma rodada nova, ISO, temporários e margem; não confiar no `df` do ext4.
  Apagar permite reutilizar blocos do volume virtual, sem implicar compactação do VHDX no Windows.
- **Falha de imagem pode ser de identidade ou ausência.** Em `discfusion`, duas lutas usam o mesmo nome
  `luta`: a captura da segunda sobrescreve a primeira e o conferente recusa o quadro, mesmo com 26/26
  PPM iguais. Em `f6_final`/`f6_final_start`, a marca de retorno e `fim` coincidem; falta o desenho seguinte
  para capturar a marca nas duas arquiteturas. Registrar como captura/âncora reprovada, sem afirmar
  diferença de pixels nem retirar a imagem exigida. A referência antiga do Data Center, anterior à senha
  e ao Replay, também precisa de revisão explícita; não regravar automaticamente só para obter código zero.

### Metadados exatos do alfa (F5, gravação, seção 36)

- O alfa exato existe só na build com `BT3_ALFA_ORIGEM` (`build_f2.sh` com a variável, `headless.py --alfa`): guarda
  um byte por desenho no jogo de listas, em memória comum. Na VU, só `misc[3]==3` consulta os alfas dos vértices
  referidos; as demais camadas usam `color0[3]`. A união de fusões inclui somente trechos não vazios. Aplicar a
  máscara no desenho fechado, mantendo nativas/count fora da amostra e preservando os dois contadores. O limite
  continua sendo `>128`, não `>=128`.
- **Chave nova em caminho quente é de compilação, não de execução.** A primeira versão testava `BT3_ALFA_FORA` a cada
  vértice no `put`; é o mesmo custo desligado que fez a longa do 7170 (seção 35). Com a chave na compilação, a prova
  de "desligado sem regressão" vira texto e objeto: `alfa_igual.py BASE` exige o texto da main nos fontes do console
  com os blocos tirados, e os objetos sem depuração da build normal têm de ser os da main. Ligar a gravação ao
  backend por um símbolo (`gGsAlfaOrigem`) para que uma build com a chave só de um lado não feche a ligação.
- O falso compara cada desenho de cada quadro com a varredura original na build com o alfa. No D3D,
  `BT3_ALFA_CONFERE=1` repete a varredura somente na amostra periódica e acusa diferenças no diário;
  essa abertura tem custo de oráculo e não serve para anunciar ganho em U. Nenhuma leitura dos buffers
  combinados foi movida para depois de Present. Os metadados viajam no mesmo rodízio das listas.

### Ensaio dos prefixos no falso (F5, gravação, seção 36)

- `BT3_GS_PREFIXOS=1|2` existe somente no backend falso. Publica até `drawCount-1`, pois a última vaga
  ainda pode fundir. Uma fila de oito descritores tem um consumidor e drena antes da entrega normal;
  o consumidor confere novamente os dados referidos, a sequência e versões lógicas de alvos. Atrasos
  de 1/5/20 ms cobrem a primeira leitura de cada quadro. Não há interpretação de D3D concorrente.
- **Um ensaio que carrega todas as barreiras mede a barreira, não a cadeia.** O modo 1 marcava as cinco consultas
  integrais e deu "teto 0"; olhando cada consulta, só o `ed_plano` lê a lista inteira e só um marcador DATE (o 94 do
  6960, que olha até o 1342) prende o resto. O modo 2 faz o censo das regras reais (plano previsto, z da visita, DATE
  curto) e a curva do relógio da gravação; `prefixos_teto.py` simula C/U por desenho com o perfil fino do console,
  calibrado nos P/U sem marcas. Antes de declarar uma partição inviável, listar o que cada consulta ao futuro lê de
  verdade e quanto custa a alternativa que não muda a imagem.
- A versão lógica de alvo não é um snapshot dos recursos D3D; o teto não conta fila, disputa de memória/SMT, lotes
  pequenos no buffer de comandos nem plano previsto errado. A integração `BT3_GS_LOTES` continua exigindo as provas
  da seção 28 e o console.

### Alfa ap35a2810: medir o que saiu do filtro e conferir os descartes dos picos (F5, seção 37)

- Com `BT3_PICOS=36`, a melhora pode retirar o quadro inteiro do log: `picos_escreve` só publica se o intervalo
  de apresentação ou o período do jogo ultrapassar o limiar. `picos: tela` só publica permanências diferentes de
  dois vblanks. Associações completas e histogramas conservados provam a ausência da longa, mas não fornecem
  J/G/P/U ou F individuais, nem margem de 1 ms. Não transformar os 5,4 ms do perfil histórico ou um teto de
  modelo em ganho líquido medido. U do quadro A, retido na tela, é diferente de U do seguinte B atrasado; a
  linha de B pode ainda revelar a folga anterior de A, quando existe.
- Uma mutação sem âncora de `descarte: 0 pressões` pode atingir primeiro `picos:   quadro` no boot, em vez de
  `gs_d3d:   descarte:`. O primeiro negativo da ap35 foi aceito pelo leitor que só conferia o resumo. Conferir
  os dois formatos e ver os dois negativos saírem com 1; também exigir que a mutação alterou o texto e que a
  recusa veio da regra pretendida. Zero em `passos` não substitui os recursos individuais e os resumos.
- A ap35 testou o alfa selecionado por ambiente, antes da chave de compilação: base perdeu 0,3 a 0,4 ms no
  6960 contra main, alfa perdeu mais 0,2 a 0,3. Não transferir esse custo à versão com os blocos ausentes da
  compilação, nem usar o ganho repetido de uma versão para certificar o código gerado ou a imagem da outra.

### Pesquisa de mods nativos: branches, forks e licenças (29/10/2026)

- A pesquisa do Tag Team encontrou um fork público do próprio autor pela lista de forks, embora a busca por
  nome ainda não o mostrasse. Consultar a API paginada e `git log --all`, além do README da branch padrão.
  `tagteam-exp` tinha quatro vistas fora da `main`; no projeto independente, a branch atual era `decomp-native`,
  enquanto a padrão ainda mostrava a implementação antiga por recompilação estática. Fixar commit e data das
  fontes, conferir código e release, e distinguir nota histórica de correções posteriores.
- A licença também depende da revisão: o upstream passou de MIT para AGPL em 14/10, antes das quatro vistas.
  Não aplicar o rótulo MIT antigo ao código novo. As fontes, os limites e a opção conservadora de somente
  referência estão em [pesquisa/05-tag-team.md](pesquisa/05-tag-team.md).

- **Falha de imagem pode ser de identidade ou ausência.** Em `discfusion`, duas lutas usavam o mesmo nome
  `luta`: a captura da segunda sobrescrevia a primeira e o conferente recusava o quadro, mesmo com 26/26
  PPM iguais. Corrigido no `roteiros.py imagens` (a segunda luta é `luta_2`; as outras 20 listas ficam
  iguais), e o `compara_imagens` recusa nome repetido na lista pelo nome, antes da âncora: um rótulo fixo
  para um evento que se repete é o erro a procurar. Em `f6_final`/`f6_final_start`, a marca de retorno e
  `fim` coincidiam e faltava o desenho seguinte para capturar a marca nas duas arquiteturas: a armadilha
  do Torneio (9c-3, acima) de novo. O roteiro ganhou `quadros 2` depois da marca. Antes de rodar um roteiro
  novo com `IMG=1`, conferir que nenhuma `marca` é a última linha antes de `fim`. Nunca registrar falta ou
  âncora errada como diferença de pixels, nem retirar a imagem exigida para passar.
- **Referência de telas se regrava revisada, nunca para obter código zero.** A do Data Center era anterior
  à senha e ao Replay (`eb968268`); as do final mudam no `fim` pelos dois quadros. A rodada das lacunas
  (`f6_final.sh ... --lacunas`, 09.md seção 7) regrava as três pelo caminho documentado (`REF=1
  roteiros.sh NOME`), guarda a antiga como `NOME.telas.anterior-SHA8`, e o `f6_final_confere.py
  revisa-referencia` exige a diferença explicada pelo roteiro: o Data Center igual à antiga até a entrada
  na senha (35 linhas, a menos dos números de linha) e terminando na linha 165; o final igual menos o
  `fim`, dois quadros depois. Revisão reprovada devolve a antiga. Cada regravação aceita vai a
  `~/referencias/PROVENIENCIA.tsv` (commit, rodada, SHA256 da antiga e da nova).
- **Refazer só os reprovados é outra rodada, com lista fixa.** O `--retomar` não serve depois de mudar
  roteiro ou ferramenta usada pela build ensaiada: as árvores isoladas são do commit antigo. O `--lacunas`
  pede destino novo e commit novo, roda só a lista `LACUNAS` do conferente (os reprovados e o que eles
  exigem: builds, objetos, `.text`, a ISO do leitor, os negativos) e grava a lista na origem; o conferente
  recusa outra lista e nunca imprime a frase da aprovação integral nesse modo, porque os outros casos são
  de outra build. Ao refazer com commit novo, conferir os nomes que a rodada usa entre casos: o
  `teste_iso_convertida.py` passou a gravar `bt3-x360.iso` (`99b6e18`), e o `leitor-iso` ainda pedia
  `convertida.iso`, o que daria tudo FALTA; agora o caso exige a ISO presente antes de testar.

### Pilotos da F7 no Deck (28/10/2026)

- O módulo do instalador foi renomeado de `iso_convertida.py` para `convert_iso.py`. A leitura
  da F7 precisa importar o nome novo; caso contrário manifesto, cobertura e negativos nem iniciam
  (`ModuleNotFoundError`). Conferir a importação na base atual antes de reservar o emulador.
- `f7_missao_fluxo.txt` conserva a sequência de `missao.txt` entre boot e fim, que continuam intactos
  no roteiro original. Os pilotos acrescentam a saída e a gravação por Opções. O cartão 29/30
  nasce em `boot_novo.txt`; `prepara missoes 29` só escreve os bytes cleared dos ids 1..29,
  com as mesmas proteções dos passos de teste. Não prepara o ganho nem o bit de Sobrevivência.
- `espera forma L ID`, `espera blast L N` e `confere membro L ID TRAJE VARIANTE MIN MAX`
  observam o membro ativo. `BT3_F7=1` registra pedido, classe, custo e queda do estoque, sem
  chamar a função que pede transformação. As imagens e a memória incluem os pontos do piloto.

- A grade de personagens tem sete colunas: o id 1 fica na primeira coluna da segunda
  linha, não na segunda célula. Confirmar a célula por `gCharSel->cells` no gdb antes
  de repetir a rede inteira. Com New Game, a segunda célula só tem a forma 13 e pula
  a janela de formas; um X excedente passa a escolher o COM, e as direções seguintes
  atingem outra fase. O ensaio acusou ids 13/13 e arena 0; usar BAIXO e aguardar o
  carrossel preserva os quatro X do id 1 e os três X do adversário 25.
- No New Game, BAIXO quatro vezes nos estágios desvia a coluna nas células
  bloqueadas e termina na arena 3. CIMA duas vezes passa pelas linhas 5 e 4 na
  coluna 0, ambas liberadas, e chega à arena 5. A conferência da luta montada
  deve permanecer antes de testar recurso ou transformação.

- Reabrir um cartão não muda a ordem dos arquivos do jogo: a x86 deve continuar lendo
  `gamedata` original, e só a PPC recebe `BT3_DATA` e `BT3_CONVERTIDOS` da conversão.
  Passar os dois à x86 derrubou o reabrir depois da Missão 0 no Deck (RC 139).
  O executor dos pilotos usa `~/wsl.lock` por padrão e mede também o espaço físico
  livre do C: antes das builds e de cada roteiro; `F7_MAQUINA=Deck` conserva a prova
  e a trava específicas do Deck. Identificar a máquina nos tempos: a rodada final de 29/10
  voltou ao Deck, e não fornece uma razão de velocidade medida contra o WSL.
- **O lote pode acabar sem passar pela auditoria final.** O `set -e` do executor para no
  `roteiros.sh` reprovado; na transformação da F7 ele deixou de medir os bytes, conferir
  comportamento/negativos, produzir cobertura e chamar `save_mc.sh`. Conferir `RC` e `FIM`
  antes de chamar o lote aprovado. Completar as conferências sobre as saídas preservadas
  e rodar a prova do cartão sob a mesma trava, sem esconder o RC=1 nem repetir horas de emulação.
- **Comportamento, pixels e hashes não dispensam memória.** O piloto transformou pelo R3,
  debitou o custo e retornou ao movimento em todas as redes; os 1.728 hashes e 14 PPM eram
  iguais. Ainda assim, `memdiff` recusou o contexto conflitante `EftDisc`/`EftODisc` no fim
  e regiões do trabalho da luta e do buffer de modelo nos pontos. Guardar um único caso
  reprovado para diagnóstico; não ampliar classes conhecidas sem explicar bytes, leitor e vida útil.

### Receitas de cartão da F7 (etapa 2, 28/10/2026)

- **Cartão avançado é receita, não arquivo.** `port/x360/receitas/NOME.txt` diz o que exigir do New Game, o que
  escrever (só campos de `campos.txt`, ou `Save_AddItem`/`Save_AddMoney`) e o que o jogo tem de produzir. O roteiro
  aplica com `receita aplica [NOME]` (cartão vazio, `BT3_DESBLOQUEIO=1`, menu principal) e confere em memória com
  `receita confere antes|depois [NOME]`; `f7_receitas.sh x86|ppc|antes|verificadores` gera e confere tudo fora do
  git ([F7/02](plano/F7/02.md)). Nunca versionar o cartão; a receita e a assinatura dela bastam para refazê-lo.
- **Medir o New Game antes de acreditar na leitura.** O `exige` de cada receita é conferido contra a memória: a música 7
  que o filme final "liga" já vem ligada no New Game, e a receita parou ali. Gere o cartão de antes (`modo antes`) de
  toda receita nova antes de escrever o roteiro do marco.
- **Os menus mudam com o estado da receita.** Com a Sobrevivência fechada o Ultimate pula a placa (Disc Fusion a dois
  `BAIXO`, não três); a lista do menu principal é montada no `MainMenu_Init` (esferas escritas depois só mostram o
  Shenlong após sair e voltar); o carrossel da História e a lista de episódios perdem toques sem `ritmo 4 60`; a
  confirmação da loja abre em "cancelar" e a placa "comprado" só fecha com X. Roteiro copiado de um caso com
  `desbloqueia` não vale sem conferir a contagem de toques.
- **A x86 sem janela não escreve `mc: gravou`.** A prova de gravação ali é a sequência 15, 16, 0 do McFlow depois da
  receita, mais o próprio cartão. Um negativo de soma que só vira um bit de byte ímpar deixa uma palavra conferindo, e
  o jogo aceita (regra do PS2): procure um estrago que `save_entre.preve` recuse de fato.
- **O cartão de antes tem de recusar o marco.** Uma receita cujos `depois` já valem antes do evento não prova nada (a
  primeira versão do recorde da Sobrevivência só conferia preservação); o `valida` e o `confere --antes` recusam.

### Dois controles e duas vistas na F7 (etapa 3)

- `jogador 1|2` escolhe a porta dos próximos `aperta`, `segura` e `gira`. É seleção na leitura do arquivo,
  guardada em cada passo; `inclui` conserva a escolha. Os roteiros antigos começam em 1. `juntos B1 B2 N` segura
  os dois botões no mesmo quadro (`0` neutro). O soquete 0 prepara o par e avança o relógio uma vez; o 1 só lê a
  cópia. Ambos continuam dados como conectados pelo teste. Desconexão/quadrante físico pede o console sem roteiro.
- `BT3_DOIS=1` observa os estados reais dos seletores, os pares preparados e, no backend falso, as tesouras,
  os índices 3D por metade e o hash das matrizes das duas câmeras. `BT3_PAD_REC` grava os bytes efetivamente
  devolvidos pelo `scePad2Read`; `f7_dividido.py entrada` cruza todos os pares com o log e exige a mesma quantidade
  de quadros, escolhas, ações de cada lado, pausas, resultado e retorno. Não basta comparar logs entre si.
- **Cancelar não é CÍRCULO no padrão do jogo.** No seletor, `PADG_TRIANGLE` volta da lista de itens à grade;
  CÍRCULO não a cancela. Observar `CharSelSide.state` (2 para 0 só no lado 1) recusou o primeiro ensaio que
  apertava o botão errado e ainda chegava ao fim.
- **Nem todo Blast 2 toma a tela cheia.** O Kamehameha carregável (ação 0x10F) manteve as duas vistas; a investida
  de Goku Early (`L2+CIMA+TRIANGULO`, `BtlSuper_RequestCut`) forneceu a transição real. O verificador exige
  geometria 3D sob tesoura cheia e, depois, as duas metades, além do menu novamente cheio. Não se altera câmera
  nem bandeira de prioridade para fabricar essa prova.
- **Uma linha de teste precisa acabar antes do stderr.** No backend falso, o hash da lista vai ao stderr.
  O stdout bufferizado cortava algumas linhas `f7v:` no meio ao juntar `2>&1`, parecendo uma janela menor.
  `fflush(stdout)` após cada linha de observação preserva os registros; o verificador exige a janela inteira,
  sem baixar o denominador para acomodar linhas perdidas.
- `f7_dividido.sh --servico` arma uma única fila sob `flock ~/wsl.lock`, na própria worktree, com builds do HEAD,
  roteiros sem mapa, imagens/memória, pares gravados, listas do backend falso, negativos e save. Precisa de
  `F7_SAIDA` nova fora do repositório e `BASE_X86` preservada de `0a9cccb1`. Os resultados vão a logs por passo;
  `resumo.txt` termina em `FIM RC=0` somente depois de tudo. A espera é do shell, sem ler logs em andamento.
- A `.text` da base F7/02 recompilada nesta worktree é `0e10191e83bed8268e133ff56a24504a27c7ea28`, posterior à
  referência F6 `43444ea4d03a6d448aa1ae74a631e35b356a7caa`: a etapa 2 já acrescentou testes. Para a etapa 3, comparar
  os objetos sem depuração com essa base; `x360_roteiro.o` e o carimbo de `x360_passos.o` podem diferir. Preservar
  também a cópia de ligação `ligar/menu_menu_za_d.o`, gerada de `obj/menu_menu_za_d.o` por
  `objcopy --redefine-sym pow=Port_PowDuplo`, ao usar o verificador recursivo de objetos da F5.
- **A corrente tem duas descrições do mesmo trabalho.** `EftChain_Init`/`Update`/`Term` usam `EftArc` (0xF10);
  `EftChain_Draw` usa a vista parcial `EftChainWork`, lê `arg.objId`, `type` e `flags` nos mesmos deslocamentos
  e delega a `DrawStrands`. O contexto deve escolher `EftArc` completo, exigindo esse conjunto de vistas, em vez
  de recusar a classe ou aceitar só o tipo parcial. O +0x3C do argumento é enchimento de `EftChainArg`, copiado
  como `EftArcArg.unk3C` no init e sem leitor; só esses quatro bytes ficam inativos.
- **Brilho devolvido à lista livre ainda guarda posições calculadas.** `EftGlow_FreeParts`/`StepParts`
  conservam só `next` nas partículas livres. Na volta da investida, 70 livres e nenhuma ativa produziram
  116 palavras `float-proximo` e 11 fora do formato na arena. Conferir dono, capacidade, limite de 70 entregues,
  alinhamento, elos, ausência de ciclos e partição das listas nas duas arquiteturas, como na aura. Comparar
  integralmente as partículas ativas; nas livres, só `next`. Não ampliar tolerância nem aceitar classes por teto.
  `teste_memoria_luta.py` adultera também o dono, a contagem e os elos do brilho, e as flags da corrente.
- Uma rodada interrompida sem `FIM RC=0` não passou, mesmo se as imagens coincidirem. Preservar os artefatos,
  corrigir a causa demonstrada nos dumps e lançar pasta nova com **as duas** variáveis `F7_SAIDA` e `BASE_X86`.
  Retomar o script sem `BASE_X86` só recusa a chamada, antes de criar serviço ou conferir qualquer rede.

### Censo do elenco da F7 (etapa 4, 29/10/2026)

- **Escolha por estado, não por toques.** A condição `time L CAMPO N` lê a TeamSel (personagem sob o cursor,
  passo da escolha, traje, linha, coluna, placa, estágio, membro em escolha): cada `aperta ... ate time ...` para
  no quadro em que a tela chegou lá, e o rastro diz o que o jogo deu. A grade (15 linhas de 7, com volta nas duas
  direções) e a lista de estágios do Duelo saem da própria x86 (`f7_elenco.py sonda`, gdb), fora do git.
- **Uma luta em time carrega dez personagens.** Cinco contra cinco no Duelo e `termina luta perde apos 4 troca`:
  cada KO faz o jogo trocar o membro e carregar o próximo pelo `BtlLoad_StepChara`. Sem o `troca`, o golpe no
  lado 0 sai dois quadros depois do quarto KO do lado 1 e o quinto membro dele nunca carrega (a recarga do slot
  fixo é uma por vez). O `rastreia elenco` registra cada carga concluída lendo o slot fixo e a forma do lado.
- **O que depende de quê.** O rosto do HUD é `8 + id * 2 + lado` (cada id dos dois lados); a voz é `0xC7B + id`
  com a voz do New Game e `0xBDA + id` com a outra (Opções, página do som, voz); a variante 1 (danificada) não é
  selecionável, só o choque de raios perdido e o Ultimate com a bandeira 0x2000 a carregam.
- **Sair das Opções com algo mudado pergunta se grava** (McFlow 4, estado 32): `aperta TRIANGULO ate mcflow 32` e
  o laço do "sim" do `opcoes.txt`. Na grade de estágios, a placa da música é a coluna 6 e nela o BAIXO não anda:
  varrer a linha com sete DIREITA. Os estágios 4 e 27 não estão no Duelo, só no Torneio.
- **Ssh dentro de um script lido pelo stdin come o resto do script.** `echo ... | bash` com um `ssh deck "..."` no
  meio parou em silêncio depois dele; use `ssh -n` ou grave o script num arquivo antes de rodar.
### Medir antes de integrar e comparar builds do XDK (F5, gravação, seção 38)

- **Os `.obj` do `cl` nunca saem iguais** (carimbo do COFF, linhas da depuração): `cmp` acusa todos os 348. A prova
  de que uma chave de compilação desligada não muda a build normal é a desmontagem: `xdk_objetos.py RAIZ A B` roda o
  `link /dump /disasm` de todos os objetos na imagem do XDK, normaliza os rótulos que dependem da linha (`$M`, `$LN`
  e os rótulos C viram `$nome$NNN`) e compara as funções do `.map` (os `__unwind$N` mudam de número com qualquer
  função nova no objeto: contar por objeto). `--espera-diferente` diz quais podem mudar; sem ele, a mesma comparação
  tem de sair com 1 numa diferença real.
- **Uma medida nova no caminho da gravação vai na build de perfil, chave de compilação até o `c89.py`.** O `gs_draw.c`
  passa pelo `c89.py`, não pelo `cl` do backend: a chave do `build_f2.sh` tem de chegar aos dois, como o alfa.
  O relógio por desenho (`BT3_RELOGIO_GRAV`) escreve os carimbos pela thread de desenho, depois do `cadeia_fim`,
  quatro linhas por quadro, para não pôr o diário no tempo do quadro medido.
- **O controle da mesma build precisa da sua própria linha.** Com `BT3_PICOS=36` um quadro que melhora some do log
  (seção 37); comparar a abertura com a medida contra uma sem ela pelo picos perde justamente os quadros bons. O
  relógio fecha cada quadro da lista com G, P e U desde J, e `BT3_RELOGIO_MARCAS=0` tira só os carimbos.
- **Uma integração que muda dependência e tempo ao mesmo tempo não se prova.** O `BT3_GS_LOTES` começou pelas duas
  consultas ao futuro (plano previsto, DATE curto) com o envio ainda na entrega: a captura igual prova a imagem sem
  o envio por lotes no meio, e só depois o envio muda o tempo.
- Teste nativo de código do 360 com g++: `unsigned __int64` só compila com `#define __int64 long long` (um `typedef`
  não aceita o `unsigned` na frente).


### Analisar o relógio e a imagem dos lotes (F5, gravação, seção 39)

- O modelo C normaliza os carimbos pelo G da própria abertura com marcas. Para retirar o efeito delas, aplicar
  essa fração ao G do controle da mesma build/repetição e recalibrar P/U nesse controle; o comando sem essa troca
  ainda usa as constantes históricas. Conservar também o resultado original para reproduzir a comparação.
- O perfil fino anterior ao alfa não contém o rateio da build com alfa. Trocar só o total escala também o antigo
  custo inicial do alfa. Publicar a hipótese do rateio e a sensibilidade sem `outros`, sem somar um ganho antigo
  à recuperação do cronograma; prazo de um quadro que sumiu do picos continua sendo referência, não nova medida.
- `compara_quadros.py` procura `frame_NNNNN.ppm` no segundo diretório, mesmo ao comparar duas capturas do console.
  Criar links fora do git; exigir todos os números e dimensões e igualdade exata. Seu código 0 significa medida
  produzida: falta de referência ou um pixel diferente não reprova por si, e 100,00% pode ser arredondamento.
  Na li37 as capturas cheias são 853x597, não o tamanho alocado do alvo 864x608. Recalcular o FNV do arquivo inteiro
  para associar a captura ao diário, preservando também SHA256.
- Captura cheia para a GPU e lê/grava a imagem: as seis li37 têm 20 imagens de quatro ou mais vblanks no combate,
  até 22. Não transferir esses histogramas ao aceite de desempenho ou à exceção E; os relógios sem captura são
  outra evidência. A longa marginal 7109 → 7110 dos perfis sem alfa também não vira troca de cena por hipótese.

### Enviar durante a gravação com a dona do D3D livre (F5, gravação, seção 40)

- Uma vaga com produtor esperando apenas o consumo CPU permite sobrepor GPU e gravação sem tornar todas as tabelas
  concorrentes de uma vez. O consumidor precisa voltar ao seu laço entre faixas; esperar novos desenhos dentro de
  `frame_end` congela a Guide. Publicação da VU1 combinada exige `sync` completo antes de sinalizar a vaga.
- **Resolver para liberar a EDRAM pode mudar DATE sem corrida nenhuma.** A fonte do DATE pode ser a própria textura
  do alvo; um Resolve extra no meio dos seus leitores muda o alfa lido por alias. A primeira implementação conserva
  cada sequência inteira numa faixa. O teto que supunha só 64 de consulta não prevê essa barreira.
- **Cor ou z que só nascerão na entrega não podem receber prefixo.** Sem cor, `ed_fim` perde pixels antes de
  `alvos_sem_textura` criar a textura; sem restauro de z, a faixa seguinte limpa a profundidade já escrita. Recusar o
  envio antecipado nesses casos, não consumir e tentar reparar no fim. As duas guardas têm sabotagens na auditoria.
- O `cleared` próprio do desenho deve sobreviver por versão entre retratos parciais. Antecipá-lo na gravação muda a
  seleção de texturas. Filas de profundidades e pendências só trocam na entrega final, como a cerca de reaproveitar VU1.
- **A imagem que a Guide repete tem de continuar completa.** Sem FXAA, o ponteiro da imagem anterior pode ser um alvo
  que os prefixos já modificaram. O candidato só envia com a imagem anterior na textura própria do FXAA. Restaurar a
  EDRAM entre faixas não resolve sozinho a posse dessa imagem.
- Uma amostra integral como `alfa_alto` não pode virar amostra só do primeiro prefixo. Isso retira trabalho apenas da
  abertura ligada, alterando custo e denominadores. Conservar a varredura inteira no fecho, com e sem alfa.
- Build nova numa worktree sem `gen/data` pode ligar com centenas de stubs e parecer válida. Gerar dados pelo
  `gen_data.py --asm asm`, fazer a x86 antes da PPC e conferir stubs antes de executar. As tentativas preliminares sem
  esses dados não contam como execução do jogo. Não copiar `.s` com `incbin` de outro caminho. Os logs da seção 38 tinham 450 stubs, sem as 72 tabelas; a referência
  `9f2cdb49...` era dessa ligação incompleta. Com dados gerados, a preliminar da seção 40 tem 104 stubs e `43444ea4...`:
  comparar base e final com dados equivalentes, sem confundir mudança de ligação com mudança dos fontes.
- Com envio parcial, `msFim` vai do primeiro lote ao fecho e inclui os intervalos em que a gravação trabalhou e a dona
  D3D ficou ociosa. Não compará-lo como CPU ocupada nem como F integral antigo: medir prazo da imagem e J/G/P/U.
- Sessão de agente sem `XDG_RUNTIME_DIR`/`DBUS_SESSION_BUS_ADDRESS`: `systemd-run --user` pode dizer `No medium found`
  mesmo com o gerenciador do usuário vivo. Conferir `/run/user/$(id -u)/bus` e passar explicitamente essas duas
  variáveis ao disparo e ao comando do marcador de espera. Não deixar marcador que sai falso só por faltar o barramento.
- **Comparação que já difere na referência não leva critério zero.** Entre `x86gv` e `ppcg` a build normal difere em 11
  quadros do duelo desde a etapa das threads; a conferência dos lotes exigiu zero e perdeu a rodada depois de duas horas.
  Antes de armar, rodar cada comparador nos logs da última rodada de referência e escrever o critério como "igual ao da
  normal" (mesmos quadros e hashes), com cópias de um quadro a mais, um a menos e um hash trocado vistas falhando.
- **O GCC do WSL não compila o `gs_d3d.cpp`.** Um método de `D3DDevice` que o XDK não tem só aparece no `cl.exe`: o
  `KickOff` é do `D3DXps`; no `D3DDevice`, quem manda a fila à GPU sem esperar é o `InsertFence` (só na thread dona,
  fora de tiling). A auditoria do protocolo confere cada chamada contra a lista conferida no `d3d9.h`.

### Uma chave de ambiente em 0 não desliga o que roda antes dela (F5, gravação, seção 41)

- **A `ctl` (tudo desligado por ambiente) tem de bater com a build sem a variante antes de qualquer conclusão.** Na
  `le40a2910` a build dos lotes com as duas chaves em 0 atrasou 56 imagens na luta contra 3 da normal: o `gs_lotes_passo`
  esperava o desenho do quadro anterior e só depois perguntava ao backend, onde a chave era lida. Toda espera, trava ou
  laço de uma variante sai antes de qualquer sincronização quando a chave está em 0, e o controle por ambiente só vale
  depois de ser visto igual à build normal no console.

### Provar no host que uma otimização de `src/` dá os mesmos bits (F8, item B, `plano/F8/11-cpu-vu0.md`)

- **Reaproveitar resultado da VU0 emulada exige olhar o estado que ela deixa.** As rotinas de `vu0_a.c` escrevem em
  `gRefVu0` (vf, ACC, Q, flags); pular uma chamada só vale se a última escritora de cada registrador continuar a mesma.
  O teste compara o `gRefVu0` inteiro depois do desenho, e o mutante "ordem trocada" mostra que essa comparação pega.
- **Esta máquina não tem a libc nem a libgcc de 32 bits** (`gcc -m32` compila e não liga). O `teste_explosao.py` liga
  sem libc: `_start`, `write`/`exit` pelo `int 0x80`, as funções de memória e a divisão de 64 bits em
  `teste_explosao_rt.c`; os headers da libc pedem um `gnu/stubs-32.h` (vazio) e `-idirafter /usr/include/<multiarch>`.
- **`objcopy --weaken` enfraquece também as referências que faltam**, e o link estático liga uma função fraca não
  definida ao endereço 0: o teste caía em `0x00000000` sem nenhum erro de link. Enfraquecer só os símbolos definidos
  (`nm -g --defined-only` e `--weaken-symbol`).
- **O gcc põe as funções pequenas do mesmo arquivo dentro da que se testa** (`EftBurst_SetTexture`,
  `EftBurst_PutModelEnvEnd`): um stub delas não intercepta nada. O teste fornece o que elas chamam (`Tex_Upload`, `gGfx`).
- **Uma multiplicação por 1,0 que a otimização introduz depende do modelo de float de cada build**: no PC a divisão da
  VU0 nunca dá denormal nem infinito, no 360 (`float360.c`, FPU nativa) dá. Conferir nos 2^32 padrões de cada modelo
  (`--identidade`, uns 3 minutos por variante) e o `dumpbin /disasm` do `.obj` velho e novo atrás de `fmadds`/`fnmsubs`.
- Numa worktree nova `port/build/` não existe: `cp -a .../port/build/gen port/build/` cria `port/build` com o conteúdo
  de `gen` (sem a pasta `gen`). Fazer `mkdir -p port/build` antes.
- Uma build disparada com a árvore suja leva `diff:` diferente de `da39a3ee5e` no carimbo: fazer o commit antes do
  `build_f2.sh` para o log do console apontar um commit.

### Queda na relocação: diagnóstico da pilha (28/10/2026)

O LR dentro de `Res_RelocateOffsets` pode apontar para a chamada da guarda dentro dela e não para quem pediu a
relocação. O filtro do 360 registra agora r3..r10 atuais e r28..r31 preservados, com os 64 bits (podem ter mudado desde a entrada), identidade das threads,
vblank, quadro, fase e até 12 elos da cadeia do r1. No ABI do XDK, o elo em `0(r1)` aponta para o quadro anterior;
o retorno salvo está em `anterior-8`, não em `r1+4` como no ABI Linux PPC. Referência: [exemplo de instrumentação
Xbox 360 da GDC 2012, páginas 2 a 5](https://media.gdcvault.com/gdc2012/slides/Programming%20Track/Adisak_Pochanayon_CPU_Instrumentation_Handouts.pdf).
Cada leitura usa SEH local; alinhamento de 16, progressão crescente e alcance de 16 MB limitam a caminhada.
São candidatos a retorno: folhas, prólogos incompletos e chamadas de cauda limitam a interpretação.
`teste_pilha360.py` exercita memória sintética; `--mutante` retira a guarda de progressão numa cópia e tem de falhar.
A fase passa da inicialização para menus/carga ou luta no `Port_StateLog`, em vez de conservar o rótulo da reserva
inicial durante toda a sessão. O encerramento e a saída ao dashboard também recebem rótulos próprios. A integração SEH e os endereços reais ainda exigem compilação XDK e console.


### Arquivos fora das faixas cadastradas: transições de cenário

`conv_tool --disco` passou sem erro mesmo sem os ids 0x1BF/0x1C0. Eles ficam entre o fim dos cenários (0x1BE)
e o início dos menus (0x1C1), e `BtlLoad_StepStageChange` os lê diretamente, sem `Sprite_Unpack`.
O verificador dos ganchos não cobre esse leitor. Conferir também as chamadas `File_Request3` e os ids derivados;
um censo de formatos cadastrados não mede as omissões do próprio cadastro.
O formato está em [transicao.md](formatos/transicao.md); os dois arquivos têm a mesma estrutura completa.
O modelo da transição usa deslocamentos de imagem em bytes; o `TexFile` das partículas usa palavras.
Os triângulos têm cores RG/BA lidas como u16, que também precisam de troca.
O teste negativo da assinatura acusou uma build de conversor anterior à guarda: recompilar a ferramenta após
alterar seu fonte faz parte da prova, assim como recompilar o jogo. `headless.py` agora pode ser importado sem
iniciar uma build; o caso isolado reutiliza suas flags e a preparação dos leitores originais.

A instalação passa a exigir marca de versão 3 no instalador e no leitor do console. Uma ISO versão 2 já instalada
continua com as transições cruas mesmo após recompilar o `.xex`. É preciso reconverter a ISO americana original,
sem usar uma convertida como origem. `teste_iso_avisos.py` exercita também a recusa explícita da versão 2.

**Efeito que some só no BT4: conferir primeiro se o port pede o mesmo arquivo que o B14** (pendência 41, 14/11/2026).
O planeta destruído de South City aparecia no console sem explosão nenhuma; parecia defeito do backend (os desenhos das
partículas iam à GPU, uns 200 por quadro), mas era o arquivo: o B14 trocou a escolha do BT3 (0x1BF/0x1C0) por
0x1BB + o byte +0xC do registro de informação do cenário (SLUS_219.78 0x240940), e no disco B14 o 0x1C0 é a transição
sem explosão (planeta sem a bandeira 0x800 e as sete CLUT das partículas zeradas), que só quatro cenários pedem.
Ordem que teria poupado a rodada: (1) comparar a assinatura dos picos com a do BT3 (`qd_planeta`: ~3.200 desenhos e
11 a 12 mil vértices; aqui ~210 e 7.500, sem a segunda passada do planeta); (2) os números dos arquivos candidatos
(`bt4_transicoes.py DADOS`: grupos do modelo e alfa das CLUT, sem byte do jogo); (3) o leitor no SLUS do B14 (um
desmontador MIPS de poucas instruções basta; `gp` 0x304270, o `lw -22160(gp)` é o `gBtlStage`). O conversor estava
certo: todo arquivo com a receita certa e só o índice errado passa em qualquer conferência de conversão.


Na investigação `queda-relocate`, a espera única pelo `flock ~/wsl.lock` ficou mais de 70 minutos sem obter
a trava, acima do dobro do teto de 30 minutos preparado para a reprodução PPC inicial. A espera própria foi
encerrada pelo PID, sem sinalizar o detentor ou as demais filas. Não confundir compilação PPC, conversão e
casos nativos aprovados com execução PPC: a reprodução e os critérios de jogo ficaram pendentes.


### A ISO sintética do teste de fluxos acompanha a versão do leitor

Depois de exigir a ISO versão 3, o `teste_som360.sh` ainda fabricava a marca versão 2. As três
rodadas positivas falhavam na recusa da ISO antes de testar qualquer fluxo; os mutantes também
falhavam ali e não provavam suas sabotagens. O gerador agora usa `ISO_MARCA_VERSAO` do mesmo
`iso360.h` levado à compilação do ensaio. Exigir primeiro o caso positivo e ler a causa dos
negativos, em vez de contar toda saída não zero como prova da sabotagem.


### Uma queda exige esperar o GS antes de soltar o D3D

`Port_GsPararJa` e `GsDraw_DesenhoPararJa` só pedem parada. Mesmo um estado ocioso não prova
que a thread acabou. A main espera os handles reais do jogo e das duas threads do GS antes de
recuperar a posse do dispositivo. Na parada assíncrona, a gravação não chama a callback que faz
`pthread_join` do desenho: ela fecharia o handle que a main ainda precisa esperar. O ensaio acusa
o mutante que reativa essa callback. Quando o desenho cai, o jogo também precisa parar de publicar
trabalho para a gravação: uma espera que não observa a saída fica presa num GS já encerrado. O ramo
do 360 consulta o pedido fora da trava e desperta em até 50 ms para observá-lo de novo. O ensaio
recorta essa espera e acusa o mutante sem o checkpoint, inclusive se alguém tentar sair com a trava
tomada. Cargas, fluxos e som também têm esperas com teto e resultado no
log. A desmontagem usa auxiliares na thread de hardware 1, com teto externo consultado pela main;
ela continua apresentando assim que os produtores gráficos terminam. Nenhum `join` infinito ou
espera da GPU roda na thread que estava apresentando. Na liberação final, a apresentação termina.

Se uma thread ou a GPU exceder o teto, preservar recursos possivelmente em uso e tentar o painel;
liberar sob uma thread viva pode causar outra exceção antes do lançamento. Uma segunda exceção na
auxiliar também precisa ser consumida pelo filtro do título. Registrar a solicitação de
`XLaunchNewImage` antes de fechar o diário não prova que a FreeStyle iniciou: exigir a home
respondendo e reabertura do jogo nas variantes de queda do jogo e do desenho. Receita e limites em
[F7/queda-freestyle](plano/F7/queda-freestyle.md). Os ensaios `teste_saida360.py --mutantes` e
`teste_paradas360.py` compilam as rotinas reais sobre uma API simulada e exigem as sabotagens acusadas.

Numa worktree nova, `headless.py` pode ligar com stubs mesmo sem `port/build/gen/data` preparado.
Antes de comparar a x86, gerar as tabelas com `gen_data.py --asm CAMINHO_DESTA_WORKTREE/asm`.
A primeira tentativa desta tarefa tinha só 327 objetos e SHA1 diferente; depois das 72 tabelas,
voltaram os 399 objetos e a `.text` idêntica à base. Não aceitar só a mensagem de ligação bem-sucedida.


### Desligar logs exige tratar o FILE nulo e separar diagnóstico da reprodução

Na F8, [04-queda-e-logs](plano/F8/04-queda-e-logs.md), `BT3_LOG=1` passou a ser obrigatório.
A abertura comum recusa escritas auxiliares sem log, além de filtrar as chaves, pois há
despejos de erro na VU1 que não dependem de uma chave. Saves e configurações explícitas seguem
permitidos. O ambiente precisa ser lido antes de abrir o diário, e as opções do próprio diário só podem ser
consultadas depois de publicar o log ligado: antes disso o filtro de chaves de diagnóstico as oculta.
Não devolver NULL como stderr sem embrulhar `fprintf` e as outras operações do shim: a CRT não
aceita esse FILE. Os embrulhos descartam antes de formatar e preservam os arquivos reais.
O ensaio local de ambiente também expôs a cópia da última entrada sobre ela mesma na remoção;
a tabela agora evita a cópia idêntica e usa `memmove` de linhas inteiras.

Estatística de filme antes alocava e media dentro da reprodução. Ao separá-la, `Filme360_Fechou`
precisa liberar as vagas mesmo sem vetor de medidas; o controle negativo sem essa chamada falha.
`BT3_TEX_ORIGEM` é cache de texturas e `BT3_FILME` é reprodução, não medidas: não entram na lista
de diagnóstico. Relógios de prazos, áudio e vblank também permanecem funcionais.
As chaves novas `BT3_ESTADO_TEMPOS`, `BT3_FILME_MEDIDAS` e `BT3_SOM_MEDIDAS` restauram apenas as
contas antes incondicionais; atualizar todos os ambientes e geradores junto com o padrão.

O relatório de queda não pode depender do diário nem fazer flush na thread que caiu: no áudio isso
poderia pôr E/S nas threads 4 e 5. Copiar o contexto e a cadeia protegida, depois gravar numa auxiliar 1.
Parar e esperar os produtores gráficos antes de a main retomar o D3D para a caixa; desmontar os
recursos restantes depois do OK. Uma caixa que afirma relatório salvo só abre após escrita completa,
flush e fechamento conferidos. Os ensaios com API simulada compilam a main real e exigem sabotagens;
não substituem Guide, FATX, concorrência nem custo por quadro no Xenon.

Para gerar todas as tabelas numa worktree nova, além de `asm` também é necessário o link `assets`
para os dados só leitura: a VU1 vem de `assets/cod/1BF6B0.textbin.bin`. Uma falha de `gen_data.py`
não pode ser seguida de uma comparação x86 como se a geração tivesse passado. Exigir `set -euo pipefail`,
os 399 objetos e a comparação sem depuração, além do SHA1 da `.text`.

O `teste_cadeia_cpu.py` comparava o fonte inteiro sem as marcas contra `bbc07118`, anterior aos
diagnósticos optativos de `78dbb29c`. Isso recusava até alterações de comentário ao chegar à prova dos
geradores. A referência agora é `78dbb29c`: retira as marcas dos dois lados e atualiza somente o nome
da configuração nos comentários da referência. A comparação continua integral, incluindo argumentos
e ordem das chamadas; a chamada com contagem adulterada continua sendo recusada.

### Instalação inicial no console (F8, conversão)

- O `xtl.h` do XDK não define `INVALID_FILE_ATTRIBUTES`. Comparar `GetFileAttributes` com `(DWORD)-1`,
  como já faz `posix360.c`. A camada `teste_instalar/xtl.h` também não deve definir essa constante:
  removê-la fez o compilador nativo recusar o adaptador antigo com o mesmo identificador ausente do XDK.
  As APIs simuladas não comprovam disponibilidade no SDK; sem seus headers no WSL, a build XDK segue pendente.
- A marca versão 3 inclui o SHA256 do **executável PC**, além dos fontes. Não comparar `.xex` ou ferramenta
  nativa recompilada com outro compilador esperando a mesma marca. `preparar_iso_console.py` gera no host o selo
  e conserva o `conv_tool` que deve ser passado ao `convert_iso.py --conv-tool` na prova de igualdade literal.
- Depois de preparar a ISO com D3D ativo, relançar o título. Tentar reservar o heap fixo do PS2 nesse processo
  violaria a ordem de `Preparar`: a CRT/D3D já pode ter ocupado os endereços baixos. A conversão fica antes do
  jogo e do áudio, numa thread de hardware 2; a main apresenta e os textos da instalação são estáticos.
- O teste do fluxo de áudio ainda criava marca 2 e passou a parar na guarda da marca 3 antes de testar o áudio.
  O gerador agora usa `ISO_MARCA_VERSAO`. Uma falha de identidade na imagem sintética não é regressão do fluxo.
  Rodar a prova de adiantamento sem outra tarefa saturando CPU/disco: sua exigência de nenhuma falta depende
  de a thread leitora ser escalonada a tempo. Não relaxar os limites para aceitar uma execução disputada.
- Uma worktree nova pode ligar a x86 sem `port/build/gen/data`, preenchendo tabelas ausentes com stubs. Isso
  não reproduz a referência: a rodada inicial deu 450 stubs e `.text` diferente do hash histórico, mesmo com
  objetos iguais à base recompilada. Preparar os dados locais antes de julgar e conferir também `obj_data/`.
  Na cópia privada dos `.s`, corrigir o `.incbin` absoluto de `vu1_micro.data.s` para o dado somente leitura,
  como já registrado na seção de caminhos absolutos; nunca editar a árvore compartilhada em `/srv/bt3/dados`.


### Reduzir E/S da instalação sem esconder a cobertura (F8, 29/10/2026)

- Contar tráfego do caminho inteiro antes de estimar: duas autenticações, comparação contra a origem e
  remendos de entradas custavam 20,91 GB, não somente duas leituras e uma escrita. A passagem sequencial com
  hash da origem antes de converter, hash da saída na escritora e releitura seletiva fica em 7,49 GB.
- Antecipar índices sem cache quebra a promessa de uma leitura por byte. Guardar os metadados até o fim,
  usar esses bytes na passagem e comparar todos literalmente após reabrir, incluindo o meio da tabela AFS2.
- Três buffers permitem próxima leitura, conversão atual e escrita anterior com donos diferentes. Drenar ambos
  os pedidos em toda saída, inclusive falha; só então soltar buffers/apagar. Usar threads 1, 2 e 3, com a main
  apresentando, antes do jogo/áudio. Eventos e handles distintos bastam para sobrepor E/S síncrona no XDK.
- Hash durante escrita identifica os bytes enviados, não prova persistência integral. Documentar amostras e
  provar um erro deliberado fora delas que passa. CRC32 é soma rápida contra erro acidental, não autenticação.
- Para provar C/Python com uma ISO de teste, conferir a C inteira com `convert_iso.py --conferir --dados`,
  guardar hashes, apagar a C e só então produzir a Python. A conferência integral deve recusar um byte que
  ficou fora da amostra do console. Remover imagens de rodadas antigas antes de criar novas; preservar logs.

- Congelar `conv/*.[ch]` e `convert_iso.py` durante toda a prova C/Python. A ferramenta e o selo são preparados
  no começo, mas o Python recalcula a identidade dos fontes no fim. Uma rodada de desenvolvimento recusou a
  marca porque os fontes foram editados durante as sabotagens, embora a C tivesse concluído: não comparar
  selos de instantes diferentes. Recompilar do commit final e não editar esses fontes até acabar a conferência.

### A passagem única que autenticou errado no console (F8, 29/10/2026 à noite)

- A primeira conversão acelerada no 360 recusou a ISO USA íntegra em 66% ("identidade SHA256 da original não
  confere"), depois de passar no ensaio nativo com a mesma ISO. O que só ela fazia, e a versão lenta (que
  converteu de manhã) não: lotes começando em posições fora do setor (fim de entrada de tamanho quebrado) e
  índices do cache emendados por `memcpy` no meio do buffer, com `ReadFile` do resto a partir de posição e
  endereço quebrados. O `ReadFile` do XDK faz DMA direto no buffer do título; a documentação só promete o DMA
  direto com começo e tamanho em setores e buffer alinhado. Correção: todo lote começa e termina em múltiplo de
  2048 (o setor do USB; o do HD é 512), cai inteiro no início de um buffer alinhado a 128 num `ReadFile` só, e o
  cache dos índices é comparado com o lote em vez de emendado (relê 552.004 bytes dos 3 GB).
- O ensaio nativo não pegou porque o `ReadFile` simulado é um `read` POSIX, que não tem alinhamento. Agora a
  leitora simulada (thread 3) exige o contrato do DMA, e a versão quebrada é vista caindo nele; um núcleo
  mutante sem a regra do setor também cai.
- A causa não foi vista no console (sem xbdm): é a diferença que sobrou. Por isso o núcleo leva o estado do
  SHA256 da origem a cada 64 MiB (`iso_marcos.h`, resumos, nenhum byte do jogo) e para no primeiro marco errado,
  dizendo no log a janela e o lote. Se voltar a falhar, o log já aponta onde.
- **O contrato do DMA vale para todo caminho que lê a origem ou grava dados, não só o que já falhou** (24/11/2026). O
  harness só conferia a leitora (thread 3) e o alinhamento do buffer da escritora, então o instalador híbrido
  (`Hb_Instalar`) escapou: gravava o manifesto (`calloc`) e o rodapé (pilha) pela escritora, gravava em posições no meio do
  setor (depois de entrada de tamanho quebrado) e lia a origem por entrada e por lacuna na thread da instalação, fora do
  setor. Nunca rodou no console, e é a mesma classe da falha de 29/10. O harness agora, depois do inventário
  (quando a saída é criada), exige começo e tamanho em múltiplo de 2048 e buffer alinhado a 128 em toda leitura da origem
  (qualquer thread) e começo e tamanho em múltiplo de 2048 em toda gravação de dados; `TESTE_HIBRIDO=1` força o caminho
  híbrido também sobre a USA íntegra (o `xtl.h` redireciona `IsoConv_Executar`), para provar o híbrido sem uma ISO de mod.
  Correção: leitura sequencial por janelas de 4 MiB alinhadas e gravação por um acumulador alinhado descarregado em
  múltiplos de 2048; a imagem gerada não mudou um byte (sha256 igual ao do commit anterior, na Latino, na BR e na USA
  forçada). Ao criar um verificador de contrato de E/S, listar todos os caminhos que chegam ao `ReadFile`/`WriteFile`,
  não só o que falhou.
  A marca "passagem de dados" do harness liga ao criar a saída e **desliga ao descartá-la**: a USA do tamanho certo
  que não confere cria a saída, descarta e recomeça pelo híbrido, que lê a marca e os índices fora do setor antes de
  criar a sua (o fim do `teste_iso_console`, reconversão da imagem já convertida, caiu nisso). O mesmo caminho deixa
  `fluxo=1` no adaptador durante o inventário do híbrido, então esses índices não entram no cache de
  `conferir_indices` (a releitura integral com hash cobre; só vale saber).


### A vibração (F8, `plano/F8/07-vibracao.md`)

- **Ver se o jogo manda todo quadro antes de desenhar paradas.** O `Pad_Update` manda o pedido de vibração aos dois
  controles em todo quadro, zero quando não há pedido: a opção desligada, a pausa e os menus param os motores pelo
  próprio jogo. O port só precisa cobrir o que o jogo não vê: a Guide (o jogo não pausa nela) e a thread do jogo
  parada (queda, saída, carga presa), com uma vigia fora dela e sem tocar a saída e a queda do `main360.cpp`.
- **Dois ouvintes de `XNOTIFY_SYSTEM` convivem** (a amostra `RichPresence` do XDK cria um próprio além do da
  `AtgSignIn`): o módulo novo abre o seu em vez de depender do do som, que só existe com `BT3_SOM`.
- **O `xdk_objetos.py` não está na main**, está no branch `claude/f5-lotes` (usar de outra worktree, sem copiar). A
  build de base precisa ser feita **antes** de editar a worktree (o `build_f2.sh` lê os fontes em dois passos e o
  carimbo no começo) e copiada com `obj/`, `x360/`, `dados/` e o `.map`: sem `dados/` a lista de objetos difere e
  ele falha antes de comparar. Um objeto com estáticas novas muda a desmontagem das funções que não mudaram
  (registradores e endereços): ele inteiro vai no `--espera-diferente`.
- **Provar o x86 sem WSL quando a mudança é só um `#ifdef PORT_X360`:** `gcc -E -P` do arquivo da main e do branch,
  com os `-I` do `compile_flags.txt` e sem `PORT_X360`, tem de dar o mesmo texto (com e sem `PORT_BIG_ENDIAN`, a PPC
  do WSL); com `PORT_X360` tem de diferir, para ver o verificador falhando.

### Autoteste de boot que descobre o hardware

- **Quando a resposta é conhecida, vira valor fixo.** Um autoteste que descobre comportamento do hardware (aqui, o modo de
  restauro da profundidade, a máscara de cada amostra do MSAA e as passadas nativas) custou de 3,8 a 5 s de boot no console
  e sempre deu o mesmo resultado. Passa a valor fixo no padrão, com uma linha no diário dizendo o que foi pulado e com que
  valor; o teste continua no código, atrás de uma chave de desenvolvimento (`BT3_AUTOTESTES=1`, só com log). As provas que só
  fazem sentido com o teste (sabotagens, a volta exata) exigem a chave, em vez de rodar sem a verificação. Carimbe o começo e
  o fim do init no diário para a rodada seguinte medir o ganho.

### ISO v4: antecipar BPE sem aumentar as entradas (29/10/2026)

- Recompressão gulosa do arquivo inteiro perdeu espaço em 41 pacotes, mesmo
  mantendo os tamanhos e tentando vários limites de bloco. Os originais usam
  blocos de até 10.000 bytes; aproximar esse limite ainda deixou 33 falhas.
  Conservar os blocos inalterados e tentar a gramática original nos alterados,
  por programação dinâmica, resolveu o encaixe no ensaio integral. Uma nova
  gramática é alternativa por bloco. Sempre conferir a descompressão completa
  antes de gravar; falta de espaço é erro fatal, nunca truncamento.
- Um fluxo BPE recomprimido tem bytes diferentes com o mesmo conteúdo lógico.
  Marcar o fluxo como bytes e aceitar igualdade deixa passar pacote cru. As
  marcas dos menus agora levam `.convertido` ao lado de `.orig`; o comparador
  exige os bytes convertidos exatos nas posições que o jogo não escreveu.
  `teste_menus_iso.py` estraga as duas provas, na equivalência e na memória.
- Worktree nova não traz os links de dados: criá-los para `/srv/bt3/dados`, sem
  copiar nem escrever nas pastas. O primeiro ensaio aqui só viu "não abre".

- A versão também é literal em `IsoConv_Executar`, na validação do selo antes
  da passagem, além de `ISO_MARCA_VERSAO` e `convert_iso.VERSAO`. Esquecer esse
  ponto recusou o selo v4 antes de ler o fluxo. O mutante de alinhamento então
  falhou no `free` do ponteiro propositalmente desalinhado, em vez de chegar à
  guarda DMA esperada. Conferir o primeiro erro e procurar também `selo + 16`
  ao subir a versão. O ensaio C completo acusou a incompatibilidade.

- A rodada oficial deve iniciar os ensaios dentro do serviço, inclusive os
  instaladores nativos. Esperar pelos PIDs de comandos iniciados na sessão
  anterior não os protege do encerramento dessa sessão: os dois instaladores
  pararam sem conclusão. Log incompleto não prova defeito na conversão.
  O marcador da fila `~/espera/TAREFA` contém na primeira linha um comando
  que retorna zero enquanto o serviço está ativo, não uma descrição.
- O banco externo precisa da revisão com `objeto`, `troca`, `CONV=`, `objcru`
  e `transcru` (na rodada iso-v4, `07f5f5a7`). A revisão `0eef00b5` antecede
  essa extensão e não prova esses casos, mesmo ligada aos objetos atuais.
  Conferir tanto a unidade C quanto o script e o comparador antes de armar.

- Adaptar um banco de outro checkout exige trocar também o `sys.path` do
  Python embutido em `banco.sh`, além dos caminhos de `banco.py`. Na rodada
  iso-v4 ele ainda apontava para o checkout sem o módulo: a lista de regiões
  ficou vazia, a geração de marcas não fez trabalho e os 131 casos reprovaram
  por falta de marcas, embora a PPC tivesse terminado. A preparação agora
  para no erro de importação, exige regiões não vazias e para no erro de
  `--marcas`. A importação quebrada e a lista vazia foram vistas reprovando.
  Só `test -s` não basta: um `print` sem nomes grava uma quebra de linha.
- No controle de byte alterado do banco, saída 2 da comparação significa
  retrato ou marca faltante, e não prova diferença no conteúdo. O adaptador
  conserva esse código e só aceita saída 1 como estrago reprovado pela
  comparação. Os 131 retratos preservados passaram com marcas completas;
  o byte alterado reprovou por diferença, sem região sem marcas.
- `save_mc.sh` desta base não imprime `tudo certo` e não julga todos os
  estados que resume. O lançador da iso-v4 confere os casos unitários, a
  chegada ao menu, os estados A/B1/B2 contra a x86, o erro de escrita F e
  a recuperação byte a byte com `confere_save_mc.py`, antes de registrar
  aprovação. Cópias com estados, save, teste unitário, chegada ao menu,
  temporário ou falha injetada alterados reprovaram separadamente.

- A leitura de um retrato menor substitui setores de 0x800 bytes do buffer,
  deixando sufixos dos arquivos anteriores. Com a ISO v4, esses sufixos têm
  fluxos recomprimidos diferentes na x86 e na PPC. A rodada do Duelo passou
  na carga e nas oito imagens, mas o comparador ainda julgava os sufixos por
  palavra, acusando diferenças nas telas 39, 00923 e 00921. Antes de dispensar
  o resto do buffer, conferir sua origem: o `memdiff.py` agora reconhece na
  x86 um sufixo inteiro de referência `.orig`, na mesma posição, após o último
  setor do arquivo atual, e exige exatamente a saída `.convertido` na PPC.
  Só usa arquivos inteiros lidos pela rodada, com pelo menos 64 bytes não
  nulos no sufixo; referências conflitantes param a comparação. O conteúdo
  vivo continua conferido pelas marcas. `teste_memoria_menus.py` exercita a
  regra e as recusas; cópias do dump real com sufixo cru, byte alterado no
  sufixo e byte alterado no arquivo vivo reprovaram no julgamento completo.
  A reanálise preservada do Duelo passou; continua sendo investigação, sem
  substituir a repetição oficial das builds finais.

- No Ultimate da ISO v4, não bastou procurar sufixos na posição original.
  O heap reutilizou e dividiu os blocos: na tela 21, o buffer do retrato
  00782 contém outro fragmento de 00782 deslocado em `0x3680`, seguido pelo
  resto de 00760 com o mesmo deslocamento. No fim, os buffers novos do Sim
  Dragon dividem 00782 entre dois blocos e preservam mais uma cauda antiga.
  Todos esses trechos coincidiram exatamente com a saída antecipada.
  `memoria_menus.py` procura âncoras exatas de 128 bytes na x86, com pelo
  menos 64 não nulos e deslocamento múltiplo de 16, e expande a igualdade
  até os limites do fragmento. Cada byte PPC deve coincidir com a referência
  convertida; conflito de saídas interrompe a comparação. A busca protege
  os setores do arquivo vivo. Sem arquivo vivo, só alcança os dados do
  buffer cru `faceFile` de `0x16800`, sem tipo nem contexto dinâmico, nunca
  cabeçalhos, estruturas ou o conteúdo descomprimido `faceRes`.
  Não ampliar `BUFFER_IMAGEM_VAZIO` ou aceitar diferenças pelo tamanho:
  fragmentos crus e bytes alterados precisam reprovar também nesses buffers.
  A reanálise integral do Ultimate passou. As duas cópias reais íntegras
  passaram, e cinco cópias estragadas reprovaram com saída 1: fragmento cru,
  byte no fragmento e byte no arquivo vivo da tela 21, mais fragmento cru
  e byte no buffer sem arquivo vivo do fim. Logs em
  `~/iso-v4/sonda-fragmentos.log`; testes sintéticos também recusam cabeça
  deslocada, cauda cortada e dois fragmentos crus ou alterados.

- No Disc Fusion da ISO v4, o cabeçalho do pacote de seções 00451, com
  contagem 6 e primeiro deslocamento 64, passou no teste de dois tamanhos
  plausíveis usado para selecionar referências BPE inteiras. Quatro trechos
  curtos do buffer de retrato coincidiam com bytes repetidos desse pacote;
  exigir sua versão recomprimida criou diferenças falsas onde x86 e PPC
  eram idênticas. O pacote não é uma referência de arquivo BPE inteiro.
  Além do cabeçalho, exigir o conteúdo registrado em `@0x0#bpe.orig` e seu
  tamanho igual ao tamanho descomprimido. Não inferir o formato só por dois
  inteiros pequenos. O teste sintético recusa pacote sem esse conteúdo,
  tamanho incompatível e truncamento; restaurar o detector antigo numa cópia
  fez a asserção do pacote falhar de propósito. A tela 29 preservada passou
  com a seleção corrigida, sem mudar classes ou tetos. A reanálise não
  substitui a rodada oficial das builds finais.

- Na rodada iso-v4 de 30/10, a reserva do C: interrompeu o ciclo antes de
  abrir o log de Shenlong. O trap anotou o nome do próximo roteiro e saída
  1, mas isso não significava reprovação do jogo. Ao julgar, conferir se o
  comando chegou a executar e preservar a tabela bruta; registrar bloqueio
  de infraestrutura separadamente. O cartão sem dumps nem imagens pôde
  passar em um serviço próprio sob a mesma trava. Essa prova independente
  não aprova os roteiros de menu que ficaram sem execução, nem autoriza
  reduzir a reserva física ou renovar o prazo.

- A correção anterior tirou os pacotes de seções das referências, e isso
  inverteu o julgamento dos restos de pacote: num buffer de retrato, um
  trecho de 00451 cru passava como igual-sem-inverter e o mesmo trecho
  convertido reprovava como diferente (cópias da tela 29 do Disc Fusion).
  A causa era outra: conteúdo repetido, dentro do pacote ou de um arquivo
  dentro de outro (0x110 bytes de 00475 dentro de 00451), escolhia uma
  saída arbitrária. Agora todo arquivo inteiro antecipado é referência, e
  cada fragmento achado pela x86 é procurado em todos os originais, em
  qualquer posição: só vale se todas as cópias derem a mesma saída
  convertida. O ambíguo não escolhe referência, fica com a comparação por
  palavra e sai no log ("restos ambíguos"); sobreposição de dois trechos
  únicos com saídas diferentes também. Não resolver ambiguidade excluindo
  um formato inteiro: o que se exclui volta para a tolerância antiga.

- Dois mutantes do identificador de fragmentos sobreviviam ao teste
  sintético: a expansão para trás que entrava no conteúdo vivo e a falta da
  recusa de original e convertido com tamanhos diferentes. Um terceiro, a
  âncora sem o mínimo de bytes não nulos, passou a sobreviver quando a
  unicidade cobriu o caso dos zeros. Cada regra do identificador tem de ter
  um caso próprio no teste, e a lista de mutantes roda de novo a cada
  mudança dele (`~/revisao-iso-v4/mutantes-isoverif.log`).

### Pular o envio à VU1 sem mudar a imagem (F8, tela dividida, C1, `plano/F8/13-tela-dividida.md`)

- O jogo recorta o estágio de cada metade com a largura da tela cheia (o `StgFrustum_Build` lê `scissorX0` e `scissorY0` como
  `x0` e `x1`). Trocar o recorte muda a fase da animação de textura (ela avança no desenho). O caminho seguro é manter o
  recorte largo decidindo tudo e usar uma segunda tabela, do ramo da meia largura sobre uma cópia da vista, só para
  decidir se o `Vu1Pkt_CallProg4` sai. Cada chamada reinicia a VU1 (`MSCALF 0`) e traz a cabeça de objeto e o A+D de cada
  lote; o pacote de textura e a animação ficam fora da chamada, então pular só ela não deixa estado para as malhas
  seguintes. A tabela estreita nunca escreve `cell->vis`.
- Prova na x86: as capturas do roteiro `f7_dividido` (várias distâncias depois de `marca ponto dividido`) idênticas com a chave
  ligada e desligada, a mesma chave num duelo de um jogador pulando zero malhas, e uma cópia com as normais laterais
  encolhidas de propósito tendo de dar imagem diferente (deu, 345 bytes por captura). O hash do estado inteiro
  (coluna 2 do `BT3_HASH`) NÃO é determinístico de uma rodada para a outra, nem com a chave desligada nas duas; o que vale é a
  coluna 3 (os valores da luta) mais as imagens.
- Armadilhas do WSL: a base `43b27d0a` não tem os roteiros da F7 etapa 3 (`f7_dividido.txt`, `BT3_DOIS`); levar o ramo
  inteiro por `git bundle` em base64 pela entrada padrão (o `ssh` recusa linha de comando longa). O `ssh ... | grep -v`
  devolve sempre 0: esperar uma rodada com `until ... && echo PRONTO | grep -q PRONTO`, e um marcador novo por rodada
  (o `FIM` antigo no mesmo arquivo encerra a espera na hora). A primeira compilação do `headless.py` numa árvore nova
  falhou duas vezes com "unable to rename temporary" nos objetos; repetir a compilação completa passou.

### A origem de uma leitura pendente no rastreio (BT4 base, 04/11/2026)

O anel de leituras da x86r adia a decisão entre cópia e uso. A origem de um uso
precisa ser guardada no instante da leitura: quando a entrada sai do anel, o mesmo
endereço da pilha pode conter outro arquivo. A referência anterior ao merge da
v0.1.37 acusou assim `00460.bin@0x1AF200#bpe`, posição `0xA95E2`, como número de
quatro bytes em três roteiros de História. O leitor indicado era o `v1` de
`FlashDraw_PutSprite`, mas a origem só aparecia ao retirar a leitura, após a
reutilização da pilha. As execuções e as imagens x86/PPC continuavam iguais.

`rastreio.c` guarda agora a origem junto da leitura. `teste_rastreio.py --mutantes`
confere a memória mantida, substituída e sem origem, e exige a recusa das cópias
que voltam a consultar a origem atual ou a perdem. O conversor e suas regras de
largura permanecem os mesmos. Refazer o rastreio antes de julgar o mapa; não
transformar esse falso vínculo numa exceção por endereço do pacote.

O mesmo cuidado vale para a escrita no lugar de uma leitura pendente. Em Ultimate,
`Flash_CxformIdentity` gravava quatro bytes em `ffffd614`, agora associado à posição
`0xDD7C2` de `00451.bin@0x398440#bpe`. A leitura pendente de dois bytes naquele
endereço era da posição `0xDD7B9`, em `FlashTl_RunFrame`. A igualdade do endereço
não prova que o jogo está reescrevendo o campo: é preciso a mesma origem completa,
inclusive o deslocamento. Com origem diferente, retirar a leitura como uso e
continuar a decisão normal da escrita, sem atribuí-la ao campo novo.
`teste_rastreio.py --mutantes` cobre a reescrita legítima, a origem substituída por
outro arquivo ou deslocamento e a origem apagada; o mutante que volta a aceitar
qualquer origem precisa falhar.

Ao refazer o julgamento de uma referência após corrigir só o rastreador, não usar
`SOM=1 REUSA=1` sem os PCM preservados por `GUARDA_SOM=1`: o julgamento original do
som pode ter passado e a rechecagem falhar só pela ausência das gravações. Os
conferentes da F5 também recusam o carimbo antigo depois de um commit de teste,
mesmo com a `.text` do jogo comprovadamente igual. Para a referência oficial do
merge, refazer as execuções com as cinco builds do commit atual e guardar os PCM.


### Merge da v0.1.37: preparar C89 não prova que o cl compila (F9, etapa 1)

O c89.py pode terminar sem falhas mesmo com tipos ou funções externos sem
declaração. O primeiro ensaio do merge preparou 318 fontes, mas o GCC acusou
SDL_Surface e chamadas novas de imagens de PC no gs_draw.c. O caminho do 360
não carrega essas imagens: a contraparte original fica no #else e os shims
sem janela cobrem a API que ainda é citada. Conferir também sintaxe dos fontes
preparados. No GCC, __declspec precisa de adaptação só no comando de teste;
isso não prova alinhamento, bitfields ou ABI do XDK. O prelúdio só declara
memset se o fonte ainda não tiver a declaração, pois a de tamanho assinado
de dois fontes conflita com uma declaração adicional de tamanho sem sinal.

O make_state.py da v0.1.37 importa MAC e escreve dois carimbos antes das regiões
na lista .mem. O adaptador mem.py define MAC=False. A coleta memoria.c tem de
validar e pular os carimbos, sem tentar copiar memória dos endereços 0 e 1.
O teste sintético cobre o formato novo e recusa carimbo de outra build.

Uma chamada nova de Sprite_Unpack em port_tbo.c pertence à tela online de PC,
que não entra na build do 360. A seleção de fontes é comum ao C89, às duas
referências e ao unpacks.py; não adicionar chamador nem conversor para código
excluído. O inventário continua com 82 chamadas convertidas. O relógio first
de Port_LagMark é número de 64 bits, classificado pelo arquivo, função e nome,
sem liberar todo ponteiro chamado first. No leitor de pacote que mantém o
original no #else, pacotes64.py só aceita a contraparte sob PORT_BIG_ENDIAN
quando ela é o mesmo texto com a leitura envolta por PS2_PKT64.


A variante `headless.py --alvo x86 --gpu`, sem `--vu1`, também foi vista
falhar: gGsPivos só tinha definição dentro de BT3_GS_ESPERAS, mas o desenho
2D de teste o usa em qualquer BT3_GPU_FALSO. O cabeçalho de teste gpu_pivos.h
declara o contador no gs_draw.c e gpu_falso.c fornece o armazenamento quando
a otimização está ausente. Nas variantes com ela, a definição anterior continua
sendo a única. Isso só afeta as builds GPU de teste, sem mudar o produto ou a
referência plana x86.

### Rejulgar a rodada depois de um merge sem repetir o emulador (F9, etapa 1)

O inventário do roteiros.py usava arquivo e linha. A v0.1.37 deslocou várias
chamadas de Sprite_Unpack, e os 19 `confere` caíram em KeyError, embora os
conversores, rastros e imagens x86/PPC continuassem conformes. As chaves passam
a ser arquivo, função e ordem da chamada na função; a linha só localiza o
retorno no DWARF. As chamadas e CONTEUDO precisam ter exatamente as mesmas
chaves. Uma chamada nova ou removida exige revisão do inventário. O caso de
CharSel_Init que o compilador junta continua separado pelo modo 45.
`teste_inventario_roteiros.py` desloca linhas e recusa chamada extra e conteúdo
ausente. Conteúdo trocado também foi recusado pelo confere sobre uma saída real.
Os gdb.txt, binários com DWARF e conv.txt preservados bastam para refazer essa
conferência. Comparar telas e imagens preservadas tampouco exige emulador.

O commit upstream c5019a96 usa gPortMenuMode=0 para dar projeção de luta ao
visualizador da Referência. O teste não pode usar só essa variável para decidir
que saiu do menu: o modo 60 continua sendo menu, com a tela sintética 600 enquanto
o modelo está aberto. O teste anterior inventava uma carga e perdia as âncoras
das imagens. Corrigir a classificação no roteiro.c de teste e refazer esse
roteiro, sem alterar o estado do jogo nem as referências para esconder o erro.

O commit 021fc2fc preenche os buffers de ScrXfade com a captura RGB24. A antiga
classificação por palavras acusava os pixels iguais como igual-sem-inverter.
memoria_xfade.py só reconhece os dois buffers pela raiz ScrXfade tipada, viva,
os ponteiros nas duas memórias, os blocos vivos de tamanho exato e o pacote de
512 x 224. Compara os 344.064 bytes de cada metade sem inverter; cabeçalho,
comandos e cauda continuam na conferência normal. Não basta aceitar um bloco
por tamanho. Os u64 do pacote são duas palavras nativas, como PS2_PKT64, e não
um u64 nativo da PPC. Pixel, ordem dos canais, dono e pacote adulterados foram
recusados; um pixel alterado numa cópia do dump real também reprovou a memória.

Diferença antes/depois não é automaticamente defeito de endian: 6a3d188f muda
só a posição das animações de carga em tela larga, e 094a365b reconhece os dois
discos da Disc Fusion desde a entrada, mudando seus textos e a fala do Ultimate.
Registrar o commit e a primeira divergência de cada caso antes de aceitar a
mudança. Conservar as duas coletas enquanto o julgamento estiver incompleto.

Na execução corrigida da Referência, telas, som e PCM voltaram a ser iguais
à base. Das nove imagens, só as quatro dentro da tela 600 mudaram: a projeção
larga de c5019a96 estreita horizontalmente modelo e cenário. As nove imagens
continuaram idênticas entre x86 e PPC. Comparar as imagens de entrada, saída,
modelo aberto e modelo girado antes de aceitar essa diferença; a igualdade
entre arquiteturas sozinha não explica uma mudança em relação à base. Após
registrar o julgamento e os objetos sem depuração, conservar a última coleta
útil e os logs das antigas, liberando os dumps e PCM duplicados.

### Tag Team em 32 bits: alocação, tabelas e telas locais (F9, etapa 2)

O fork nativo é testado sobretudo em 64 bits. Port_GameBigAlloc retorna zero
na sua build de 32 bits, mas BtlPool_Alloc passou a exigir essa função até no
duelo comum. A primeira sonda caiu com "native effect memory exhausted".
O caminho local usa o heap controlado também para esses blocos, com a
liberação correspondente, e a reserva de modelos acompanha os atores ativos.
O heap local foi ampliado para a região que termina em 0x06000000; medir no
console o consumo junto com os dois jogos de listas GS, texturas e som.
A sonda não prova o pico de dez lutadores ou a ausência de fragmentação.

SND_BANK_COUNT cresce com o elenco, mas gSndBankVolume é uma tabela de oito
palavras do executável. A declaração ampliada invadia gBattleTimeLimitTbl e o
elftipos recusou um conflito s32/s16 em cod_1C3400.data+0x80. O código nativo
já redireciona os bancos adicionais ao índice 4: conservar a extensão real
da tabela sob a guarda do port, sem liberar o conflito no verificador.

O C89 rebaixa literais compostos para memset. Cabeçalhos inline podem passar
a usá-lo antes da declaração do próprio fonte: o prelúdio precisa antecipar
a assinatura compatível, inclusive quando o terceiro parâmetro é assinado.
A sintaxe GCC detectou isso mesmo com a preparação concluída. Eventos novos
de teclado e tela cheia do PC também precisam ficar fora do backend D3D9.

O inventário Sprite_Unpack não pode contar a seleção de retratos do lobby
que ficou num ramo explicitamente excluído. fontes.sem_online mascara só
esse ramo, conservando o número de linhas e todos os outros ramos visíveis.
O teste mantém o controle negativo: retirar a guarda torna a chamada visível,
e chamada extra ou conteúdo ausente continuam reprovando o inventário.

O leitor nativo de cenários usa C++17. tag_cxx03.py prepara a mesma lógica
para C++03, sem mudar o arquivo do autor. Laços de intervalo precisam
preservar o alvo de break; um for interno de uma volta seria incorreto.
A prova compara também os bytes modificados, não só o retorno da função.

### Inventário de cores na seleção local do Tag Team (F9, etapa 2)

A primeira regressão de ec999e0c parou no cores.py: ele ainda examinava
tag_online_menu.c, excluído das builds locais, e acusou a escrita de sprite
sem classe. O inventário usa JOGO_PC e fontes.sem_online, como o unpacks.py,
sem alterar a classificação de qualquer escrita ativa. Na cópia dos fontes,
uma escrita local sem classe, a retirada da guarda exclusiva de rede e o
menu online recolocado sob outro nome foram recusados. A árvore íntegra e
o ramo explicitamente excluído passaram. Não classificar como cor do produto
uma escrita que só existe no menu de rede, nem ignorar todo arquivo tag_*.

O unpacks.py também voltou com saída 1, embora resumisse zero erros de
Sprite_Unpack: havia duas descompressões diretas de animação sem gancho
reconhecido. Em BtlObjAnim_Load, a validação BT4 precisa ler o conteúdo ainda
little-endian antes de Port_ConvertAnim. O verificador reconhece somente
esse preâmbulo explícito. No ChrView_StepLoad, o novo idle alternativo do BT4
realmente não tinha conversão; foi acrescentada depois da validação, sob
PORT_BIG_ENDIAN. O segundo preâmbulo aceito inclui a liberação do banco e a
validação fatal. Buffer e tamanho devem ser os de Bpe_Decode. Retirar o
conversor, mudar seu tamanho ou interpor outro código precisa reprovar.

### A sessão do Tag Team no 360 mora em outro arquivo (decisão 56, 05/12/2026)

O 360 não compila `src/menu/tag_session.c`: o `c89.py` e o `headless.py` usam no lugar dele
`port/x360/src/tag/sessao_local.c`, a cópia sem lobby nem rede. Mudar a sessão no arquivo do upstream compila sem
erro e não muda nada no console. Em 05/12 a luta sem limite de tempo foi parar no arquivo errado, e a Team Setup
seguiu abrindo com o tempo das regras do save (240 s): uma ida ao console a mais. Antes de mexer num fonte do Tag Team
para o 360, procurar se ele tem cópia em `port/x360/src/tag/` (hoje só a sessão tem; `local.c` é a ponte das opções,
do HUD e dos controles, sem fonte equivalente em `src/`).

### Pacotes novos e contrapartes BE depois do merge Tag Team

O pacotes64.py encontrou 86 acessos sem classe na integração. Oito eram
gravações novas de GIF/CLAMP em StgBlur_Draw realmente sem PS2_PKT64; foram
envolvidas sob PORT_BIG_ENDIAN, conservando o original no #else. O objeto
x86 sem depuração continuou idêntico. Dois acessos eram do relógio uint64_t
start em Port_LoadTrace, classificado por arquivo, função e tipo, sem liberar
outros objetos chamados start. Os 76 restantes já tinham contraparte BE:
o verificador reconhecia a leitura no #else, mas ainda não a gravação.

Para aceitar essa contraparte, o bloco inteiro deve ser igual ao original
depois de retirar somente os invólucros PS2_PKT64, e a ocorrência exata da
gravação precisa estar envolvida. Não basta achar o mesmo destino em outra
linha: o controle negativo retirando a primeira macro de um bloco com destino
repetido revelou esse erro no verificador durante a correção. Macro ausente,
valor alterado, comando extra, macro dupla e guarda trocada foram recusados
em cópia. O módulo passou a proteger main com __name__ para permitir a prova
isolada; importar o antigo módulo iniciava um pool dentro da importação e
bloqueava os testes. Não iniciar a regressão longa antes dessas checagens.

### Comparação de objetos e carimbo entre commits (F9, etapa 2)

A rodada de d1fe3f94 fez oito builds e confirmou a .text x86 idêntica a
93466cdd, mas parou antes dos roteiros ao comparar x360_passos.o inteiro.
Os 370 objetos sem depuração foram então conferidos: 369 idênticos por cmp;
no objeto de teste, só o vetor kCarimbo mudou de commit. A .text desse objeto
também ficou idêntica. Retirar a depuração não retira o carimbo de execução.

headless_objetos.py exige a mesma lista de objetos e compara todos os bytes.
Só em x360_passos.o permite normalizar os 64 bytes de kCarimbo: confere o
símbolo local, seção, tamanho, valor explícito de cada build e preenchimento
nulo, antes da comparação. Não excluir o objeto inteiro nem toda .rodata.
A comparação da .text do executável continua separada e obrigatória.
Em cópias, foram recusados instrução alterada no jogo ou em passos, carimbo
inesperado, preenchimento alterado e objeto extra, ausente ou renomeado.
As cópias íntegras e restauradas passaram. Falha antes dos roteiros não
prova regressão no jogo e exige corrigir a checagem antes de rearmar.


### Limites da preparação C89 e do layout D3D9 (F9, etapa 2)

A revisão no XDK da etapa 1 achou três falhas que a preparação no WSL não
provava: inicializador de vetor com valores não constantes em interp_wall_into,
Port_pow definido só pelo plat_libm.c do PC e GsDraw com 132 bytes enquanto
o backend esperava 128. Os três commits da revisão foram incorporados com
autor e mensagens preservados. A contraparte original do inicializador fica
no #else; a mesma checagem achou outro vetor de ponteiros locais em wall_tri,
agora preenchido elemento a elemento no ramo big-endian.

confere_limites_xdk.py c89 confere a sintaxe dos preparados e aplica também
-std=c89 -pedantic-errors ao gravador GS. __int64 e macros variádicas são
extensões aceitas pelo cl, dispensadas nesse comando. A aplicação estrita é
restrita ao gravador: o restante do jogo usa também uniões anônimas, campos
de bits e conversões de ponteiros aceitos pelo cl e recusados pelo C89 ISO.
Não confundir essa prova dirigida com aceitação de todas as extensões pelo XDK.

O modo matematica cruza as referências Port_* de float/double dos objetos
com os provedores newlib e float360.c compilado em 32 bits. O plat_libm.c do
PC fica fora dos provedores; sua existência não pode esconder Port_pow
faltando no 360. Isso antecipa esse stub, sem alegar ligação completa do XDK
ou igualdade dos 103 stubs conhecidos de todas as configurações.

O modo layout extrai os sizeof esperados do gs_d3d.cpp e os compara com o
DWARF da build PPC GPU. Mudança de estrutura compartilhada pode passar pelo
compilador e só ser recusada no console; executar a comparação antes disso.
Vtx tem 28 bytes e GsDraw tem 132 nesta integração. teste_limites_xdk.py
exige positivos, restauração e negativos de vetor por valor, vetor de
ponteiros, Port_pow retirado e GsDraw esperado com 128 bytes. Não substitui
cl, ABI C/C++ do XDK, nem medição no console.


### Falha no início do vídeo não pode deixar o jogo às cegas (F9, etapa 2)

GsGpu_Init devolvia 0 após a recusa do layout D3D9, mas gs_on mantinha a
GPU desligada e o jogo seguia. A main também esperava um botão após uma
saída, sem avisar sobre essa falha. A decisão da tarefa é voltar direto ao
dashboard: depois da resposta síncrona da inicialização, gs_on chama
Port_FalhaVideo360 na thread do jogo. O backend registra o motivo preciso;
o gancho registra o encerramento, chama Diario_Descarregar e Port_Sair(7).
A main usa a desmontagem existente de threads, cargas e áudio, recupera a
posse do dispositivo e finaliza vídeo e diário antes de XLaunchNewImage na
thread de saída. Não espera botão nem cria tela ou caixa de aviso.

A Guide depende dos Present do título: registrar "Guide aberta" sem
apresentar não produz uma Guide visível, e a tela preta parece travamento.
Não deixar o título continuar sem vídeo. teste_inicio_video360.py compila
as funções reais com APIs simuladas e cobre sucesso e falha com e sem thread,
além do modo sem GPU. Retirar a chamada de falha, a descarga do diário ou a
marca de saída automática faz a cópia falhar. teste_saida360.py --mutantes
confere separadamente a desmontagem e os tetos. Ainda é preciso provocar a
recusa no XDK/console para provar as APIs reais e a volta ao dashboard.

(Atualização da integração com o dev, 12/11: a decisão 43 trocou o "sem caixa de aviso" por Port_Sair(7) e a caixa do
sistema com o motivo; a versão em que a main saía direto por um `sFalhaVideo` deixou de existir, e o
teste_inicio_video360.py é o do dev.)


### A captura do pulo da apresentação precisa cobrir a tela larga (F9, etapa 2)

BtlSeqIntroTalk_Update pede ScrXfade_RequestCapture/ScrXfade_Start ao pular
as falas. ScrXfade_Draw envia a captura de 512x448 em tiras texturizadas;
Fade_DrawRect, por sua vez, envia um véu sem textura. O gravador reconhece a
captura em sWholeFrame, mas a condição preservada no ramo BE ainda a
tratava como arte 2D comum, estreitando cada tira para 3/4. Em 16:9 o
conjunto ocupa 4:3 no centro. O upstream corrigiu exatamente isso em
60a8a3ed; a condição desse commit só estava no #else do nosso port.

O ramo BE passa também a excluir sWholeFrame do estreitamento. A condição
e o corpo originais do PC ficam intactos. teste_xfade_largo.py compila o
bloco real nos dois ramos: captura de 16 tiras mantém os extremos, arte
comum continua proporcional, véu sólido, alvo auxiliar e 4:3 mantêm as
coordenadas. Uma cópia sem a exclusão da captura falha. A prova é de
vértices sintéticos, sem reprodução visual no PC nem pixels do D3D9; o
console ainda precisa conferir o pulo da apresentação em 16:9 e 4:3.


### Tipos espelhados dos testes também envelhecem no merge (F9, etapa 2)

O roteiro da Referência esperou a tela 600 e falhou, embora o visualizador
abrisse: roteiro.c ainda lia state em 0x1628 numa struct espelhada. O Tag
Team ampliou CharRef.entry de 161 para 250 itens; o estado mudou de lugar.
O teste agora inclui menu_h.h e usa o tipo e os estados reais, sem alterar
os botões ou as referências do roteiro para disfarçar a falha. A confirmação
pelo roteiro completo e imagens precisa usar as builds do commit limpo.

save_mc.sh também não chegou a executar: plat_mc.c passou a incluir
plat_game.h e a citar PortGame_SaveCustom. O ensaio isolado agora inclui
port/include e fornece explicitamente o retorno neutro do complemento BT3
em teste_mc.c. Essa substituição só existe no executável de teste_mc;
as builds do jogo continuam usando o perfil real. Não alegar com esse
ensaio que o complemento ou os saves BT4 foram provados. O teste isolado
x86 passou os casos de escrita e recuperação; PPC e fluxo completo do
cartão continuam para a rodada oficial.


### O testemunho da memória também precisa acompanhar as capacidades do fork (F9, etapa 2)

O piloto c31c996e completou a Referência nas duas arquiteturas com nove
imagens idênticas, mas o verificador ainda pedia BtlObjWork de 0x6b740.
O tipo real tem 0x2a0b20 e 192 objetos. Os comentários dos headers ainda
mostram vários deslocamentos antigos: layout_vivo.py extrai tamanho,
campos e passos dos vetores do DWARF dos dois executáveis e exige igualdade.
A lista viva continua validando faixa, alinhamento, anterior, cauda e
contagem. O teste aceita o último objeto e recusa ciclos e nós fora do vetor.

BtlPool tem 25 slots locais. memoria.c ainda testemunhava nove e lia a
máscara em 0x98, embora agora esteja em 0x198. O coletor passou a usar o
tipo real. No port nativo, Reset também libera blocos de slots sem arena:
ambos os testemunhos devem retirar essas alocações, avançando a geração.
O contexto confere todas as listas nativeBlocks contra os testemunhos e
os blocos vivos do heap. O bloco contém 64 bytes de cabeçalho antes do
endereço entregue: só next é escrito e lido; os outros 60 são alinhamento.
A comparação tipada precisa começar nesse cabeçalho, para alcançar os dados
vivos. Não basta tipar o ponteiro interior que o comparador não consulta.

EftDiscMgr_WorkSize arredonda o tamanho real da fila para 16 bytes, hoje
0xa60. A marcação deve compor EftODiscRes, os dois EftMesh e a cauda do
EftDiscMgr obtida pelo campo head; não repetir a vista parcial nem fixar
0x660. O ensaio no gdb usa a função real de composição e recusa três tamanhos
errados. Não houve alteração de dados ou de código do jogo nesta correção.

SndMgr passou a 0x470 bytes e iopBuf a 0x428. A diferença de quatro bytes é
o ponteiro de sceSifAllocIopHeap no host. O julgador só aceita esse campo
com o dono Snd_Init comprovado. Nas cópias do relatório real, deslocamento
vizinho, oito bytes e dono diferente continuam reprovando com saída 1.
O relatório íntegro e restaurado da memória final da Referência passaram.
As memórias com pools antigos incompletos exigem nova coleta; não completar
testemunhos antigos com linhas inventadas nem regravar referências.

O mesmo piloto só coletou os arquivos da equipe de quatro jogadores para
converter todas as equipes. A de um jogador usa também o cenário 00369,
que ficou cru e foi corretamente recusado pela guarda. A próxima coleta
precisa unir as leituras das três configurações. No BT4, nenhum volume
pzs4 tem formato escolhido pela tabela BT3: a queda em SpuHeap_Alloc ao
carregar o banco 00330 não prova defeito do alocador. Registrar e conferir
o formato antes de executar novamente dados crus na PPC.

### Um typedef e a falta do dump final não podem esconder as provas intermediárias (F9, etapa 2)

A rodada aaab2b8e passou as três equipes BT3 na PPC, mas o f5_duelo foi
interrompido pelo timeout antes do retorno ao menu. Sem o dump final,
roteiros.sh não gerava nenhuma marca de arquivo, embora as memórias das
telas anteriores estivessem completas. As marcas agora são geradas antes
dessa condição e erro do conversor reprova. O ensaio do trecho real do
shell passou com e sem dump final e recusou erro do conversor; o trecho
antigo deixou as marcas ausentes. A falta do dump final continua reprovando.
Não interpretar as duas imagens ausentes dessa rodada como delta de pixels:
as onze imagens efetivamente produzidas coincidem e o log termina cortado.

O GDB da coleta devolve `struct EftODiscRes`, enquanto a sonda isolada usava
o typedef `EftODiscRes`. Comparar str(t) impedia a composição da fila real
no caminho efetivamente exercido. marcas_pool usa a tag do tipo sem typedef
e exige também EftDiscMgr_Init como dono. As duas vistas passam pela mesma
função no teste; outro dono não ganha a cauda. Os tamanhos inválidos continuam
recusados. Não basta testar só marcas_disco diretamente.

O contexto dos buffers vazios da Referência ainda exigia ChrView de 0xbc
e slots de 0x38. idleMotion ampliou o trabalho para 0xc4 e os slots para
0x3c, mesmo no BT3. O contexto usa agora campos e tamanhos do DWARF pareado.
Mantém dono, tela, primeira palavra, id -1 e tamanho zero exigidos antes de
excluir bytes nunca inicializados. teste_contexto_charref sobre o dump real
recusou dez contextos alterados em cópias em memória. As memórias 60 e 600
da Referência foram rejulgadas e passaram, sem modificar os dumps. A rodada
oficial do commit final ainda precisa repetir esse resultado.

### O tamanho do buffer DMA não é a identidade do seu dono (F9, etapa 2)

Depois de corrigir o contexto do gerente de discos, o ponto de combate do
f5_duelo ainda recusava 16 trechos em cada um dos dois buffers de 16 MiB.
São as mesmas formas de uv0.pad, uv1.pad e nop sem leitor dos pacotes de
sprite já documentadas na F5. O fork ampliou DMA_BUF_SIZE de 1 para 16 MiB,
mas a regra só reconhecia heap:0x100000. Não ampliar a concessão para todo
bloco de 16 MiB: contexto_dma identifica os dois pelos ponteiros gDmaBuf,
gDmaBufEnd e gDmaBufSize, alinhamento e bloco único vivo nas duas memórias.
Só o buffer completo recebe o rótulo; cauda emprestada não recebe a regra.
A capacidade do rótulo deve coincidir com o pedido do relatório. Tetos,
formas e larguras proibidas permanecem os mesmos. O relatório real do
combate passou; cópias com rótulo ausente, capacidade, largura e forma
erradas reprovaram. Ponteiro, limite e tamanho vivos adulterados também
foram recusados, com restauração aprovada. Não se provou ganho de desempenho.

### BT4 extraído em setores: sonda não é formato BT3 por semelhança (F9, etapa 2)

extract_bt4.py guarda setores completos. Nos seis primeiros arquivos
sondados, Conv_Tabela recusava o tamanho lógico menor que o arquivo. A
sonda bt4_sonda_formatos.py valida contagem, ordem, fim no último setor e
cauda inteiramente zero; entrega só o corpo ao conversor e repõe os mesmos
bytes zero depois, conservando o tamanho lido pelo jogo. A receita é
explícita e recusas não entram em convertidos.txt. Nenhum volume pzs4 foi
adicionado à escolha automática do conversor ou ao leitor de ISO do 360.

O comum 00001 do BT4 tem 250 registros de quatro u32 na seção 12, lidos por
BtlParam_GetFlags, em vez da câmera comum BT3. bt4_comum1 exige exatamente
250 registros e respeita as faixas de lábio vazias, que BtlObj_BindCommonTables
trata como NULL. Os bancos 00329 e 00330 começam em 0x20; outros mantêm
0x40. bt4_som só admite esses dois valores; vagInfoChunkAddr e maxNumber
continuam nativos e as amostras ADPCM ficam intactas. Os formatos BT3
conservam os requisitos anteriores. Oito arquivos BT3 produziram os mesmos
bytes com as ferramentas anterior e nova.

Oito recursos BT4 passaram com 36 negativos e restauração, incluindo cauda
não nula, tabela dentro do cabeçalho, setor truncado, contagem de flags,
Vagi e início de amostras inválidos. O conversor C BT3 recusou o comum e
os bancos BT4 incompatíveis. Na receita de equipes, 17 recursos passaram;
oito foram recusados: quatro modelos com 52 entradas, contra 252 do BT3,
e quatro pacotes de efeitos com sete, contra seis. Não executar esses
arquivos crus na PPC só porque os primeiros bancos agora têm conversor.
PortGame_Metadata ainda abre arquivos diretamente com fopen e os entrega
a leitores nativos; a coleta de Port_FileReadAt não os inventaria. Conferir
esses caminhos antes de alegar combate BT4 na PPC. A etapa 4 continua com
o empacotamento e a leitura dos quatro volumes no console.

Na sonda de boot BT4, a folha 00961 é um BPE inteiro, não uma tabela de
seções. O tamanho lógico vem de 8 + packSize; o limite de rawSize, o setor
final e a cauda zero são exigidos antes do conversor. A mesma separação
serve ao menu_bpe. A prova ampliada passou nove recursos e 39 negativos,
incluindo tamanho comprimido errado, sem interpretar rawSize como contagem.

### Cabeçalho BPE convertido não prova conteúdo de menu convertido (F9, etapa 2)

A conferência 0d6a650c passou oficialmente Referência e f5_duelo com memória,
som e 22 imagens idênticas, incluindo o retorno. O boot BT4/PPC caiu em
Res_RelocateOffsets, chamado por Dialog_Init/BootCard_Init. A sonda usava
conv_tool --formato menu_pacote: isso passa somente por Conv_Formato, sem
Conv_MenusISO, e troca a tabela e os cabeçalhos BPE sem trocar as telas.
Port_ConvertMenuPack apenas confirma a guarda desde a ISO v4; não converte
mais o conteúdo depois do Sprite_Unpack. Cobertura de 100% do invólucro não
aprova os números do conteúdo comprimido.

A sonda usa agora receitas completas explícitas para 00473, 00449 e 00477,
com conversão tipada, cobertura total, recompressão que cabe na entrada e
prova de descompressão. Os nomes pzs4 continuam fora da seleção automática.
00473 usa menu_inativo, menu_cartao e menu_logos; 00449 usa menu_titulo e
bt4_menu_principal; 00477 usa bt4_menu_mcflow. A receita BT3 não basta para
00449: MainMenu_Init usa três pares de bancos, seções 29..34, e deixa 14/26
vazias. O formato BT4 exige 34 seções; o BT3 continua exigindo 28.

Os ícones PS2 do B14 são bytes opacos em duas seções de 0x6640 e 0x66b0,
com a terceira vazia. McFlow_SetupRequest ainda pedia 0x9c9a/0xbe8a, tamanhos
BT3: a escrita do ícone de replay ultrapassaria o pacote descomprimido.
No ramo PORT_BIG_ENDIAN, o pedido BT4 passa a usar os limites da própria
seção validada. O #else conserva o código original; BT3 mantém os tamanhos
anteriores. O PC original do fork ainda precisa dessa correção de limites.

O teste de menus compara os seis conteúdos descomprimidos com a conversão
tipada direta, recusa as três receitas antigas e estragos no BPE, contagem,
seis bancos de imagens, tamanhos de ícones, formato e caminho. As cópias
restauradas voltam a passar. O teste de pedidos compila a função real em C89,
confere save/replay e BT3, e recusa a retirada da correção BE. Três arquivos
de menu BT3 mantiveram bytes convertidos idênticos aos da ferramenta anterior.
A execução do boot PPC com as builds finais ainda exige nova rodada.

Apagar ou comprimir saídas no ext4 não garante espaço livre imediato em C:.
Nesta retomada, partes comprovadas por SHA256 como cópias do rastreio foram
removidas e os demais rastreios antigos comprimidos sem perda, mas df /mnt/c
continuou abaixo de 40 GiB. Uma nova rodada grande deve esperar o mínimo
real de C:, em serviço e com marcador, sem modificar o VHD ou outras tarefas.

### O GDB pode sair com sucesso quando o roteiro falhou (F9, etapa 2)

A rodada boot-043a0617 aprovou oito builds, objetos e saves BT3, mas as
duas execuções BT4 pararam em boot.txt:19: desbloqueia exige
BT3_DESBLOQUEIO=1. O controlador não exportava essa chave. O GDB saiu com
0 apesar do inferior sair com 2, e comparar as duas telas truncadas também
deu igualdade. Nenhum desses resultados prova chegada ao menu principal.

bt4_boot.sh concentra a preparação: cartão vazio por arquitetura, ambiente
de teste explícito, GDB com --return-child-result e receita somente depois
da execução completa da x86. O aceite exige saída 0, ausência de FALHA,
confirmação da tela 4 e o fim do f9_bt4_menu.txt nas duas arquiteturas.
Só depois compara as telas. A lista dos arquivos convertidos deve ser
idêntica à receita inteira, não apenas ter a mesma quantidade de linhas.
As builds precisam ter o carimbo do HEAD limpo. Sem mapa na PPC.

teste_bt4_boot.py usa um log completo preservado e os dois logs reprovados.
Recusa ambos, inclusive o GDB com saída 0, além de fim ausente, menu ausente,
erro antes do fim, saída 2 com fim, fim de outro roteiro e log vazio.
A cópia restaurada passa. Dois processos mínimos sob o GDB demonstram
também a propagação real das saídas 0 e 2, sem executar o jogo.
Essa prova do controlador não substitui repetir o boot com a chave correta.

### Medir as divisões que o 360 faz diferente do PS2 (decisão 53)

`headless.py --alvo x86 --divisao` gera `port/build/x86z/bt3_x86z`. A build liga o código do jogo com
`-Wl,--wrap=__divsf3`. Como o jogo é `-msoft-float`, cada divisão de float vira uma chamada, e
`port/x360/headless/divisao.c` anota cada uma pelo endereço de retorno.

- `BT3_DIVISAO=arquivo` grava os pontos alcançados e os casos que o FPU do 360 dá diferente (divisor zero, 0/0 e
  estouro). `addr2line` da própria build dá arquivo e linha.
- `BT3_DIVISAO_TESTE=1` faz 0/0 e 1/0 de propósito; é o controle negativo.
- O universo são as chamadas a `__wrap___divsf3` no `objdump` (1504), e todas passam pelo registro.
- Num worktree novo do WSL, a build pede `BT3_LIBSTDCXX32`.

Os 104 roteiros rodam em minutos, com o GS desligado e seis por vez pela vez.

Duas coisas custaram rodada:
- **O gdb com condição numa função muito chamada não termina.** Uma condição em `__wrap___divsf3` estourou 20 minutos
  sem chegar ao caso, e a variável da linha estava otimizada. O certo é parar na instrução da chamada daquele ponto
  (`break *ENDEREÇO if *(unsigned*)($esp+4) == 0`, com o endereço tirado do `objdump`): o mesmo roteiro terminou com o
  chamador.
- **O roteiro do Codex para o controle positivo não chegava à luta.** O `save-traje*.txt` da sonda da issue #7 cai
  no `save_continua.txt` (rc 2), lá e aqui; conferir o rc da rodada de origem antes de usar um cenário como controle.

Mais duas, na revisão dos abertos:
- **Varrer os dados por assinatura de campos não serve; pela estrutura, sim, depois de calibrar num caso real.** A
  assinatura do `EftZapDef` deu 73 mil candidatos de lixo. O leitor pela estrutura do `EftEmit_LoadSet` deu zero, mas
  porque limitava os tipos de grupo a 15, e os dados vão até 22. O que acertou foi parar no `EftEmit_LoadSet` pelo gdb
  num roteiro e copiar um cabeçalho real. Com isso se viu que a máscara tem um bit por tipo, que os pacotes ficam
  aninhados dentro dos arquivos e que várias entradas da tabela apontam para o mesmo conjunto (vale a última).
  Procurar esses bytes nos arquivos deu o controle positivo.
- **Para ver o efeito de um valor na tela, duas rodadas iguais e a diferença de pixels.** A comparação entre quadros
  da mesma rodada não serve, porque a câmera anda. A segunda rodada troca o valor pelo gdb (`break *RETORNO`,
  `set $eax`; na soft-float o float volta no `eax`) e grava as mesmas imagens (`BT3_IMAGENS`). Como o sorteio é o
  mesmo, os quadros são idênticos até o caso, e a diferença mostra só o que ele desenha.

### Boot completo ainda precisa de imagem e cada porta precisa de ação (F9, etapa 2)

boot2-bcc0005e terminou com as 30 linhas de telas idênticas e fim real
nas duas arquiteturas. Isso prova boot e menu, mas nenhum pixel. O modo
--imagens de bt4_boot.sh usa o rasterizador existente e janelas ancoradas
no título, pergunta do cartão e menu, mantendo o aceite de processo/fim.
O comparador exige imagens presentes, não uniformes, no quadro esperado
e byte a byte iguais; sua restauração e cinco recusas foram demonstradas
em cópias de uma captura real, sem modificar a coleta aprovada.

f9_equipes_imagens.sh une as leituras das três equipes BT3 antes de
converter, incluindo o cenário próprio da vista única, e confere a lista
inteira de convertidos. O novo aceite exige 1/2/4 vistas, quatro atores,
as portas únicas esperadas, a ação 0x37 de cada humano e fim em ordem.
36 cópias dos três logs reais foram recusadas: saída, falha, etapas
ausentes, portas, vistas, atores, ações, roteiro, ordem e log vazio.
As capturas de equipes continuam sondas de carga direta. Mesmo iguais
entre arquiteturas, exigem inspeção de cada vista/HUD e não provam seleção
pelo menu, desenho D3D9 nem desempenho no Xenon.

### Fila rápida do Tag Team usa tempo do host (F9, etapa 2)

Na coleta capturas-f062a882, as seis equipes BT3 terminaram sem erro e os
13 pares de imagens foram idênticos, mas a conferência de telas e momentos
reprovou: a PPC entrou na luta -9/+3/+3 quadros depois da x86 nos casos de
1/2/4 humanos. O mesmo deslocamento chegou às ações, capturas e fim.

src/sys/file.c, File_UpdateRequests, processa até 32 passos ou 2 ms medidos
por Port_LoadTimeUs, que usa SDL_GetTicksNS. Port_FastFileQueue ativa esse
caminho com BT3_TAG_TEAM. O orçamento real de 2 ms varia entre a x86 e o
qemu, inclusive com GDB, caches e custo de conversão diferentes. Para uma
prova de quadros absolutos, f9_equipes_imagens.sh agora exporta a opção
existente BT3_TAG_LEGACY_LOADING=1 nas duas arquiteturas: a fila avança um
passo por atualização. Registrar a opção e exigir a nova rodada completa;
não normalizar o rastro nem dispensar a igualdade dos momentos para aprovar
a coleta antiga. Essa escolha de ensaio não mede desempenho do carregador.

Inspecionar também o HUD em cada quadrante: os pixels iguais dessa coleta
mostram várias câmeras, mas apenas um painel no topo da imagem. Imagem
idêntica entre arquiteturas não demonstra que todos os jogadores recebem
seus indicadores ou que a ponte GS substitui todo o HUD do fork nativo.

### Símbolo antigo de controle e triagem dos mixers (F9, etapa 2)

A rodada 6bf8b888 confirmou as seis equipes BT3 com fila legada, telas e
13 pares de imagens iguais. Essa prova não resolve as diferenças nominais
contra a bt4-base. Antes de repetir os 19, examinar as coletas existentes.
Em oito mixers, os blocos comuns são exatos e os ausentes eram ADX com
100% de falta e FNV de silêncio: BtlSeqIntroTalk_Update agora chama
Voice_Stop quando acaba cada fala. Não ignorar outros blocos ou normalizar
os comparadores: História nova ainda tem PCM realmente diferente.

Uma mudança de símbolo por header não alcança declarações parciais que não
o incluem. sys/pad.h redireciona gPad para gNativePad, mas loading.c declara
LoadPad gPad[2] sozinho. nm -u dos objetos x86 e PPC identifica sys_loading.o
como o único leitor restante do símbolo antigo. A captura distinta de Sim
Dragon é a pose do sprite da carga; testar a relação com a entrada antes de
corrigir. Copiar gamePressed no depurador pode isolar essa causa, mas não
substitui uma build corrigida nem os critérios oficiais.

bt4_diagnostico.py delimita a coleta por vblank e distingue o corte do
diagnóstico do fim do roteiro. O GDB não tinha tipo associado ao símbolo
gPad do esqueleto; o cast para struct LoadPad usa o tipo real do leitor,
sem inventar deslocamentos. A janela também verifica o limite dentro do
stop Python, em vez de depender só da condição do breakpoint. Testar isso
num programa mínimo antes de gastar um ciclo do jogo: três casos nativos
passaram e 17 negativos foram recusados, inclusive corte ausente, pilha
ausente, estado do gerador adulterado, intervenção errada e programa que
termina antes da janela. A interpretação das pilhas continua sendo manual.


### Tipos do esqueleto e corte depois da captura (F9, etapa 2)

O diagnóstico 29863477 coletou o gerador, mas as duas cargas pararam no
primeiro desenho: gLoadScreen também é símbolo sem tipo no GDB. Usar
((union LoadScreen *)&gLoadScreen)->campo, com a união real do DWARF.
O mesmo vale para gEftGndDustList, lido por endereço como ponteiro para
BtlTaskList. O teste mínimo precisa reproduzir os símbolos sem DWARF;
um global C com tipo completo escondia a falha. O ensaio usa os headers
reais e renomeia só os símbolos ELF do leitor, preservando os tipos no
DWARF. A versão anterior foi vista falhando nesse ensaio antes da correção.

A captura de carga +60 em Sim Dragon é relativa ao quadro do jogo, não a
60 vblanks: quadro 11267, vblank 11335 nas coletas oficiais. O corte 11282
não a alcançaria mesmo sem o erro de tipo. A nova janela termina em 11340,
sem mover ou normalizar o momento da imagem. Conferir o corte contra o
momento real de imagem antes de gastar outra rodada.

Na janela 7250..7262 de História nova, base/fork fizeram 499/508 sorteios.
A primeira pilha diferente é a de índice 232 em vblank 7255: o fork ainda
inicializa EftGndDustImpact, enquanto a base já atualiza HudGauge. São
13 sorteios de poeira na base e 26 no fork nesse vblank. A lista de tarefas
passou de 16 para 2 * EFT_FIGHTER_CAPACITY + 12 = 32 vagas; BtlTask_AddAfter
não chama o inicializador quando a lista está cheia. É hipótese de causa,
a confirmar contando a lista livre antes de cada sorteio, sem mudar a luta
ou aceitar o delta por ser visual. O coletor oferece BT4_DIAG_POEIRA=1,
com limite de 128 nós e recusa de ciclos; isso continua sendo diagnóstico.


### Capacidade de efeitos também altera a luta (F9, etapa 2)

Na coleta c256ccdc, o segundo efeito de poeira em vblank 7255 só entrou no
fork porque sua lista tinha vagas: 16 antes e 15 após a alocação, contra
zero na base. Seu inicializador gastou 13 sorteios adicionais. Aumentar
capacidade de uma lista visual pode mudar o gerador e depois áudio e jogo.
Para preservar o BT3 comum, o port BE mantém as 16 tarefas originais quando
TagTeam_Active e PortGame_IsBT4 são falsos. BT4 e equipes mantêm o limite
ampliado. Não limitar todos os perfis só para fazer uma regressão passar.

O símbolo parcial de loading.c foi confirmado: o botão 512 chega ao nativo,
mas não ao antigo, no vblank 11279. Copiar só gamePressed no GDB fez os
2.343 pixels divergentes desaparecerem no mesmo momento da captura. A
correção de produto lê gNativePad no ramo BE, com o original no #else.
A referência x86 fica em headless/compat_bt3.c por --wrap, conservando os
objetos do jogo para cmp. O ensaio PPC também espelha o símbolo obsoleto,
para comparar essa memória no mesmo estado. O produto não leva essa ponte.
Testar separadamente o leitor BE sem o espelho e a ponte x86, inclusive
portas 0/1, saturação da contagem, liberação do botão, outros perfis/classes
e tarefas nulas; não tomar a intervenção GDB como prova do binário final.


### Id do jogo e índice do arquivo no banco de arena (F9, etapa 2)

O Tag Team aplica fallback de som a partir da arena 34, mas o id
0x14e+34 vira arquivo 00367: FileIndex subtrai 1. Esse arquivo ainda é
banco válido; só 00368, da arena 35, já é modelo. Na Sobrevivência, o rastro
mostra 68.032 bytes/CRC 8d7eed62 na base contra 79.232/fdd025cf no fork,
exatamente os corpos de 00367 e 00333. Mixer igual nos sons exercitados não
prova que todo o banco permaneceu igual. Corrigir o limite sob a guarda BE,
com o PC original no #else, e testar a fronteira dos dois perfis.

A referência x86 não pode alterar o objeto original. compat_stage_bank.c
intercepta File_Request apenas nas builds de teste e consulta a cabeça da
fila e os três leitores/estados reais; não remapeia um número de arquivo
em qualquer contexto. teste_bt3_banco_arena.py confere a macro real, todos
os estados desses leitores e pedidos de outras origens. Seis mutantes
foram recusados; a prova oficial posterior continua necessária.

### Explicar o rastro nominal sem afrouxar o comparador do som (F9, etapa 2)

A conferência 37b83aa9 aprovou História nova e Sim Dragon, incluindo 14 pares
de imagens por roteiro. O mixer do primeiro voltou a ser exato contra a
base; no segundo só faltam 1.174 blocos de silêncio completo. Os rastros
ainda diferem por representação de bancos, 16 canais extras, alocações,
ordem de parada por ator e Voice_Stop após fim da fala. bt4_audio_deltas.py
faz esse diagnóstico à parte, sem modificar som.py nem as referências.
Exige igualdade exata de todos os campos dos blocos comuns e sua ordem;
confere FNV, falta total e ausência de dados/vozes nos silêncios retirados.
Recusa cauda, truncamento, duplicação e canais adicionais ativos.

Os canais p6..p21 só são explicados se nunca reproduzem, e cada consulta
extra deve listar os 16 parados. As filas RPC acima de 32 ficam explicitamente
fora desta prova: som.c ainda limita a coleta a 32 comandos, embora o jogo
possa enfileirar mais. Não usar este diagnóstico para atestar filas cheias,
BT4 ou dez lutadores. O teste real de Sim Dragon recusou 22 estragos e
restaurou o positivo. Estados de voz 5/0, consultas novas de música e trocas
de banco não somem por normalização genérica: ficam como resíduos até o
julgamento causal ou a correção, mantendo o rc original de som.py.


### A cauda do retrato na volta à chave do Torneio (F9, etapa 2)

A regressão e0cc340c completou os 19 roteiros em 08/11, mas recusou somente
168 palavras iguais sem inverter no heap#273 da tela 35. O conteúdo vivo
00842, com 0x20560 bytes, passou integralmente pelas marcas; os 0x2a0 bytes
restantes do pedido 0x20800 eram uso anterior do heap. Bracket_LoadImages
volta da luta, descomprime dois retratos e reloca MTexRes, sem limpar a cauda.
O mesmo limite de retratos já existe nas seleções, mas SO_NAS_TELAS excluía
a chave. Não incluir a tela inteira nessa lista: isso cobriria outro dono.

memoria_retratos identifica nas duas ordens a tela 35, o Bracket vivo com
tipo e dono Bracket_Init, os dois imageRes distintos, os pedidos exatos e
loadState zero. Os texVs[6] e [5] precisam apontar para MTexRes.tex dentro
do conteúdo. As marcas têm de identificar retratos BT3 de 0x20560 bytes.
Os deslocamentos vêm do DWARF pareado. Só esse testemunho, com a linha de
conteúdo conforme, permite o teto existente de 168 palavras na classe
igual-sem-inverter. Outras classes, conteúdo errado e outros donos não ganham
permissão. O teste real recusou 22 cópias estragadas e restaurou o positivo.

BRK_IMAGES não testemunha a carga síncrona: Bracket_LoadImages não liga esse
flag, ao contrário de Bracket_UpdateImages. Usá-lo inicialmente na sonda
recusou o dump íntegro. Os ponteiros de textura já relocados são a prova
comum aos dois caminhos. Nenhum fonte do jogo mudou. O memdiff real foi
refeito sobre os dumps preservados e o semmapa passou sem repetir emulador.
A conferência completa do commit limpo deve reutilizar ambas as arquiteturas
por REUSA=1, depois de provar os objetos e a .text, em grupos independentes.


### O carimbo de um log reaproveitado conserva a origem da execução

No rejulgamento BT4 de 08/11, três grupos passaram e só os dois roteiros F5
foram recusados por oito verificações de carimbo. As builds atuais tinham
objetos e .text iguais à coleta aprovada, salvo os 64 bytes do carimbo,
mas os logs preservavam corretamente e0cc340c, em vez do HEAD 6aea7a4c.
Não regravar o carimbo do log nem dispensar sua validação.

`REUSA=1 REUSA_ORIGEM=pasta-das-builds-arquivadas` chama reusa_origem.py:
exige as oito variantes, origens limpas e coerentes, lista exata de objetos,
comparação integral sem depuração e .text exata. Usa headless_objetos.py
com as ferramentas PPC quando necessário. Só kCarimbo pode diferir, com
símbolo, seção de 64 bytes e preenchimento validados. Após a prova, F5 e
passos.py exigem o carimbo da coleta original; logs de outra origem ainda
falham. As builds do HEAD limpo continuam obrigatórias. Nove estragos de
código x86/PPC, carimbo, preenchimento, executável, origens sujas/incoerentes
e lista de objetos foram recusados por teste_reusa_origem.py, com restauração.
Repetir somente o grupo afetado; não reexecutar os lados provados iguais.

### Equipamento BT4 e typeof aceito pelo GCC (F9, etapas 3 e 4)

A preparação dos 359 fontes e o GCC em `-std=c89` aceitaram `__typeof__`
na macro `SAVE_CUSTOM_AT`, mas o cl do XDK recusou dez fontes. O contrato
C89 não basta para excluir extensões GNU que o GCC aceita nesse modo.
`confere_limites_xdk.py c89` agora recusa `typeof`, `__typeof`, `__typeof__`
e `__auto_type` fora de comentários e literais, antes de chamar o GCC.
`teste_c89_extensoes.py` vê cada recusa e restaura o caso positivo.

Os menus enxergam os mesmos 56 bytes de equipamento por tipos diferentes:
`CharSelSaveCustom`, `TsSaveCustom`, `LSaveCustom`, `UbSaveCustom`,
`USaveCustom` e `VSaveCustom`. Não substituir todos por `SaveCustom`:
os conjuntos podem ser structs atribuídas inteiras ou vetores de u16.
A variante `SAVE_CUSTOM_TYPED` deixa o tipo explícito somente no ramo
`PORT_BIG_ENDIAN`, com as expressões originais no `#else`. O painel de
itens lê seus três `MItemSet` diretamente na cabeça do registro.
Conferir os preparados e os objetos x86 sem depuração; a build XDK
continua sendo prova separada na revisão.

### Censo B14 e banco externo ligado ao esqueleto (F9, etapa 4)

O banco externo herdado só chamava `headless.esqueleto()` para a PPC.
Nesta base a x86 também liga os `.space` de `port/data`: sem o `.dat`
a carga segue com tabelas zeradas e gira antes de imprimir a identificação
do disco. Gerar a lista para as duas arquiteturas. O piloto x86 passou
assim que recebeu a lista. O mapa de trocas continua exclusivo da PPC.
O banco externo também calcula os IDs de rosto, voz e cenário pelo BT3:
no BT4, usar `PortGame_Member`, `PortGame_Voice` e `1523 + cenário`,
com o banco do cenário em `1424 + cenário`. Um ID BT3 ainda pode nomear
outro arquivo existente e esconder a origem errada de um retrato.

A sonda não pode cortar toda entrada B14 pela última palavra de sua tabela.
O banco de voz japonês de alguns lutadores guarda o delimitador final de
lábios menor que o início. `BtlObj_BindTables` só usa a desigualdade entre
vizinhos para decidir a presença da fala, não esse final como tamanho.
A receita própria preserva a palavra como u32, limita a última fala ao
arquivo nesse caso e continua recusando conteúdo não reconhecido.

O censo de quatro volumes é uma lista de receitas e recusas, sem publicar
arquivos convertidos nem declarar suporte completo. Reconhecer os quatro
modelos de 52 entradas e os quatro efeitos de sete entradas não basta:
o censo completo encontrou outros modelos e cenários ainda recusados.
Nove metadados de posições indisponíveis têm parâmetros vazios, mas seu
primeiro bloco também não passa como TexFile. Não aceitar esses blocos
como rosto só por serem de posições indisponíveis no elenco.

A cauda de setor também depende do formato. As folhas 00961 e 00962 têm
bytes não nulos depois de `8 + packSize`, que `Load_InitScreen` não entrega
ao BPE. Cortá-las com `sem_cauda` recusava duas entradas que a receita USA
já preserva inteiras. A receita explícita `bt4_folha_bpe` recebe os setores
inteiros, valida a descompressão exata e o TexFile e preserva fluxo e cauda.
Só troca o cabeçalho, como a folha USA: não alegar conversão do conteúdo
para uma imagem BT4 final. `teste_fluxos_b14.py` recusa fluxo incompleto,
tamanho descomprimido errado e TexFile impossível; bytes e bits coincidem.

O banco `pzs4us0/50398.bin` tem amostras em 0x30, hd em 0x81DF0 e Vagi
válido. `Snd_LoadBank` usa os deslocamentos da tabela, sem exigir 0x20 ou
0x40; a receita B14 agora admite também 0x30, sem ampliar a receita USA.
Início dentro da tabela ou não reconhecido, Vagi fora do hd e maxNumber
excessivo continuam recusados, com restauração positiva.

Não confundir a faixa de 99 imagens de cenário com 99 arenas selecionadas.
Na B14 inglesa, a seção 39 da seleção do Duelo contém 66 posições: 65 IDs
de arena e o 35 de sorteio. A seleção rejeita 36..38 pelo desvio MIPS de
0x25F38C para 0x3BEC3C; a confirmação resolve 35 antes da luta em
0x3489E0..0x348A38 e 0x3BEDF8. Esses desvios estão no DBZP.BIN, carregado
em 0x334C00, e não na seção .text do SLUS. A sonda direta do banco não
percorre o seletor: forçar o 38 caiu em `SndHd_GetVagInfo` sobre um ADX
usado como banco. Preservar a falha, sem a atribuir ao conversor do modelo
e sem inventar um banco substituto. O catálogo completo ainda deve unir
as grades dos outros modos e distinguir modelos normais e divididos.

### O banco pela imagem comparava zeros (F9, parte A, 11/11/2026)

No BT4, o `BtlObjAnim_Load` troca o buffer recebido pela camada nativa (`PortGame_AnimationBuffer`) antes do
`Bpe_Decode` e devolve a camada. O banco gravava o próprio `sAnim`, que nunca recebia nada: as 361 animações do
retrato eram só zeros nas duas builds e saíam "conformes". Grave sempre o que a função de carga devolve, não o buffer
que se passou a ela, e faça o comparador recusar o que não pode ser verdade (um movimento descomprimido só de zeros):
a guarda nova acusou os 361 casos nos retratos antigos antes de valer. No mesmo piloto, metadados diretos e camadas do
jogador moram em buffers do host, em outro endereço em cada build; o jogo grava neles e no objeto ponteiros absolutos
para dentro deles. Ponteiro que cai na mesma região do host com o mesmo deslocamento é conforme, contado à parte, e o
negativo `ponteiro-host` (o mesmo ponteiro deslocado em 4 bytes) prova que a regra recusa o resto.

### Reparo do jogo condicionado a hash nunca roda no 360 (F9, parte A, 11/11/2026)

O `PortGame_RepairModelBody` do Tag Team nativo só repara o corpo do Majin Time Patroller (traje 2, modelos 7205 e
7207) se o FNV-1a dos bytes little-endian bater. No 360 o corpo chega convertido e o reparo nunca acontecia; o banco
pela imagem achou (x86 com 3, PPC com 0x1e453 em +0xE0). Todo reparo de carga que confere hash, assinatura ou valor
literal sobre dado do disco tem de ser antecipado na receita, antes da troca, como os das arenas. A prova não pode ser o
banco: x86 e PPC saem da mesma receita e concordariam no erro. O `teste_reparo_corpo_bt4.py` refaz o reparo do jogo
sobre o original e exige a receita, desfeita a troca, igual a ele; visto falhando em +0xE0 antes da correção.

### As recusas de teste no banco pela imagem (F9, parte A, 11/11/2026)

A imagem de teste converte as cinco recusas por receitas sem equivalência, então o banco acha diferença nelas (a arena
11 dividida, `pzs4us1/01533`, em `0x2796A0`). O banco não as aprova nem as esconde: um caso só vale como "teste" se
toda diferença da lista completa for número numa entrada que o censo confirma como de teste (a normal recusa, a de
teste converte); objeto, animação só de zeros ou qualquer entrada normal reprovam. A consolidação confere cada entrada
declarada pelo censo e recusa a declaração falsa; a regra tem autoteste com quatro casos que precisam reprovar.

### Bytes iguais num campo de 4 bytes são valor diferente (F9, parte A, 11/11/2026)

O banco recusou a arena 58 em seis palavras com os bytes iguais nas duas builds, e a primeira leitura foi "campos de
um byte, falso positivo". Errado: um watchpoint no x86 (o arquivo do estágio fica no heap do PS2, endereço fixo) mostrou
o `StgObj_LoadDef` gravando `hp`, `type` e `parent`, todos s32; bytes iguais num s32 são valores trocados entre x86 e
PPC. A causa era leitura fora da tabela (19 objetos, 11 definições), lixo diferente em cada ordem de bytes. Antes de
afrouxar o comparador, ache quem escreve e com que tipo; o watchpoint em endereço fixo resolve em uma rodada.

### Costura, malha desativada e cauda de lábios no B14 (F9, etapa 4)

A costura não precisa estar colada à última malha. O B14 conserva de
16 a 256 bytes não nulos nesse vão em modelos válidos. `ObjSeam_Transform`
lê `model + seamOfs` no SLUS 0x1101F4..0x11020C; a lista de partes para
em `last`, 0x1134E8..0x1134EC. O conversor B14 preserva apenas esse vão
depois de conferir os limites, a separação das malhas e as tabelas de
vértices/triângulos. Os outros bytes sem leitor conhecido continuam
recusados. Não dispensar o resto do modelo para fazer a carga passar.

Há malhas desativadas de 0x80 bytes. `MdlTex_RebaseChain`, no SLUS
0x1149A0..0x114A18, pula o fluxo quando `enabled=0` e avança por `next`.
O cabeçalho de 0x40 continua tipado, e só o espaço saltado fica em bytes.
`next` precisa avançar, estar alinhado e conter o próximo cabeçalho.
A receita USA conserva suas restrições anteriores.

`BObjFace_SetMouth`, no SLUS 0x24F738..0x24F780, usa `count` u16 em +8
e pares u16 a partir de +0x10. Seis arquivos B14 têm chaves antigas depois
de `count` ou após o último delimitador. Validar LIPS, contagem não zero,
limites e ordem dos inícios; preservar a cauda não lida. Não usar a
presença de bytes não nulos como prova de chaves adicionais.

Trinta modelos e seis arquivos de lábios passaram nas duas ferramentas
C89, com bytes e bits iguais. Os trinta mapas de leituras x86r já coletados
também passaram, sem outra rodada do jogo, em 3.475.685 posições. As cópias
com limite inválido, byte, marca ou largura do mapa adulterados foram
recusadas e restauradas. Isso ainda não prova o banco PPC pela imagem.

O espaço não lido da costura também pode estar entre as tabelas de
vértices e triângulos ou depois delas. No SLUS B14,
`ObjSeam_Transform`, 0x11022C..0x11027C, percorre `nv` registros de 0x70;
`ObjSeam_Draw`, 0x110450..0x1105B4, percorre `nt` registros de 0x20 e
endereça os vértices pelos três índices de cada triângulo. Antes de
preservar o complemento das tabelas como bytes, conferir limites,
alinhamento, ausência de sobreposição e cada índice menor que `nv`.
Conferir só as duas contagens não limita as leituras indiretas do desenho.

Essa distinção libera 24 recursos e a seção de modelo de outros quatro,
que continuam recusados na animação. Os 24 mapas já preservados conferem
2.692.959 posições, sem outra carga do jogo. Não dispensar os bytes
desconhecidos das animações para fazer esses quatro passarem. A receita
USA continua exigindo seu enchimento anterior. `teste_costura_b14.py`
confere números de 4/8 bytes, espaços preservados, os limites e os índices,
além de recusar cópias com byte ou marca adulterados.

### Globais sem DWARF ainda precisam das tabelas geradas (F9, etapa 4)

As builds atuais ligam `port/data` nas duas arquiteturas e podem executar
sem `port/build/gen/data`. A tipagem de globais de `campos.py`, porém,
ainda usa os rótulos e as diretivas dessas tabelas geradas. Sem elas,
`GLOBAIS DO .s 0` passava como preparação válida e a Evolution Z acumulava
centenas de classes ambíguas, apesar das 17 imagens iguais. Gerar com
`python3 port/tools/gen_data.py --asm asm` antes dos roteiros. Isso não
muda os objetos nem exige repetir o jogo: os dumps preservados podem ser
rejulgados com `REUSA=1` quando suas builds e a origem forem conferidas.

`campos.py --globais` agora exige a mesma lista de tabelas em `port/data`
e `port/build/gen/data` antes de iniciar o GDB. O teste
`teste_campos_preparo.py` recusa diretório ausente, diretório vazio, uma
tabela faltante e uma extra, sempre antes de produzir saídas, e restaura
o positivo. A lista completa é pré-requisito, não prova do conteúdo nem
substituto do julgamento dos dumps reais.

Uma rodada localizada sem som nem GPU só usa x86, x86r e PPC.
`reusa_origem.py --alvos` permite conferir somente essas variantes;
`roteiros.sh` passa a lista que já exige em `CARIMBOS`. Sem a opção,
continuam obrigatórias as oito variantes. Seleção vazia, repetida ou
desconhecida é recusada. Os testes adulteram o código de uma das três
variantes e veem a falha, restauram o positivo e também exigem a recusa
da rodada completa quando só há três builds. Isso permite rejulgar os
dumps existentes com builds novas sem recompilar cinco variantes que
o roteiro não usa, mantendo os carimbos originais dos logs.


### GSCF e bocas curtas do B14 (F9, etapa 4)

O pool GSDT do B14 deduplica constantes usadas como inteiro e float.
Gsc_GetInt (SLUS 0x2585C8) e Gsc_GetFloat (0x2585F0) fazem a mesma
leitura de quatro bytes; GscTask_PeekOperand (0x258A60..0x258A94) só usa
word >> 8 e o nibble de operando. O interpretador inteiro
0x257870..0x258D20 é igual byte a byte ao BT3. A receita B14 aceita
compartilhamento entre os dois tipos numéricos, conserva o conflito com
cadeias e preserva somente os valores que nenhum operando referencia.
A receita USA mantém as recusas anteriores.

00525 guarda quatro palavras além do dataSize declarado do GSDT.
Gsc_LoadFile, 0x257E24..0x257E60, chega ao GSDT pelos tamanhos dos blocos
anteriores e não usa aquele tamanho para indexar os valores. A receita
B14 exige os dois EOFC finais no limite do GSCF e admite só essa diferença
de 0x10. O cabeçalho declarado não é corrigido. Quatro outros arquivos
conservam mais de um setor nulo depois do GSCF: a receita recebe os setores
inteiros e exige zero depois do fim, sem exigir o último setor.

As bocas de evento 00751/00863 têm 41 entradas, 00764 tem 94 e
00798/00910 têm 200. BtlScript_GetFile8Entry usa apenas file[n+1],
como no BT3. A receita própria admite até 300 entradas e reutiliza os
limites LIPS/count da voz B14. As outras quatro variantes antes recusadas
têm chaves antigas depois de count, que o rosto não lê. Não ampliar a
receita USA nem trocar os bytes dessas chaves antigas como números.
A receita não prova que todo roteiro usa índices dentro da tabela curta;
essa prova continua sendo do combate e da História pela imagem final.

Os testes conferem as regiões numéricas e preservadas por bytes e bits,
veem falhar cópias com byte/marca trocados e entradas com limites, etiquetas,
índices, tipos, alinhamento e count inválidos. Conservar as saídas das
ferramentas PC/PPC e testar os estragos também na ferramenta PPC, onde
unsigned long tem 32 bits: conferir limites por subtração antes de somar.

### A pose do visor B14 é um arquivo sem BPE (F9, etapa 4)

O SLUS B14 0x26BF0C..0x26BF60 carrega 0xF3C + personagem com
File_LoadSync e instala o resultado em obj+0x754 antes de PlayModel.
É pzs4us2/00500..00749, com BobjAnim direto, e não uma tabela externa.
Aplicar sem_cauda por contagem u32 transformava seus primeiros campos
numa contagem sem sentido. A receita bt4_pose recebe os setores inteiros
e usa as mesmas trilhas/eventos/volumes validados das animações B14.

233 poses conformes não autorizam ignorar a 00738: eventCount=1 e um
volume fora da seção colidem com as trilhas. Ela continua recusada até
provar o que o caminho original alcança. Das 250 posições, outras 16
são ADX ou vazios. O fallback atual do port para a animação zero não é
prova de equivalência da pose própria carregada pelo MIPS.

### END do rebase VIF B14 é uma palavra, não um quadword (F9, etapa 4)

MdlTex_RebaseChain, SLUS 0x114860..0x114B18 (696 bytes iguais ao BT3),
avança de quatro em quatro bytes até achar 0x70000000. Sete modelos B14
contêm essa sentinela na segunda ou terceira palavra do rodapé de 16 bytes,
com as demais zeradas. Qwc ainda limita exatamente o fluxo DMA do RET;
não aumentar o pacote até outra sentinela qualquer. A receita B14 aceita
somente uma END naquele rodapé e zeros nas outras palavras do caso deslocado.
Converte o rodapé em u32 porque o rebase o lê, mesmo depois do fim da DMA.
Não tratá-lo como bytes opacos só porque a DMA retorna antes dele.

Cinco modelos têm chaves antigas após o rodapé das cadeias de boca.
Essa seção não contém outros ponteiros: a DMA termina no RET e o rebase
na END. Depois de validar ambos os limites, só o complemento fica em bytes.
A receita USA ainda exige sua END na primeira palavra e sua cauda nula.
Os doze mapas x86r preservados passaram sem outra execução do jogo.

### Reserva dos metadados não é TexFile (F9, etapa 4)

Os metadados 00911..00914 e 00981..00985 têm três seções, mas somente a
primeira está presente: um ADX de reserva, com parâmetros e câmeras vazios.
Correspondem aos quatro marcadores 161..164 e às cinco posições 231..235
sem traje. O perfil IsCharacter exclui esses casos. Não aceitar o ADX
como rosto nem ampliar a receita dos metadados de um lutador. A receita
explícita bt4_reserva_metadados confere a tabela, os dois blocos vazios
e o ADX inteiro; conserva o fluxo como bytes. Sua seleção no censo é só
para esses nove índices, conferidos contra o perfil inglês identificado.
Isso classifica recursos indisponíveis, sem criar personagem ou provar
que outro modo nunca os pede no executável original.

### A cauda depois da tabela de modelo B14 pode conservar dados antigos (F9, etapa 4)

BObjFile_GetEntry, SLUS 0x24FA20..0x24FA4C, só compara vizinhos e devolve
o início arredondado. Dez modelos válidos têm bytes não nulos depois do
último delimitador, inclusive setores adicionais. O conversor B14 recebe
o arquivo inteiro, valida todos os offsets contra o fim lógico dentro do
arquivo e converte as peças antes de preservar a cauda. Se uma referência
indireta tiver convertido algum byte nessa região, a marcação recusa a
sobreposição: não marcar a cauda antes das peças, pois PacoteImagem pula
pacotes já marcados. A prova sintética tem uma imagem apontada além do
fim lógico e exige essa recusa, nas duas ferramentas.

Dois desses modelos mostram MSCNT (0x17000000) antes da END no rodapé.
O mesmo leitor do rebase avança por palavras e alcança esse código. No
caso deslocado, admitir só zeros/MSCNT antes de exatamente uma END e zeros
depois dela, conservando o rodapé inteiro em u32. Qwc não muda. Modelos
com o delimitador fora do arquivo continuam recusados, sem inventar seu fim.

Para sondar menus com a build sem janela, não copiar BT3_DEMO=1 do banco:
essa variável inicia diretamente a demonstração e o programa pode terminar
com rc=0 sem o roteiro chegar a fim. Retirar BT3_DEMO/BT3_REPLAY, exigir o
fim real do roteiro e guardar a saída descartada. O primeiro Duelo B14
correto desta coleta chegou à seleção (39), mas o roteiro BT3 não completou
a seleção B14; seu rc=2 e os rastros continuam diagnóstico, sem aceite.

### Seleção B14, limite do preparo e Flash sem a tag final (F9, etapa 4)

A seleção B14 tem 16.008.304 bytes descomprimidos, acima dos 9 MiB do
mapa do gancho da USA. Uma recusa genérica de BPE pode vir desse teto,
mesmo quando o fluxo inteiro fecha e o tamanho descomprimido é exato.
CONV_BT4_MENU_MAX limita apenas o preparo explícito no PC a 16 MiB;
CONV_JOGO_MAX, as faixas da USA e o conversor global não foram ampliados.
A imagem final precisa levar o conteúdo pronto, sem esse preparo no console.

O MIPS da seleção reloca 250 fichas (DBZP 0x343C1C/0x34B1F0) e 99
ícones de estágio (0x343C84/0x34B260). O pacote tem 57 seções, e a nova
57 é instalada pelo acesso em 0x345060. Ela contém 249 tabelas de oito
textos u16 de traje; não ampliar para 250 nem inventar a linha ausente.
Os grupos continuam com até sete formas e cabem na grade de 165 células;
IDs e formas numéricos alcançam 249. O ID do grupo com formCount>0 é
substituído pelas formas ao montar a grade: um negativo desse limite
precisa estragar uma forma ou o ID de uma célula simples, não aquele
campo sem efeito.

O Flash 32 da seleção termina depois da raiz e de um byte zero, sem os
oito bytes da tag 0. Os leitores baixos 0x10A6E0..0x10AD58 são idênticos
ao BT3 e só procuram as listas conhecidas. A receita B14 admite esse fim
apenas depois de todas as tags 2/3/4/6/7, com a raiz por último e menos de
oito bytes restantes, todos zero. A receita USA ainda exige a tag final.

Os cinco BPE 00007..00011 não são fontes: são fundos da História com
dois registros TexFile. HistResult em 0x340E98 troca a base 0x3FE por 8;
o helper B14 0x3BE8A4 consulta a tabela de oito sagas em 0x3BE7D8, com
valores até 4, e a derrota usa 3. A faixa inteira fica assim demonstrada.

### Câmeras B14 podem atravessar a próxima subentrada e o fim lógico

No metadado 00962, a segunda câmera alcança a terceira e a cauda física.
A primeira tentativa de tratá-las separadamente falha no limite interno;
converter uma e depois ler o cabeçalho da outra também relê dados já BE.
Leia todo o grafo original, valide contra os setores efetivamente carregados
por File_LoadSyncEx e só então una as palavras compatíveis. A assinatura
CMAn não tem leitor, mas pode ocupar flags de chave de outra câmera.
Só preservá-la como bytes nesse alias muda a interpretação numérica.
Não presuma versão zero: duas câmeras têm 0x20202020 na origem. No MIPS
FixupAnim apenas rebasa ou zera unk1C e EvalAnim não o dereferencia.
Isso não autoriza aceitar cabeçalho inexistente ou chave além do arquivo:
as câmeras inválidas dos efeitos 02033 e 02209 permanecem recusadas.

### RET de cenário não usa a sentinela do rebase dos lutadores

A receita USA comprovou END após todos os RET, mas quatorze arquivos B14
começam outro RET logo após o fluxo anterior. O leitor de cenário emite
CALL e a DMA retorna pelo RET; não executa esse rodapé. Confira o consumidor
antes de reutilizar o MdlTex_RebaseChain, que varre palavras até END.
A receita bt4_cenario valida NOP, MSCNT e V4-32 e troca só a cadeia
limitada por qwc, mais o END completo quando presente. Nomes ou arquivos
parecidos não provam que o leitor tem a mesma procura de sentinela.

O piloto de bits expôs outra diferença: ja() exige a largura da estrutura,
mas Conv_Marca devolve apenas 1 no mapa de bits. O preparo offline B14 usa
um mapa temporário de larguras e gera os bits dele, com a mesma validação
de aliases. Não se afrouxou ja() no caminho USA.

No verificador Python, capture ctypes_buffer.raw uma vez antes de percorrer
bytes: cada acesso à propriedade copia o buffer inteiro. O piloto de cenário
copiava megabytes para testar cada bit e foi interrompido. A versão final
confere bytes completos do mapa e só os bits restantes individualmente;
a prova não muda, o custo deixa de crescer com o quadrado do tamanho.

### Malha rolante B14 sem grupos não percorre geometria antiga

O cenário pzs4us1/01560 tem uma malha rolante com numGroups=0 e
triângulos antigos após o cabeçalho. EftMesh_Init e os quatro desenhos,
SLUS 0x1A7608..0x1A8720, são iguais aos 4.376 bytes da USA: só os grupos
levam aos triângulos e vértices. A receita B14 conserva esse complemento
em bytes depois de conferir o cabeçalho e seus deslocamentos. A USA
mantém a recusa. Um grupo adulterado para 1 não pode usar essa exceção.
teste_malha_vazia_b14.py confere bytes, larguras, bits e restaurações.

Não generalizar a exceção para referências inconsistentes: em 01533,
uma lista da árvore aponta para uma parte, e em 01545 uma suposta tabela
de polígonos aponta para nós de colisão. Evitar a segunda troca de u32
no segundo caso apenas revela índices de vértice negativos no original;
não é prova de um alias válido. Esses arquivos continuam recusados.

### Rastro de lâmina B14 usa a subentrada 10, sem GetCharPackEntry

O levantamento só das chamadas de BtlScene_GetCharPackEntry não encontra
o leitor do rastro. EftBlade_FindDef B14 (SLUS 0x19D230..0x19D258) chama
BtlObj_Get de 0x2499B0, toma obj+0x58 e chama BObjFile_GetEntry com índice
10. É a definição EftBladeDef de 64 bytes: base, tip e color (três Vec4),
layer e chara u32, oito bytes sem leitor. EftBlade_Update em
0x19C8E4..0x19C910 copia base/tip; EftBlade_Draw consome cor e camada como
na USA. A receita B14 confere tamanho, camada 0..3 e personagem até 249.
A USA segue recusando essa subentrada, sem estender sua receita.

Quatorze pacotes contêm o rastro; doze arquivos inteiros agora convertem,
e dois continuam recusados antes dele. O MIPS é a prova: ambos os forks
ainda usam a tabela estática de oito personagens em EftBlade_FindDef.
Converter o recurso não corrige esse consumidor; a lacuna fica para a
parte B, sem atribuir ao fork um comportamento que ele não implementa.

### Caudas dos efeitos B14 seguem os limites de seus leitores

BtlScene_GetPackEntry/Size (0x12CD58..0x12CD90) consulta os offsets
vizinhos, sem usar o fim físico como tamanho do pacote. EftEmit_LoadSet
(0x14CEB0..0x14D3B0) consome as entradas pelo cabeçalho. A tabela de
02059 e as subtabelas de 02139/02199 terminam antes da sobra física.
Converter as peças antes de preservar o complemento mantém as referências
indiretas numéricas; o fim lógico não pode passar do bloco.

As segundas structs dos tipos 5 e 16 têm 0x114 e 0x84 bytes nos leitores
EftPtcl_SetKey/BlendKeys (0x182CE8..0x1853C8) e
EftLine_SetKey/Animate (0x195130..0x195718). O B14 conserva dados
antigos depois delas. Não exigir zero nem convertê-los como parâmetros.
A receita B14 agora também recusa a struct menor que o leitor; isso
expõe antes o defeito original do 02157, sem liberar seu pacote vazio.

EftSprPack_Get/Bind/FindKey (0x1ACF00..0x1AD138) percorre layerCount
camadas e a soma de keyCount chaves, a partir de keysOffset. O 02158 tem
um vão antes das chaves e uma cauda. Validar assinatura, limites e
ausência de sobreposição antes de preservar o complemento. Todos os
intervalos MIPS acima coincidem byte a byte com a USA; os caminhos USA
do conversor seguem exigindo o enchimento anterior.

A sétima posição de 02051 só tem dezesseis zeros. BtlObj_BindTables
(0x24FC7C..0x24FCB4) instala cinco técnicas e o pacote 6, sem ler a 7.
O caso é aceito apenas vazio ou com esses dezesseis zeros, sem aceitar
conteúdo desconhecido. teste_cauda_efeitos_b14.py confere os três formatos
e observa entradas, bytes e marcas adulterados falharem, com restauração.

O teste geral teste_formatos_b14.py ainda exigia cauda nula para os
metadados, embora o grafo de câmeras validado em b3dc2e9a preserve o
complemento físico. Corrigida a expectativa da cópia de 00750: o byte
fora das referências fica em bytes, como já era comprovado pelo teste
específico de câmeras. A versão antiga falhou antes de ser ajustada.

### A câmera de efeito B14 pode atravessar o fim lógico do pacote pai

Em 02204, a entrada 8 do pacote pessoal termina em 0x91460, mas a
tabela interna da câmera acaba em 0x91FE0, fim físico do mesmo pacote.
BtlScene_GetPackEntry usa a base da subtabela e FixupAnim/EvalAnim
(0x23D1E8..0x23D3F0, mesmos 520 bytes da USA) segue a base de CMAn.
Não se alteram offsets nem contagens para ajustá-los ao pai. A receita
B14 exige que a extensão caiba no bloco físico, que nenhuma subentrada
posterior tenha conteúdo e que a câmera tenha CMAn e referências válidas.
Os efeitos 02033 e 02209 continuam recusados. A prova de 02204 confere a
união das palavras vivas, inclusive depois do fim lógico do pai; cinco
estragos e doze provas adulteradas foram recusados e restaurados nas
ferramentas PC/PPC. Agrupar palavras consecutivas no verificador evita
reconferir milhares de trechos para cada byte estragado da mesma região.

### O último TexEntry de seis modelos B14 é o primeiro cabeçalho DMA

Em 02314, 02762..02765 e 03176, count inclui o primeiro pacote de
imagem como registro extra. Os três primeiros u32 desse suposto registro
são zero e o pixOfs do primeiro registro aponta exatamente para ele.
Converter o tex0 dessa view como u64 entra em conflito com o DMA de u32.
Res_RelocateOffsets só consulta pixOfs/clutOfs, ambos zero, sem escrever
ponteiros nesse registro (0x10A028..0x10A0A8). UploadRange pode percorrê-lo,
mas os envios de imagem/paleta também param nesses zeros (até 0x10A5A0).
Esses 1.400 bytes são idênticos à USA.

InitAlphaSlots e ObjDraw_UploadTextures limitam os materiais por
texFirst/texCount do modelo, sem alcançar o registro sobreposto. O rosto
também deve ter índice anterior a ele. A receita B14 só dispensa a view
TexEntry quando essas condições e a coincidência com o primeiro pacote
forem exatas; o cabeçalho do DMA continua validado e convertido, assim
como os u32 zero que o rebase lê. A contagem original não é alterada.
O caso também ocorre na tabela alternativa da entrada 26 de 02762/02763,
selecionada pelo salto B14 em InitAlphaSlots. As receitas USA não mudam.

Não basta ignorar qualquer última textura: um material ou rosto apontado
para esse registro, pixOfs/clutOfs não nulos ou DIRECT inválido deve ser
recusado. teste_textura_dma_b14.py vê os seis estragos falharem e restaura
os positivos no PC/PPC. Os seis mapas x86r já coletados conferem as
leituras sem outra execução do jogo.

### Offsets virtuais após uma animação nula B14 não são bytes faltantes

02880..02883, 03549..03551, 03607 e 03789 têm offsets finais maiores que
o arquivo, mas a última região física é uma animação 29..36 inteiramente
nula. Há no mínimo 0x94 bytes presentes: zero eventos e 71 trilhas vazias.
Os leitores de animação não alcançam além do cabeçalho nessa forma. Todas
as demais animações/câmeras até a 43 são vazias. As entradas não vazias
44..52 ficam inteiramente fora do arquivo, e a 26 está vazia. O BindTables
B14 busca nomes/falas/câmeras dos metadados, pelos saltos em
0x24FBBC..0x24FD48; a 52 não é lida como TexFile sem a 26.

A receita B14 confere a forma inteira antes de aceitar esses offsets:
tabela de 52 posições ordenadas/alinhadas, animação cruzando o fim só
em 29..36, cabeçalho completo, todo o trecho físico final nulo, nenhuma
outra câmera/animação externa e nenhuma entrada 44..52 começando dentro
do arquivo. Não preenche bytes, não muda offsets e não corta referência
viva: a animação é convertida apenas até o fim físico, que contém todo
o seu grafo vazio. Qualquer evento, trilha, câmera ou 26 presente mantém
a recusa. A pergunta anterior sobre reparar modelos não precisou de
uma correção dos dados: o fim virtual é conservado, não adivinhado.

A prova confere os valores originais da tabela e o mesmo resultado para
os dados físicos numa cópia cuja tabela é limitada ao arquivo, usando
o percurso regular do conversor. Os nove mapas x86r preservados também
passam. Os antigos nove negativos do teste de cauda passam a positivos
em teste_modelo_sem_cauda_b14.py; sete cópias com referências vivas ou
forma diferente continuam recusadas, restaurando os originais.

### A 52 com BOM e a 26 presente ainda dependem dos olhos da 13

A suspeita de tratar 02828/03684 como TexFile pela presença da 26 tinha
uma condição anterior faltando: ambos têm a entrada 13 vazia. CreateFace
(0x24F490..0x24F534) só cria o bit EYES pela 13; só esse bit chama a
inicialização de olhos (0x24EB38), que passa pelo salto B14 de cópia da
52 (0x3BEF90). UpdateFace (0x24F428..0x24F490) só pisca com o mesmo bit,
e GetFaceTexture (0x24F8A8..0x24F930) só segue a tabela de olhos quando
o quadro de olho é não nulo. Sem olhos na 13, o BOM antigo da 52 não
é lido. A receita conserva esses bytes; se a 13 existir, a 52 tem de
ser TexFile e um BOM é recusado, em vez de aceito como texto.

O primeiro teste com mapas passou para 02828 e falhou corretamente por
ausência de mapa do 03684. Foi coletada somente essa carga x86r (220,
traje 2, normal), com a build diagnóstica já preservada: 111.432 leituras
numéricas do modelo, fim íntegro e mapa conforme, sem PPC sobre originais.
O segundo ensaio usa os dois mapas e aprova bytes, bits, negativos e
restaurações PC/PPC. Não trocar uma prova de consumidor por uma suposição
baseada somente no tipo de arquivo ou na presença da entrada 26.


### Trilhas constantes e volumes de eventos B14

SampleRot (SLUS 0x24BFCC..0x24BFF4) retorna o quaternion quando
count == 1 antes de consultar os quadros. A trilha tem doze bytes vivos,
não quatorze. Exigir os dois bytes finais recusava dez animações de bancos
B14; eles podem pertencer à próxima trilha. Na USA conserva-se a receita
anterior. A ponte Port_ConvertAnim precisa escolher bt4_pose pelo perfil;
provar só o conv_tool não exercita essa escolha.

UpdateEvents (0x24CD28..0x24CE18) guarda o último HIT_BEGIN e só segue
shape em HIT_END quando as contagens de aberturas e fechamentos coincidem.
Uma abertura sem fechamento não aponta um volume vivo. Conservam-se todos
os campos do evento; só o complemento não lido fica em bytes. Isso não
libera uma trilha sobre o evento: 00738 e sua cópia BPE continuam recusadas.
O teste teste_animacao_estatica_b14.py liga a ponte real nas duas
arquiteturas e substitui somente o perfil e a saída fatal. Os verificadores
anteriores de animação e pose também precisam desta partição: o sintético
que quer testar volume vivo deve ter um HIT_END correspondente.

A auditoria dos 85.653 conteúdos BPE encontrou uma recusa restante após
o filtro atual do port, em 01828/353. O filtro zera ponteiros de trilhas
inválidas antes da conversão; sua aceitação não prova fidelidade ao MIPS,
nem conversão completa dos bancos. Nunca usar a auditoria como aceite de
combate ou como motivo para publicar imagem parcial.


### Partes FATX: tamanho lógico não é o tamanho do primeiro arquivo

O iso360.c originalmente tinha um handle por via e usava GetFileSizeEx
para identificar a imagem inteira. Em partes, manter esse tamanho faz o
PVD válido parecer truncado. O índice é conferido antes dos dados e fornece
o total lógico; cada parte também tem seu tamanho físico conferido.
As duas vias precisam de todos os handles, e ler() precisa repartir leituras
na fronteira sem misturar suas travas. O formato está em
formatos/iso-partes.md. O transporte não identifica B14 nem publica uma
conversão incompleta.

A prova PPC da camada POSIX precisa de _FILE_OFFSET_BITS=64 para testar
arquivos esparsos maiores que 2 GiB: isso é do adaptador Linux do teste,
não do leitor XDK, que usa LARGE_INTEGER/SetFilePointerEx. Um teste só
com partes pequenas não prova o limite de offsets físicos do FATX.
Mutante tem de compilar: a primeira cópia que retirava o teste do CRC
parou em -Werror por variável sem uso. O mutante final conserva o uso,
compila e é acusado na execução, com o positivo restaurado.

**O console grava menos do que o formato aceita** (12/11/2026, primeira subida da imagem do BT4): a parte `.000` de
0xFFFFF800 bytes (2.048 abaixo de 4 GiB) subiu pelo FTP da FreeStyle, o servidor respondeu ok ao `STOR`, e o disco
ficou com 0xFFF00000 bytes, 1 MB a menos; só a releitura com md5 acusou. O `dividir_imagem.py` passou a cortar em
0xF0000000 por padrão (o índice guarda o tamanho nominal e o leitor aceita qualquer múltiplo de 2.048, então não muda
nada no 360). Para a sessão daquele dia bastou juntar as partes e redividir com `--parte 4026531840`: o conteúdo lógico
é o mesmo, e o md5 da soma das partes conferiu igual. E o envio das partes tem de parar no primeiro md5 errado, antes do
`.idx`: a primeira subida mandou o índice por cima da parte truncada, e ele foi renomeado no console antes de alguém abrir.


### O fim da técnica B14 pode ocupar a contagem de seu modelo

Em 02156, a técnica 3 tem 35 entradas, a primeira em 0x90. A palavra
em 0x90 é ao mesmo tempo seu fim (0x397D0) e a palavra 0 do modelo.
BtlScene_GetPackEntry/Size (0x12CD58..0x12CD90) usa os vizinhos;
BObjFile_GetEntry (0x24FA20..0x24FA4C) não lê a contagem do modelo.
Depois dessa palavra há a tabela completa de 252 offsets, entrada 1 em
0x400, geometria na 3 e texturas na 12. Não substituir 0x397D0 por 252:
isso corromperia o fim do pai. A receita valida a tabela e o modelo numa
cópia privada, mas aplica só as trocas originais a partir da palavra 1.
A palavra compartilhada é u32 e se troca uma vez pelo pai.

O controle independente separa as tabelas em outra cópia, percorre a
receita regular e projeta os bytes/marcas de volta. Negativos cobrem
sobreposição maior, limites e geometria. A sonda de conv_tool precisa
retirar e recolocar a cauda de setor com sem_cauda, como o censo: o
arquivo completo de 02156 acaba em 0xAB800, mas o fim lógico é 0xAB700.

### ID de File_Request não é o índice do AFS

File_Request3 recebe IDs a partir de 1. PortGame_FileIndex retira um
antes de ADXF_OpenAfs. Assim, modelo B14 de ID 1523 + cenário está em
pzs4us1/(1522 + cenário).bin. Os oito arquivos ainda recusados em
01533/01545/01568/01580 e suas versões divididas correspondem aos
cenários 11/23/46/58, não 10/22/45/57. Todos estão na grade do Duelo;
o erro de rótulo não os tira do denominador. A lista catalogo.tsv
original já usava índices AFS; o texto de relatórios posteriores os
confundiu com os IDs de chamada. Conferir o caminho observado na carga.


### Câmeras dos efeitos também dependem dos tipos das técnicas

Só os grupos de efeito 2 (EftShotTech) e 9 (EftRushShot) buscam a entrada
8 do pacote pessoal. A tabela gEftShotClass de 0x2C3700 e os inicializadores
0x1582F8/0x15C5F0 são iguais na USA e no B14. As chamadas com índice 8
estão em 0x158374 e 0x15C694; o slot 2..4 escolhe a câmera 1..3.
EftShot_BuildParam (0x14B108, 2.008 bytes iguais) lê o tipo em
parâmetros+0x29D0+0x138, três bytes dos metadados B14.

Em 02033, os tipos são 0, 2 e 0: só a segunda câmera é consumida.
A terceira posição aponta para dentro das chaves da segunda, não para
outra CMAn. A receita contextual bt4_efeitos_camera2 troca a união das
palavras da câmera viva, mesmo depois do início dessa posição antiga,
e preserva o complemento. Não apaga offsets nem exige uma assinatura
para um ponteiro que não é consumido. O censo só escolhe essa receita
quando a normal recusa e os metadados completos, validados pela própria
receita, comprovam a máscara 2. Habilitar a terceira câmera nos metadados
faz o caso voltar a recusar. O --formato explícito tem esse contrato
adicional; não o usar por uma câmera ser inválida.

O helper de câmeras dos metadados foi compartilhado para planejar o
grafo antes de trocar. A receita comum dos efeitos continua anterior;
241 metadados e os controles de efeitos B14/USA foram conferidos. Isso
não autoriza cortar chaves de uma câmera viva truncada como a de 02209.


### Antecipar o rebase nativo não é liberar colisão sobreposta

Em 01545/01580/01644/01679, o parser Port_TagStageRepair já integrado
reescreve três offsets da mesma malha antes da relocação. Seus dados são
autocontidos logo após o cabeçalho; os offsets antigos apontam para outra
malha e expõem índices negativos. Apenas permitir uma segunda troca u32
não reproduz esse caminho. A receita explícita bt4_cenario_rebase antecipa
no PC esse caso do port nativo, conservando a mesma política de jogo.

A decisão vem do código Tag Team atual, em port/src/gs/stage_scale.cpp,
AGPL-3.0, não de uma hipótese nova sobre o MIPS. Exige o grafo antigo
inválido por índice negativo, nós = 2*triângulos-1, tamanhos contíguos,
caixa nova igual à do cabeçalho, índices e filhos válidos e coordenadas
finitas limitadas, antes de escrever os três offsets little-endian.
Depois, a receita normal confere e converte todo o recurso. O censo só
a tenta se a receita normal recusou. Não esvazia colisões removidas nem
substitui malhas de zonas fora da área jogável.

A prova liga o reparo real, preparado para C++03, nas duas arquiteturas.
A saída C89 é igual à conversão do original após o reparo nativo PC; o
reparo PPC sobre essa saída não altera byte algum. A receita normal e
a USA continuam com bytes/marcas iguais. Conferir limites antes de
multiplicar offsets por quatro, especialmente no conv_ofs de 32 bits
na PPC. Isso ainda não resolve a lista da célula dos cenários 11/46.

### O reparo nativo de cenário inteiro, e a malha "já convertida" por acaso (F9, 09/11/2026)

O Port_TagStageRepair (port/src/gs/stage_scale.cpp, Tag Team, AGPL-3.0) é tudo ou nada e tem três casos: objeto
removido pelo exportador do B14 (marcador 0xFFFF4785/86/87 em todo triângulo, malha logo após o cabeçalho: zera a
contagem de nós), offsets antigos (o rebase de 23/58) e zona estática inteira fora do cilindro jogável com malha
inválida (aponta a zona para a primeira malha vazia). A receita bt4_cenario_rebase antecipa os três com as regras
do colisor nativo (bt4_cenario_reparo_diag devolve só o reparo); teste_reparo_nativo_b14.py prova bytes iguais à
ferramenta nativa nos 198 cenários (8 reparados: arenas 11, 23, 46 e 58, normal e dividida). A cauda de uma malha
esvaziada (vértices, polígonos e nós) fica como bytes, como nas órfãs.

Armadilha que só apareceu comparando com o nativo: na arena 11, quatro zonas apontam a malha para lixo que já tinha
sido convertido como u32 por outro caminho, e o `ja()` da colisão aceitou como "malha já convertida" sem erro. A
conversão passava, mas no console a zona leria lixo. Conversão que passa não prova que cada ponteiro caiu numa
estrutura do tipo certo: compare com o reparo ou leitor nativo quando houver um.

### Habilidade sem efeito pode emprestar a palavra zero ao parâmetro anterior

02157 acaba o último parâmetro da habilidade 1 com 0x80 bytes. O leitor
EftLine_SetKey ainda lê scroll[2] em +0x80; essa palavra é zero e já é
o começo do pacote de dezesseis bytes da habilidade 2. A segunda tem
classe -1 nos parâmetros de 00907. EftShotNull_Init só guarda o slot;
Update encerra a instância sem interpretar pacote. Não corrigir o fim
publicado nem inventar um efeito para consumir o cabeçalho restante.

A receita explícita bt4_efeitos_habilidade2_vazia exige esse contexto
validado e a forma [0,16,0,0] no pacote seguinte. Valida a primeira
habilidade numa cópia com o fim estendido quatro bytes, aplica as larguras
no original e conserva os valores de todos os offsets. Só a palavra zero
compartilhada é numérica; os outros doze bytes não têm leitor. O controle
independente separa os pacotes e projeta bytes e marcas de volta.

O seletor contextual também recusa tipos fora de -1 e 0..9, os valores
da tabela MIPS, antes de concluir que uma câmera não tem consumidor.
Testar só a máscara 2/9 deixaria um tipo desconhecido passar por inativo.

### Separar a trilha de uma pose preserva suas duas leituras

00738 não tem volume vivo: sua abertura nunca é fechada. O conflito real
é a trilha 0, de 148 a 222, sobre o evento de 148 a 164. SampleRot lê
sete quaternions e sete quadros; UpdateEvents lê o evento com outra
largura. Os dados são válidos nas duas vistas. A receita explícita
bt4_pose_vistas duplica a trilha em 0xA94, depois da última trilha viva,
e ajusta somente seus offsets. O arquivo conserva 4.096 bytes, todos os
campos do evento e todos os valores das 56 trilhas. Não é o filtro nativo
que zera a trilha sobre o cabeçalho; esse filtro continua como estava.

Antes da cópia, conferir a cauda inteira nula, espaço, eventos, volumes
e todas as outras trilhas. A cópia privada passa pela receita normal
antes de publicar a normalização. O controle independente compara todos
os bytes/marcas e os bits. A prova compila os corpos atuais de SampleRot,
SamplePosRot, Quat_Unpack/Slerp e Mathf_Acos sem alterar suas operações.
Na PC, o original e a pose separada produzem as mesmas 21.230 amostras;
na PPC, a separada BE dá os mesmos eventos, cursores e componentes com
tolerância de 2e-6 para libm, em ambos os sentidos e passos de meio quadro.
Adulterar uma chave na cópia LE faz o comparador de amostras recusar.

Não aplicar esta receita à cópia BPE só por ter a mesma pose: ela tem
2.708 bytes e não tem a cauda exigida. O caminho atual já a filtra antes
da conversão. A outra recusa após esse filtro é 01896, entrada 261:
o volume vivo começa no último evento, em 0xC4. Esse caso é distinto.

### Volume B14 sobre evento precisa ser separado antes de recomprimir

A auditoria após o filtro nativo deixou uma recusa, 01896/261: o volume
vivo em 0xC4 sobrepõe o último evento. Em 0xCC, o evento lê dois u16 e
o volume lê um f32. Não basta permitir uma segunda troca u32. Entre o
fim dos eventos, 0xD4, e a primeira trilha, 0xF4, cabem os 32 bytes do
volume. A receita bt4_personagem_anim os copia para lá e ajusta os shapes
que realmente o usam. Uma cópia privada valida o grafo inteiro separado
antes de publicar qualquer mudança no fluxo.

Esse preparo é no PC: o BPE continua expandindo para little-endian, com
o mesmo tamanho. O fluxo de 3.113 bytes passa a 3.105, dentro da mesma
entrada. O console conserva seu filtro e a conversão após descomprimir;
não faz esse reparo ao abrir arquivo. Os outros 240 bancos são byte a
byte iguais à receita anterior; apenas essa entrada muda em 01896.
Depois do preparo, as 85.653 animações passam pela receita com o filtro
nativo, nas quatro partições independentes da auditoria PC.

A prova funcional inclui os corpos reais de UpdateEvents, TestEvent,
GetEventArg e MaskToNode, além dos amostradores: a posição das referências
muda, mas eventos, volume ativo e cursores não. Adulterar três componentes
do volume faz a comparação recusar. Ao extrair funções para uma prova,
procurar a declaração no começo da linha, não a primeira ocorrência do
nome: a chamada de TestEvent aparece antes de sua definição. O único
aviso suprimido na prova isolada é a comparação signed/unsigned já
existente no corpo original; suas operações não são reescritas.

### Corpus funcional de animações sem guardar a saída inteira

auditar_amostras_b14.py prepara cada banco B14 no PC e usa o filtro
nativo atual nas duas referências. A referência LE anterior roda só no
PC; a PPC recebe a expansão preparada e convertida. Os corpos reais dos
amostradores e de UpdateEvents são ligados isoladamente. Cada osso é
amostrado de -1 até length+1 em meios quadros, nos dois sentidos, e os
eventos em todos esses passos. O comparador lê dois fluxos binários LE,
com metadados/cursores exatos e componentes float com tolerância 2e-6.
Não gravar centenas de milhões de linhas no disco: só os resumos e as
entradas de falhas ficam, com os erros dos processos e os hashes das fontes.

Conferir também os totais esperados de animações, amostras e passos de
eventos em cada banco. Igualdade entre fluxos sozinha não detectaria um
leitor que parasse cedo dos dois lados. NaN compara por classe, é contado
e não prova finitude; infinitos têm sinal exato. Esse limite aparece no
resumo. Se um leitor ou comparador falha, encerrar os dois filhos e
conservar os corpora daquele banco. O comparador foi visto recusando
seis estragos de cursor/metadado, float, NaN, truncamento e comprimento,
sempre restaurando o positivo. O piloto final 01750 provou 361 animações,
3.170.274 amostras e 29.179 passos de eventos, com zero não finitos.
Não é prova do retarget, da carga completa, do desenho ou da imagem.

### Leitor B14: rótulo USA, cauda e stdio dos metadados (F9, etapa 4)

A ISO B14 inglesa conserva o rótulo SLUS_21678. O BOOT2 do SYSTEM.CNF
aponta para SLUS_219.78; não decidir o perfil só pelo rótulo. O tamanho do
PVD é 5.914.853.376, enquanto o transporte inclui também os arquivos da
cauda e o rodapé. Conferir os dois tamanhos separadamente, CRC, SHA-256
da cauda e os três programas de identidade antes de publicar o perfil.
O bit parcial continua proibido mesmo com BT3_IMAGEM_TESTE=1; só o bit
de teste pode ser liberado por essa chave, com aviso no diário.

Os quatro volumes B14 são fluxos de setores. Sua tabela de comprimentos
u16 está no DBZ4 original, autenticado pelo hash; não tentar lê-los como
AFS. Uma extensão tem preenchimento depois da última entrada: o negativo
de volume truncado precisa cortar o conteúdo exigido pela tabela, e não
só um setor daquele preenchimento.

PortGame_Metadata usa fopen diretamente. Provar só Port_FileReadAt não
exercita esse caminho. O ensaio com cookie de stdio abre os quatro arquivos
da cauda e os metadados sem uma pasta de dados existente. Na glibc,
_FILE_OFFSET_BITS=64 redireciona fopen para fopen64: o adaptador de teste
precisa envolver ambos, senão o perfil volta silenciosamente à pasta.
No console o shim de stdio já cobre esses pedidos. Os cabeçalhos do perfil
vindos da imagem são BE, mas a expansão de animação ainda é LE; não mudar
o leitor u32 de todos os fluxos para resolver só os cabeçalhos do disco.

Os mutantes de teste precisam continuar compilando com -Werror. Depois de
aceitar a cauda B14, o teste de tamanho USA passou a depender também da
verificação de setores inteiros; o mutante que dispensa tamanho precisa
retirar ambas as verificações para alcançar a falha que pretende provar.
O ensaio esparso do leitor prova identidade, índices, stdio e recusas,
sem provar a conversão, a carga dos modelos ou um combate pela imagem.
O mutante que atrasava a carga do terceiro AFS USA também precisa atingir
o laço atual, que escolhe três volumes no BT3 ou quatro no B14. Ausência
do trecho mutado é falha do ensaio, nunca um mutante acusado.

A prova PPC do perfil encontrou ainda uma diferença de largura: o número
de trajes em comum3+40 ocupa um u32 convertido, mesmo que os valores
originais caibam num u16 LE. Na imagem BE ler as duas primeiras posições
como u16 retorna zero; usar a largura da receita. O teste agora exige a
contagem do disco original e recebe a tabela convertida só na PPC.

### A referência x86 da imagem B14 precisa conservar os reparos do PC

O cookie de stdio do ensaio esparso entregava comum3 na ordem do host.
Isso basta para o perfil isolado, mas uma imagem inteira convertida tem
números BE que a x86 original não consegue usar. Não voltar à pasta de
originais: ela também perde as poses separadas, a animação recomprimida e
o reparo de cenários que o PC já gravou na imagem.

`referencia_imagem_bt4.py` confere cada entrada contra a decisão do censo
e prepara só as larguras. `BT3_ISO_REFERENCIA` habilita a projeção LE no
adaptador headless, com SHA-256 antes/depois e vínculo ao rodapé. A PPC
e o console continuam lendo os bytes BE. O mapa não entra no pacote do
console e não substitui a comparação independente do banco. Formato e
limites em `formatos/referencia-bt4-headless.md`.

**Referência por troca de bytes não alcança o que a receita recomprime.**
Sintoma: o piloto pela imagem B14 caía na x86, em menu e duelo, com SIGSEGV em
`Dialog_Init` (`src/sys/dialog.c:248`) lendo `pzs4us1/00473.bin`. Causa: as
receitas de menu BT4 abrem o contêiner BPE, convertem o conteúdo para BE e
recomprimem no lugar, regravando também o tamanho comprimido; a referência V1
só desfazia números marcados e a x86 descomprimia conteúdo BE. Regra: o mapa V2
substitui pelo original da ISO as entradas das receitas que recomprimem
(`RECOMPRIME_BE`, lido das fontes) e o gerador exige resultado igual ao
original. Ao criar receita que recomprime, conferir a referência contra o
original, não só contra a imagem.

### O complemento de save do BT4 não nascia na PPC (F9, parte A, 11/11/2026)

O `native-bt4-custom.bin` (equipamento dos slots 97 a 249) só é gravado por `PortGame_SaveCustom`, e o
fechamento do cartão no caminho atômico (`PORT_MC_ATOMIC`, PPC e 360) voltava antes de chamá-la: a x86 criava o
arquivo e a PPC nunca. Nenhum teste enxergava, porque o complemento só é lido quando o painel de itens abre para uma
célula acima de 96 (o Broly SSJ3, personagem 209, é a célula 113: linha 16, coluna 1) e só é gravado no salvar
seguinte. O rename do CRT do 360 não substitui um arquivo existente, e o complemento é regravado a cada salvar:
a gravação agora usa a troca de nomes do cartão (`PortMc_GravaArquivo`, `_tmp` e `_new`, sem a exportação do .psu).
Regras que valem para provas de save do BT4:
- Pela imagem, o save do BT4 mora em `saves/bt4/card1` e o do BT3 em `saves/card1`. O passo `desbloqueia` do
  `roteiro.c` olha só `saves/card1/<dados>` ao decidir se o cartão está vazio, mesmo no perfil BT4: a sessão que
  cria o save leva o cartão do BT3 inventado sem o arquivo de dados.
- O ícone do save do BT4 na PPC tem o tamanho da seção B14 (26176 bytes) e na x86 os 0x9C9A bytes do BT3
  (`McFlow_SetupRequest`): é diferença do código, não do formato; comparar a PPC como começo da x86.
- Semente de complemento precisa ser um save possível: números de item de 1 a 60 e nível de 0 a 6. Com valores
  arbitrários (0x0102 nos u16) o painel cai em SIGSEGV nas duas builds, e o jogo não valida o complemento além do
  cabeçalho e do tamanho. Recusa de complemento ruim é `fail` (saída 2, "native disc: Invalid BT4 equipment save"):
  o arquivo ruim fica como está, para o usuário restaurar uma cópia.
- `ensaio_save_bt4.py` roda tudo (cria, continua, ausente, isolamento BT3/BT4, sete estragos e 28 mutantes).

### Complemento do BT4 corrompido no 360: a caixa e o dashboard (F9, parte A, 12/11/2026)

Decisão 40 (11/11, à noite): no 360 o `native-bt4-custom.bin` ruim não é mais `exit(2)` (tela vermelha e botão), é a caixa
de erro do sistema e a volta ao dashboard, como a recusa dos mods. Como ficou e o que custou entender:
- **A recusa dos mods acontece na `main`, antes do jogo; o complemento é lido no meio do menu, pela thread do jogo.** A
  caixa não pode abrir dali (a thread de desenho e a Guide). O gancho `Port_X360ComplementoBT4Corrompido`
  (`main360.cpp`, chamado por `PortGame_CustomSlot` sob `PORT_X360`/`PORT_TEST_X360`) só marca o motivo
  (`ISO_COMPLEMENTO_BT4`, em `iso360.h`) e sai por `Port_Sair(2)`, como a queda. A `main` desmonta threads e áudio como
  em toda saída, e com o D3D de volta chama a mesma `MostrarRecusa`; o OK vai direto ao dashboard. Se a caixa não abrir,
  vale o de sempre: tela parada e um botão.
- **Prova sem XDK: `teste_queda360.py` compila a `main360.cpp` de verdade** contra uma API de mentira (`teste_queda/`).
  Ganhou os casos `complemento` e `complemento-caixa-falhou` e cinco mutantes (sem caixa, gancho que volta, texto de outra
  recusa, caixa antes da desmontagem, sem o botão). Ele estava sem compilar desde que a `main` ganhou o
  `ImportaTela_Executar` (faltava o stub): **rode-o quando mexer na `main360.cpp`**, não só quando mexer na queda.
- `teste_complemento_bt4.py` prova o lado do jogo: o `plat_game.c` real com o complemento íntegro e ausente (nunca chegam
  ao gancho, save novo não é erro) e com oito defeitos (chegam), nas duas compilações (com a macro: gancho; sem: `exit(2)`
  do upstream). O que só o XDK confere: o `cl.exe` compilar o trecho novo da `main360.cpp` e a caixa de verdade no console.

### A busca da imagem pelo nome público também se prova nas builds sem janela (F9, parte A, 12/11/2026)

`BT3_ISO=caminho` pula a busca automática do `iso360.c`, então rodadas com `BT3_ISO` nunca provam que o leitor acha a
imagem pelo nome (`bt4-x360.idx`, `bt3-x360.iso`, `bt3-x360.iso.idx`, nesta ordem; com mais de uma boa na pasta vale a
primeira, o BT4 desde 12/11; a recusa mostrada sem nenhuma boa não depende da ordem, e o `BT3_ISO` é o que manda). O `iso_stdio.c` ganhou `BT3_ISO_BUSCA=1`: sem `BT3_ISO`, o leitor faz a
busca na pasta de `TESTE_GAME` (que faz de `game:\`). Quem usa: `ensaio_jogo_imagem_bt4.py ... --busca` (a imagem tem de
se chamar `bt4-x360.idx`) e `roteiros.sh` com `ISO=arquivo ISO_BUSCA=1` (a ISO vira `bt3-x360.iso` num link em
`$O/game-busca`); os dois exigem no log a linha `iso: game:\<nome>;` do nome certo, senão falham (log de rodada com
`BT3_ISO` explícito não conta como prova da busca).
Build sem janela x86 de 32 bits num clone novo: o `headless.py` para com "falta libstdc++ estática de 32 bits" quando o
gcc do sistema não traz o `32/libstdc++.a`; aponte `BT3_LIBSTDCXX32` para um (no WSL do projeto,
`~/bt4-tagteam-toolchain/usr/lib/gcc/x86_64-linux-gnu/13/32/libstdc++.a`). A cadeia `x86 && x86 --rastreio && ppc && ...`
para na primeira falta, e só a x86 normal sai refeita (os carimbos dos outros alvos ficam do commit antigo): conferir os
cinco `CARIMBO` contra o HEAD antes de rodar qualquer roteiro.

### Seção vazia no B14 que o código do BT3 ainda lê (pendência 40, 13/11/2026)

O Dragon History do BT4 caía no console ao abrir a seleção de saga: C0000005 em `Res_RelocateOffsets`, chamado por
`HistSel_Init`, lendo `39AB9868`. O conversor estava certo: na tela (pzs4us1/00460, seção 1) as seções 34..40 vêm
vazias, e o `hist_sagas` B14 exige isso porque o executável do BT4 lê a 33 para as oito sagas (DBZP 0x33D9E4,
`addu $3, $zero, $6`). O `HistSel_Init` do BT3 seguia lendo `33 + i`; a 34 aponta para o fim do conteúdo
descomprimido, e o que vem depois na memória era `0E0E0E0E`: `hdr + 0x0E0E0E0E * 4` dá o endereço do crash, e a x86
(PC) cai igual. Duas lições: a conta `endereço - base` do registro que faltou costuma mostrar o valor lido (aqui
`0x38383838 = 0x0E0E0E0E * 4`, um preenchimento, não um campo com a ordem de bytes trocada); e toda diferença do
executável B14 que o conversor aceita (seção vazia, índice fixo) precisa do mesmo ramo no código do jogo, senão o
conversor prova o formato e o jogo lê o que não existe. A correção vai sob `PORT_BIG_ENDIAN` (a x86 de referência não
muda), com o teste no host `teste_histsel_bt4.py`.

### Diagnóstico do desfoque (F8, 14)

- O texto inicial das etapas de escala e MSAA registra padrões históricos. Na 1.0.2, `area_init`, `msaa_init`,
  `fxaa_init` e `afiado_init` dão escala 1,4, MSAA 2, FXAA 0 e afiado 1. Fixe esses valores nos ambientes da rodada.
- Copiar `gen/data` de outra máquina pode trazer `.incbin` absoluto para `/home/<usuário do WSL>/...`. No clone de teste,
  ajuste somente a cópia gerada ao caminho dos assets locais antes de montar `vu1_micro.data.s`; os assets
  compartilhados continuam somente leitura. A primeira build do desfoque falhou justamente nesse arquivo.
- `BT3_SHOT_FINAL=1` acrescenta `filtro` depois do FXAA e `tela` depois da cópia, nos mesmos números do GS da
  captura normal. A segunda vê o filtro final, mas nenhuma captura interna vê o escalonador HDMI ou a TV.
- Ao desligar uma distorção, preserve também os sorteios dela: `StgHaze_Step` consome o gerador do jogo. Cortar
  `StgHaze_DrawAll` mudaria a luta, e a diferença deixaria de isolar o filtro. Corte só `StgHaze_Draw`, depois do
  UpdateClut e do Step. Clima (`EftWeather`) e distorção de calor (`StgHaze`) são candidatos separados.
- A cópia atual do PC exige API de PNG que a SDL 3.2.24 do WSL não possui. A compilação falha em `ui.cpp` e
  `mods_ui.cpp`; uma ligação que crie stubs desses leitores não é prova da build completa. Para diagnóstico
  dos alvos, uma cópia isolada pode desativar explicitamente só as cargas da interface, declarando esse limite.

- Na coleta de desfoque, não duplique `conv_tool --mapa` exigindo zero bruto depois de `roteiros.sh` passar.
  O critério aceita certas larguras somente após `roteiros.py larguras` conferir posições e leitores reais.
  Reutilize a pasta `dados` que o critério acabou de converter e aprovar, sem ampliar exceções.
- A âncora de `BT3_IMAGENS` não inclui `roteiro: arquivo:linha`: `Imagens_Evento` retira esse prefixo.
  Valide as âncoras contra `eventos_rastro`/`quadro_esperado` antes de gastar a rodada. No ensaio do desfoque,
  os GS 2969/3362/4590/4977/5357/5418 foram medidos; vblank e quadro do roteiro não são substitutos.
- Na 1.0.2, `tex2Dgrad` não implica mipmaps no 360: `tex_create` ignora levels, o cabeçalho XG tem um nível,
  `tex_upload` recusa level diferente de zero e o sampler desliga o filtro de mip. Investigue o bilinear
  do nível base e os efeitos do cenário antes de atribuir a maciez a K/L ou viés de LOD.
- Na coleta autorizada com três vagas, use `~/vez.sh` e não acrescente guarda global contra outro qemu:
  ela anula as outras vagas. Cada ciclo continua serial dentro da vaga, com dados e saídas próprios.

- Sem `BT3_LOG=1`, o filtro de diagnóstico do 360 ignora `BT3_SHOT*`. Incluir LOG em todo gerador
  de ambientes de captura e conferir a existência dos arquivos na primeira abertura. A primeira base
  do desfoque não gravou nada, impedindo uma diferença quantitativa contra o corte da distância.
- O GL do PC abre `port/build/shots/gpu_*.ppm` com fopen e pode terminar com código 0 sem gravar
  se a pasta não existir. Crie a pasta antes da coleta e exija o conjunto inteiro de PPM depois.
  Na rodada de 4310e558, as 48 capturas x86/PPC passaram, mas o PC terminou sem nenhuma imagem.
- O `Sharp stage blur` do PC só protege os passes fora das cadeias marcadas. As correções recentes
  de distância recuperam força perdida ao aumentar a resolução e podem borrar mais. Não prometer
  maior nitidez só por portar esse conjunto, nem usar números GS iguais como prova de pose/câmera iguais.
- No 360, `gsScale` fica em 1 mesmo quando a resolução física é 1,4. A redução nativa precisa viajar
  como estado de cada desenho e ser aplicada na reprodução D3D. Não mudar a página inteira por quadro:
  a página 0x150 também recebe sombras, calor e lente fora das cadeias. Resolver e marcar sujo em pixels físicos.
- Na build sem janela com backend falso, `--vu1` só vale na x86. A PPC já usa a otimização pelo
  `PORT_BIG_ENDIAN`, e seus executáveis de diagnóstico são `ppcbg`, contra `x86bgv` na x86.
  Compile todas as variantes antes do critério longo: a coleta de f2a1a7c5 passou no oficial e só
  depois parou ao passar a opção incompatível para a PPC.
- O PC atual usa `save_quick=1` por padrão. Reproduzir nele a gravação de um boot da 1.0.2 com cartão
  vazio sem fixar `save_quick=0` abre outras telas: no ensaio, História substituiu Duelo.
  Esse ajuste vem de `Port_Setting`, portanto use um `BT3_SETTINGS` exclusivo com `save_quick=0`.
  Além de presença e tamanho dos PPM, registre modo e sequência da luta em cada captura e recuse
  cenas incompatíveis antes de multiplicar as variantes. Isso ainda não prova pose, câmera ou HUD iguais.
- Ao separar as opções de uma cadeia na cópia do PC, não condicione seus marcadores
  à opção de resolução nativa: Sharp também consulta a presença da cadeia. A coleta
  de fcf9986a deu c02 idêntica à base por retirar esses marcadores. Preserve-os sempre,
  distinga brilho/distância e condicione somente `lowres_now`; teste as combinações
  Sharp ligado com ambos os alvos nativos desligados antes de rodar a referência.
- Sequência, GS e vblank iguais não garantem a mesma câmera na apresentação entre
  versões: no desfoque, GS 4590/vblank 5142 tinha close de Kuririn no PC e câmera atrás
  de Goku na x86. Inspecione as imagens e recuse esse par, mesmo após o preflight passar.
  Meça variantes contra a própria base, mantendo recortes e resolução iguais.

- Ao portar os marcadores para uma referência PC mais nova, confira o despacho
  inteiro de `GsGpu_Native`, inclusive os retornos anteriores. No ensaio de Sharp,
  `0x22/0x23` colidiram com as âncoras dos menus 16:9 (`0x22..0x2C`): o teste do
  bloco isolado passou sem executar a cadeia de distância. A cópia descartável
  usa `0x80/0x81`; o frontend antigo do 360 não tem essa colisão. Testar a função
  real inteira, com o caso antigo visto falhando, e repetir também distância
  nativa/média e conjunto completo; não aceitar a mudança do controle sem causa.

- Na integração da decisão 42, os padrões aprovados no console são exclusivos de
  `PORT_X360`. O diagnóstico `BT3_TESTE_DESFOQUE=1` abre também a chamada da força
  em `StgFog_BuildClut`, mas mantém 100% e os tratamentos desligados por padrão.
  Repetir a build e as capturas dessa variante, além da build plana: só a igualdade
  da `.text` plana não exercita a chamada nova. O mipmap gerado após essa decisão
  não existia na 1.0.2 analisada nos itens anteriores.


### A VU0 nativa do 360 (F8, item 17, 04/11/2026)

- **O diretório de fontes gerados precisa ser local e gravável.** Na certificação de
  `vu0-registradores`, o link de todo `port/build/gen` para `/srv/bt3/dados/port_build/gen`
  deixou passar os testes isolados, mas a reconstrução da base x86 parou com `PermissionError`
  em `gen/src/src/sys/gfx_ot.c`: `portsrc.prepare` reescreve as cópias dos fontes.
  Substituir somente o link da worktree por um diretório local, com `src/` gravável;
  `gs/` pode continuar como link de leitura para os dados compartilhados.
  Não mudar permissões nem escrever no destino compartilhado. Preparar todos os fontes
  antes da rodada longa confirma essa condição sem iniciar o emulador.

- **Os dados gerados também dependem do caminho da worktree.** A segunda rodada de
  `vu0-registradores` chegou à base x86, mas o `vu1_micro.data.s` compartilhado continha
  `.incbin "/home/<usuário do WSL>/bt3xbx/assets/..."`, inacessível ao usuário da tarefa. Como no Deck
  (seção 1.2b), substituir somente o link `port/build/gen/data` por diretório local e rodar
  `python3 port/tools/gen_data.py --asm "$PWD/asm"`. Os 72 arquivos regenerados ficaram
  idênticos aos compartilhados, salvo esse caminho absoluto. O gerador montou os 72 objetos;
  essa preparação deve preceder os testes longos. Não editar os insumos compartilhados nem
  criar atalhos para a pasta privada de outro usuário.

- **O recuo IEEE também precisa de prova de bits.** Acrescentar um ramo rápido ao corpo de `Vec4_Scale` mudou
  a alocação de registradores do GCC x86 e a escolha de payload quando dois NaNs diferentes eram multiplicados
  (caso 223680: `ffc57bb7` contra `ffd568fb`). Copiar os operandos antes do ramo não resolveu. Conservar o corpo
  anterior inteiro em uma função `noinline` separada resolveu nos 2 milhões de casos dos modelos inteiro e 360.
  Não normalizar NaNs no comparador para esconder a diferença. A escolha no XDK ainda exige a conferência dele.
- **Ligar hardware na PPC não pode trocar a ABI do jogo.** A build sem janela chama a VU0 com a ABI soft-float;
  recompilar o arquivo inteiro com hardware muda a passagem dos argumentos float. O teste
  `BT3_TESTE_VU0_NATIVO=1` mantém os chamadores soft-float e usa núcleos de hardware com ponteiros/inteiros.
  Só dentro desses núcleos muda e restaura o arredondamento. No 360 a thread já trunca e essa troca não entra.
- **Mutante de denormal precisa conferir a desistência.** O header atual do 360 também usa a FPU: aceitar denormal
  por engano pode produzir os mesmos bits nele e passar um comparador só de resultados. O teste da VU0 compara
  também o retorno da guarda e exige saída intacta na recusa, além do oráculo inteiro.
- **A contagem GCC não substitui a desmontagem do cl.** O GCC já elimina muitas conversões de bits do original,
  e a guarda pode aumentar o código estático. Separar invólucros, recuos e núcleos chamados, declarar se os laços
  foram expandidos e não somar tudo como se fosse o caminho aceito. A medida do Xenon continua no console.

- **O fonte preparado não conserva `noinline` GCC.** O `c89.py` remove `__attribute__`; para os recuos da
  VU0, os pares `#pragma auto_inline(off/on)` preservados no `.c` preparado impedem que o cl os reintegre.
  Os núcleos compilados diretamente usam `__declspec(noinline)`. Headers de fontes diretos também precisam
  do `__inline` e dos tipos locais, pois a CRT do XDK não tem `stdint.h`; não confundir com o shim do c89.

- **Commit só de documentação também invalida os logs da F5.** Depois do aceite da VU0 em `2bcd1c05`,
  as três builds de `936b632b` tiveram objetos sem depuração e `.text` iguais, exceto o carimbo de teste.
  Mesmo assim `REUSA=1` falhou em `roteiros.py f5` e `passos.py`: os logs guardavam `2bcd1c05`, mas
  o HEAD era `936b632b`. A igualdade de objetos não substitui a regra de origem dos logs. Congelar os
  registros no Git antes da rodada oficial; reconstruir e executar o roteiro completo no commit final.
  Depois do aceite, pôr o resultado final no relatório externo, sem criar outro commit documental
  que obrigue uma terceira execução. Nunca reescrever o carimbo dos logs para fazê-los passar.

- **A fronteira sem inlining pode conservar exatamente o custo que se quer tirar.** Na revisão XDK da
  VU0 de `82ca99f7`, separar produtos e somas evitava fusão, mas forçava 16 produtos na pilha e a
  releitura imediata deles. A revisão `vu0-registradores` reúne as contas com `fp_contract(off)` e
  `/fp:precise`, publica escalares diretamente e verifica as quatro famílias fundidas no PE após o
  link. A cobertura inclui todos os símbolos dos objetos receptores do inlining; não usar LTCG.
- **Um mutante de arredondamento não pode contaminar o oráculo de hardware.** Mudar a FPU para
  `FE_TONEAREST` sem restaurar fez o controle de 10 mil casos sobreviver no modelo 360: o oráculo
  passou a calcular com o mesmo erro. O mutante agora muda o modo só dentro de um produto isolado,
  conserva o arredondamento em float e restaura o modo antes de devolver. A recusa do controle
  continua obrigatória nos dois modelos e nas duas arquiteturas.
- **Contar só `stfs` e `lfs` esconde os laços PPC.** O auxiliar antigo da matriz usa `stfsu`, `lfsu`
  e `lfsx`. O contador da VU0 agora mostra também as formas indexadas e com atualização; separar
  contagem estática de operações executadas e distinguir stores no destino de temporários na pilha.

### A VU0 em blocos na thread do jogo (BT3_VU0_BLOCOS, 14/11/2026)

- **No 360 a guarda de faixa da VU0 nativa não muda bits.** O código vetorial do 360 soma e multiplica pela FPU
  também fora da faixa (`port/x360/src/hw/softfloat_ps2_inl.h`): o Vn_Op4 e o Sf_*Bits fazem as mesmas `fmuls`/`fadds`
  em truncamento. Um mutante que alarga a faixa só é visto no modelo inteiro; o teste de bits roda os dois modelos e
  diz onde cada mutante se aplica (`teste_vu0_blocos.py`, função `aplica`).
- **O custo da VU0 emulada era de passagem, não de conta.** No Tag Team de 4 jogadores, Mtx_Mul custava 6,2 ms por
  quadro lento para 16 instruções de 4 componentes: cada uma passava por op_*, Vn_Bc4 (que grava o escalar na pilha e
  o relê), Vn_Op4, setFlags e put, com o resultado indo e voltando pela memória. Juntar as 4n instruções de uma rotina
  de matriz numa chamada (Vn_Bloco) mantém as mesmas contas e tira a passagem; o ACC intermediário não precisa da
  guarda, porque com as entradas na faixa nenhum resultado parcial sai de normal ou zero.
- **As flags da VU0 só são lidas em quatro janelas** (seam_c e os três IVec4_InGsRange, mais o cfc2 do interpretador
  da conferência do seam), cada uma limpa com ctc2 e só com vsub antes da leitura; o vu0_b.c não guarda flags. Fora
  delas o status pode ficar velho: o teste da chave compara o estado sem o status e cobra o retorno das leituras,
  com vários passos sobre o mesmo estado para uma flag velha não vazar.
- **O amostrador não dá a pilha inteira:** `pilha` no despejo é o inclusivo por função e `par` só o chamador imediato.
  Para atribuir o Vn_Op4 às rotinas usar o inclusivo de cada rotina (Mtx_Mul, Mtx_RotateZ, Vu0Cur_MulMtx), não a
  soma dos pares.
- **Juntar contas de funções da VU0 sem estado (BT3_VU0_DIRETO) pede a guarda do expoente 255, e o host não a vê.**
  Com infinito ou NaN na entrada, o NaN que sai depende da ordem dos operandos, que o cl escolhe em cada função; sem
  eles, as contas do IEEE em truncamento têm um resultado só. No x86 o mutante sem a guarda passa: ela é dita no teste
  (`teste_vu0_direto.py`) e quem a cobra é a conferência no console. O GetNodeFade do teste sai do próprio `eft_n.c`
  (os dois ramos do `#ifdef PORT_X360`), para o laço reescrito ser o mesmo que vai para a build.
- **`teste_vu0_nativo.py` em x86 no modelo 360 já falha na base b66791e2** (Vu0_SinCos, caso 258, sinal de um NaN:
  `ffc00001` contra `7fc00001`, comparando com 9c69c4ba). Não é desta frente; o teste dos blocos compara com b66791e2.

### As chamas da aura sem a VU0 emulada (BT3_VU0_DIRETO2, 14/11/2026)

- **No 360 cada conta de vu0_b.c passa pela memória.** O `f_add`/`f_mul` de lá é a mesma `fadds`/`fmuls` da FPU, mas o
  resultado vai para os bits e volta (`f_bits`/`f_from`, `Sf_AddBits`): no `dot3` do `pc_vu0_b.obj` são uns dez pares
  `stfs`/`lwz` e `stw`/`lfs`, cada um um load-hit-store (uns 40 ns, decisão 5). O núcleo direto (`vu0_nativo.c`) faz as
  mesmas contas, na mesma ordem, nos registradores; onde vu0_b.c olha os bits de um resultado (on_screen, o zero da
  divisão, o expoente da raiz) a comparação de float diz o mesmo para todo número finito.
- **O sqrtf do jogo no 360 arredonda ao mais próximo, não trunca.** O `ef_sqrt.c` da newlib decide o arredondamento
  por `z = one - tiny` em tempo de execução, mas o cl calcula a conta na compilação (ao mais próximo): o
  `nl_ef_sqrt.obj` não tem a subtração e faz `q += q & 1`. Um teste que compila a referência com `-frounding-math`
  daria truncamento e aprovaria a raiz errada; o `teste_vu0_direto2.py` compila sem e confere que ela arredonda ao mais
  próximo. A raiz da VU0 (`RefVu0_SqrtBits`) é outra, truncada. Desmontar o `.obj` do cl não precisa do wine: o COFF
  tem as seções e os símbolos, e as instruções de float se decodificam pelo opcode 59/63.
- **Raiz ao mais próximo com a FPU em truncamento, sem trocar o modo** (2,4 us por troca): a raiz em double, truncada
  para float (`r`), o float seguinte (`r + r 2^-23` em double, truncado), e a escolha pelo meio `m`: `x > m m`, com `m`
  e `m m` exatos em double e a raiz nunca caindo no meio. Conferido em todas as mantissas de 14 expoentes.
- **A guarda do expoente 255 também aparece no host** em parte das contas: a raiz inteira trata infinito como número
  (o Normalize com a guarda tirada sai NaN onde o de antes dá infinito), o f_toi e o on_screen leem o sinal do NaN, e
  numa subtração com NaN nos dois lados o x86 escolhe pela ordem dos operandos (`ffc00002` contra `7fc00002`).
- **Quem chama o quê nos quadros lentos do Tag Team** (só o chamador imediato vem no despejo): o
  `Mtx_MakeNormalLight` (2,2 ms, com o `b_Vec3_Normalize` e o `Vn_Bc4` emulados dentro) vem do desenho dos modelos
  (`gfxm_d_c.c`, `ObjDraw_DrawParts`), não das chamas; o `ClipPlane_DistArray` vem do `EftMesh_DrawNowTriClip` e do
  `EftGfx_DrawPolyScaledZ`. Das chamas são o `Vu0Cur_ProjectPoint` (com o `f_toi`), as raízes do `GetNodeFade`, o
  `Vec3_Normalize` do `EftAura_BuildFlameMtx` e parte do `Mtx_MulVec4`, do `Vec4_Scale` e do `RefVu0_SqrtBits`/`DivBits`.

### A luz dos modelos lembrada (BT3_VU0_LUZ, 14/11/2026)

- **Estado da VU0 que sobra não impede tirar a emulação quando a rotina é função pura do que lê.** O
  `Mtx_MakeNormalLight` (2,2 ms nos quadros lentos do Tag Team, 0,55 nos normais) é chamado uma vez por parte no
  `ObjDraw_DrawParts`, sempre com a luz da vista e o vetor zero duas vezes. Lido instrução por instrução, o que ele deixa
  (m, vf4, vf5, vf6, ACC.x, Q, as flags e $t0..$t7) depende só de l0, l1, l2, vf0, vf3, dos bits 64..127 do $t0 (que o
  mfc1 preserva e o qmtc2 leva ao vf5.w) e das flags de antes (cada instrução faz `s = (s & 0xFC0) | c | c << 6`; o fim é
  `(s & 0xFC0) | OU(c) << 6 | último c`). Em vez de refazer as contas, a chave lembra o registro pelas entradas e o
  reescreve inteiro; quem lê os registradores depois vê o mesmo.
- **O ACC.yzw só decide a recusa do Vn_Bc4, e no 360 a recusa não muda bits** (o `Sf_*Bits` de `port/x360/src/hw` é a
  mesma `fadds`/`fmuls`). Por isso ele fica fora da chave da tabela. No modelo inteiro a recusa muda bits: a chave só vale
  com o número do 360, e o teste roda só nele.
- **Mutante de chave da tabela só aparece com entradas quase iguais.** Tirar uma palavra da chave passou no teste
  enquanto as luzes sorteadas mudavam inteiras; o teste agora troca às vezes um componente só. Tirar o vf3.w é equivalente
  (as instruções só usam o vf3.x), e não restaurar na gravação um registrador que a aplicação reescreve inteiro também.
- **A gravação roda as instruções com as flags forçadas a partir de zero** (`sFlagsLive = 1`, status 0) e devolve os
  registradores: o registro serve a qualquer chamada depois, com ou sem as flags vivas.
- **Nada de `git stash` no worktree com um teste em segundo plano lendo a árvore**: o teste lê os fontes ao montar e pode
  compilar a versão errada; perdeu uma rodada do teste da BT3_VU0_DIRETO2.

### Relendo a coleta da VU0 (05/11/2026)

- Um mapa preservado ao lado de duas coletas pode corresponder só a uma delas.
  Nas entradas de `vu0-amostra`, o mapa de `0757ec25` confere para `coleta2` e
  recusa `coleta` de `6b09afe1`. Não corrigir âncoras por deslocamento presumido.
- Despejos cumulativos limitados ao topo não dão uma subtração exata por função.
  Usar a união das entradas dos dois despejos, registrar o que ficou omitido e
  não transformar soma de tempo próprio das funções alteradas em ganho garantido.
- O amostrador antigo verifica a presença de `BT3_AMOSTRA`: valor `0` vira 100 us.
  Remover a chave com `-BT3_AMOSTRA` para medir sem coleta. O boot do `f5_duelo`
  também exige `BT3_DESBLOQUEIO=1`, mesmo usando as demais opções padrão do console.
- Instrumentar só tipos escalares perde `mtx_apply`, que devolve `RefVec4f`.
  O contador de teste precisa cobrir retorno de estrutura e funções inline;
  conferir motivos pelo retorno efetivo e não apenas prever a guarda na entrada.
- Testar isoladamente `float360.c` exige descartar seções não usadas ou ligar
  também `Port_atan2f`. `teste_vu0_chave.py` usa `--gc-sections`, mantendo o gancho
  real da matriz e sem substituir o código testado por uma reimplementação.

- A PPC com contadores também precisa da build x86 normal antes dela. A primeira
  rodada de `vu0-amostra` ligou x86vc e ppcvc, mas parou ao gerar o mapa das
  tabelas: `elftipos.py` procura `port/build/x86/obj/*.i`, não os de x86vc.
  `vu0_contar.sh` agora constrói primeiro a x86 sem as duas opções de teste,
  depois x86vc e ppcvc. Os logs das builds também passam pelo log geral com
  `tee`, para que a falha não deixe `contar.log` vazio. Nenhuma luta foi
  executada na tentativa que revelou essa dependência.

- Comparar todos os contadores x86/PPC por igualdade recusou a rodada `previa2`
  só depois das quatro lutas. Os auxiliares escalares têm chamadas dependentes
  do compilador/ABI, e os motivos de recuo excepcional também diferem. Exigir
  as chamadas comuns por passo, as fronteiras e a passagem da matriz pelo gancho;
  conservar todas as diferenças no JSON, sem substituir a prova de memória.
  O hash bruto de todas as globais também difere entre as duas posições;
  comparar vblank e resumo da luta, e exigir o normalizador de memória oficial.
  Separar as janelas do rastro: o Duelo tem 684 passos antes da pausa e 2.334
  depois; usar 3.018 como denominador da segunda janela mistura as medições.
- `~/vez.sh` dá prioridade ao arquivo `~/vagas` sobre `BT3_VAGAS`. Se a tarefa
  limita a três e o arquivo permite quatro, só definir a variável não basta.
  Sem alterar o escalonador compartilhado, o lançador próprio deve recusar uma
  vaga superior a três antes de executar qualquer build/emulador e tentar de novo
  como serviço. Nunca acumular lançadores em segundo plano.

### Integração da 1.1.0: política de falha e limites da base

- A quarta rodada passou pelos quatro roteiros e parou no despacho de
  `release110_confere.py imagens`: a função ainda se chamava `arquivos`.
  Os negativos chamavam a função diretamente e não enxergavam esse erro.
  Positivos e negativos de imagens, estado e referência dividida passam agora
  pela linha de comando usada no serviço. Exigir código 1 com `FALHA:` nas
  entradas estragadas; um traceback de despacho não prova que o comparador
  examinou os dados. Ensaiar também os passos posteriores antes de repetir
  os roteiros, sem reaproveitar seus carimbos na rodada do novo commit.
- As imagens oficiais da blur-analise em decisao42-final foram capturadas em
  4:3, enquanto seu diagnóstico usa BT3_WIDE=1. Na integração em 16:9, cinco
  imagens do combate diferiram, com as mesmas âncoras e ações. Repetir a captura
  da x86 com BT3_WIDE=0 reproduziu integralmente as 13 imagens aprovadas, sem
  mudar fontes ou referências. Manter a regressão principal em 16:9 e comparar
  capturas adicionais em 4:3 com aquela base. O diagnóstico precisa de BT3_GS=1,
  BT3_GS_FROM=1000000000 e janela 8 como a referência, além de BT3_WIDE=1;
  BT3_GS=none no lançador não exercita a imagem pelo rasterizador.
- A terceira rodada passou por memória, som e 16 imagens da tela dividida, mas
  recusou a referência de telas copiada de gravacao-atalhos: ela tinha sido feita
  sem BT3_DOIS=1. A base aprovada 07bdf95b, reconstruída com os mesmos dados e
  executada com a opção ligada, reproduziu as 193 linhas da integração. As 77
  antigas continuam idênticas, na mesma ordem e com os mesmos vblanks; só entram
  106 observações de pares e 10 de seletores. Antes de gastar outra rodada, gerar
  a referência privada dessa base, nunca da candidata, e conferir a ampliação
  com release110_confere.py referencia-dividido. Os negativos recusam vblank
  alterado, evento ausente ou extra e falta de cada classe de observação.
  O roteiro oficial continua comparando as 193 linhas integralmente; não filtrar
  observadores para obter aprovação nem regravar a referência compartilhada.
- A segunda rodada parou em História: o mapa acusou 00460 s2, 0xA95E2, como
  leitura de quatro bytes sobre byte. Era FlashDraw_PutSprite lendo um FlashQuad
  local na pilha. O anel do rastreio adiava o uso e consultava a origem só ao
  retirar a leitura; nesse intervalo outra função já reutilizara o endereço.
  O diagnóstico mostrou origem 0xC82F0 de outro conteúdo no instante da leitura
  e 00460 s2 na retirada. Guardar a origem junto da leitura corrige a atribuição
  na retirada, reescrita e descarga final. Não alargar a exceção de deslocamentos
  ímpares nem trocar bytes do arquivo para acomodar esse falso positivo.
  teste_rastreio_origem.py simula a reutilização com dados sintéticos e recusa
  nas três saídas uma cópia que volta a consultar a origem tardia.
- Preparar todos os fontes com c89.py não prova que o C gerado compila. A primeira
  rodada parou no confere_limites_xdk: btl_act_h_b.c e hud_d_b.c declaravam memset
  com tamanho s32, incompatível com unsigned int do prelúdio e da CRT do XDK.
  Nas duas declarações, PORT_X360 usa o protótipo da CRT; o #else conserva o
  original. Conferir a pasta inteira com o verificador, além de preparar os fontes,
  antes de armar os roteiros. Não ignorar o conflito nem retirar o protótipo do prelúdio.
- (Na integração com o BT4, 12/11, a base passa a ter o campo do Tag Team: GsDraw tem 132 bytes e o negativo do
  layout troca 132 por 128; os negativos de inicializador C89 valem para `Vtx` e para `WallPt`.)
- GsDraw desta base tem 128 bytes. Os 132 do Tag Team incluem um campo que não
  entra nesta release. Ao trazer confere_limites_xdk.py, adaptar também os negativos
  ao tipo Vtx que existe nesta base; não aceitar uma falha por tipo desconhecido
  como prova de inicializador C89 recusado.
- (Na integração com o BT4, 12/11, volta o Port_pow, a conta em double da lista de replays que o upstream trouxe na
  v0.1.37: o confere_limites_xdk.py exige as três, Port_sinf, Port_powf e Port_pow, com provedor no 360.)
- A base usa Port_powf pela newlib e pow duplo pela CRT no 360, sem Port_pow.
  O negativo desta integração retira Port_FastMtxApply e depois Vn_MtxApply;
  a conferência combina float360 e o núcleo nativo, nunca plat_libm como provedor.
- Os ensaios da main precisam das APIs do amostrador, Vn_Configurar e ImportaTela_Executar
  mesmo com esses recursos desarmados. Adaptadores de fases anteriores estavam
  incompletos depois dos merges e não ligavam; esses stubs simulam apenas a plataforma.
- BT3_LOG é uma chave de execução, não identifica build de teste. Usar só ela para
  escolher vermelho permite cor ao público que ligou um log. BT3_TESTE_FALHAS é uma
  opção de compilação, pública em 0. teste_falha_publica.py executa a main real nas
  duas variantes, exige caixa com Present na pública e vermelho na de teste,
  e recusa cópias sem cor, sem aviso, sem motivo e sem apresentação.
- Não confundir GsGpu_Init recusado com CreateDevice recusado. No primeiro ainda
  existe o dispositivo da main para apresentar o aviso. No segundo não há como
  tornar visível uma caixa do sistema; sair diretamente evita o laço sem Present.

### Integrar o dev no branch do BT4 (bt4-integracao, 12/11/2026)

- Duas frentes que corrigem o mesmo defeito em separado (a origem da leitura no anel do rastreio; a saída por falha
  de vídeo) dão conflito de código e, pior, **negativos que quebram sem conflito**: os mutantes de um verificador são
  trocas de texto do código de um lado só. O `teste_rastreio_origem.py` do dev trocava `sAnel[i].original`, que não
  existe na versão do BT4; ele passava a recusar o mutante por "nada mudou" (`assert s != fonte`), não por achar o erro.
  Ao escolher um lado, rode os testes dos dois e reescreva os mutantes sobre o código que ficou.
- Escolher o lado inteiro de uma função nem sempre vale: o `StgBlur_DrawAll` ficou com o gancho do diagnóstico do
  desfoque (dev) **antes** do ramo do Tag Team (BT4), para o diagnóstico valer também nas vistas do Tag Team.
- A máscara de `fx_off` mudou de lado a lado (63 no PC com o borrão de movimento do upstream; 255 nas builds
  big-endian com os bits de desfoque do dev). Os dois usam o bit 32 para o borrão de movimento; o dev o liga ao
  `Port_DesfoqueOff(1)`, o upstream a `Port_FxOff(32)`, e os dois ficam em `gfxm_a.c`, sem se atrapalhar.
- `c89.py` escreve a saída com `relative_to(ROOT)`: a pasta de saída tem de ficar dentro do repositório
  (`port/build/c89`), senão o preparo termina e dá `ValueError` só no resumo.
- A build `x86` num clone novo pede `BT3_LIBSTDCXX32` (ver acima); a `ppc` lê o `CARIMBO` da x86, então a cadeia
  x86, x86r, ppc, x86a, ppca tem de rodar nessa ordem.
- Achado sem conflito, só rodando o `teste_limites_xdk.py` sobre a fusão: o `confere_limites_xdk.py matematica` do dev
  tratava todo `Port_Fast*` como da VU0 e acusava "sem provedor: Port_FastFileQueue", que é do `tagteam_trace.c` (BT4) e
  já está nos objetos. O verificador agora cobra só `Vn_*` e `Port_FastAdd/Mul/MtxApply`, o que o `float360.c` e o núcleo
  nativo prometem. Prefixo de nome não é contrato: ao somar frentes, liste os símbolos.

### Câmera meio convertida: o array declarado de um canal invade o do vizinho (F9, pendência 33, 12/11/2026)

A técnica 4 do Broly SSJ3 (personagem 209) na arena 01568 caía no console em `ColNode_TestBox` (leitura de
`6B91BA08`, `r3 = r30 = r31 = 00000001_6B91B9FC`). A causa **não estava na árvore de colisão** (conferida nó a nó: 138
malhas, 243004 palavras, todas trocadas; `teste_colisao_arvore_b14.py`), e sim na câmera da técnica, `pzs4us2/02209`:

- `Conv_Camera` pulava o array de chaves de um canal quando o **primeiro byte já estava marcado**. Os canais declaram 158
  chaves, mas têm de 114 a 158 reais, e o array de cada um começa depois das chaves reais do anterior: o declarado do
  canal 1 invade as duas primeiras chaves do canal 2, e o canal 2 inteiro (a posição z da câmera) ficava em
  little-endian, assim como o canal 4. Na PPC a câmera ia para z = -4.6e19 a partir do tempo 4.0, **na x86 nunca**.
  O mesmo defeito estava numa entrada que a receita **normal** dava como convertida, a 02149 (143 chaves).
- Com a câmera longe de tudo, `BtlStage_FindZoneNear` não acha zona (`BtlStage_FindZone` dá -1) e devolve **a zona 0**.
  Na 01568 as zonas 0, 7, 55, 56 e 63 têm malha no deslocamento 0, que o `BtlStage_Relocate` aponta para o cabeçalho
  do próprio cenário: `ColMesh_WalkBox` lê `nodeCount = 0x12` e `nodeOfs = -1` (o `unkC` do cabeçalho) e calcula a raiz
  como `base - 4`. A hipótese para o console (não observada, a base do arquivo no console não foi medida): a conta em
  64 bits sem sinal, `0x6B91BA00 + 0xFFFFFFFC = 0x1_6B91B9FC`, que é o `r3` do crash, com a base alinhada a 0x80 (com
  GCC de 32 bits o mesmo cálculo dá `base - 4` e nada cai, por isso o qemu-ppc nunca reproduziu a queda). Provado está o
  caminho até a zona 0: 271 vezes com a imagem antiga e nenhuma com a nova; a queda em si não foi reproduzida. O jogo original nunca consulta a zona 0 nessa câmera,
  porque a câmera nunca sai das zonas: o dado errado é que fazia isso.

Aprendizados que custaram rodada:

- **Um array declarado não é um array próprio.** Contagem declarada é máximo; arrays de canais vizinhos podem se
  sobrepor. Converta **palavra a palavra, ainda livre** (`camera_chaves`), nunca "o array inteiro se o primeiro byte está
  livre". O mesmo vale para qualquer lista de registros que o leitor percorre só até um terminador.
- **O verificador por marcas não vê esse erro**: `conferir_marcas` olha só se cada byte saiu trocado conforme a marca que
  o conversor pôs, e as marcas descreviam o mesmo erro. `teste_camera_chaves_b14.py` ignora as marcas: acha a assinatura
  `CMAn` nos bytes originais, segue os canais e exige que toda chave **alcançável** (tempo crescente até o tempo final)
  tenha as oito palavras invertidas na saída. Visto falhando com o mutante (o comportamento antigo): acha 284 chaves na
  02209 e 143 na 02149, e só nelas, das 919 entradas com câmera do disco (142056 chaves). Uma assinatura `CMAn` solta
  (a 02059, na sobra do bloco da segunda câmera, fora das tabelas do pacote) fica toda em bytes por desenho da receita e
  o verificador a reporta à parte.
- **Mudou a receita, regere a referência da x86.** A x86 com `BT3_ISO_REFERENCIA` confere o SHA de cada entrada
  convertida da imagem contra a referência; com a imagem nova e a referência velha ela recusa a 02209 (`SHA BE da
  entrada`, `rc 2`) e a rodada parece quebrada. Ordem: `imagem_bt4.py --teste`, depois `referencia_imagem_bt4.py`.
- **Prova da câmera sem depuração no jogo:** o passo `rastreia camera` do roteiro (`headless/roteiro.c`) põe no rastro, por
  quadro, o tempo e a pose da `DemoCam` **em bits** (o `printf` de float da PPC soft-float sai embaralhado). A x86 e a PPC
  têm de dar as mesmas 704 linhas; com a imagem antiga 271 linhas diferem (a partir de z = `e01f3543`). Para ver o
  caminho até a zona 0 foi preciso um `fprintf` temporário em `BtlStage_FindZoneNear` (não commitado).
- **`roda.sh` com `set -u` e variável opcional** (`EXTRA`): `${EXTRA:-}`, senão a rodada morre no começo e a espera da
  vaga do emulador vai junto.
- **Sparking! na luta de teste** pede ki cheio **e** estoque de Blast (condição `blast 0 100000`), depois a carga até o
  poder máximo (condição `poder 0 30000`); a ação 0x36 é animação, não ação do lutador. O COM mata o lutador durante a
  carga: use 1P contra 2P com o lado 2 parado.
- **Não resolvido, decisão do Lucas:** uma guarda no jogo (`#ifdef PORT_BIG_ENDIAN`: malha de zona com deslocamento 0 é
  malha vazia) tiraria a queda de qualquer câmera que saia das zonas, mas o PS2 lê o cabeçalho como malha; a correção
  feita é só a dos dados.
- As texturas do estágio se revezam nos destinos da VRAM. Comparar só o último
  conteúdo de cada destino perde a repetição. Sem threads, os roteiros Duelo e
  dividido repetiram respectivamente 99,88% e 99,79% dos bytes da mesma origem.
  A reprodução exata está em `gravacao-origem.md`.
- Reproduzir também as chaves de ambiente. Ligar a thread de gravação copia os
  REF pequenos para `sCopia`; o ponteiro recebido pelo IMAGE passa a ser uma vaga
  reutilizada, com conteúdo mutável. A primeira reprodução com threads somou
  46,55 MB mudados no Duelo, contra 1,38 MB sem threads. Isso não refuta a origem
  dos arquivos, mas impede admitir a área de cópia como arquivo imutável.
- Registrar tudo em `Res_RelocateOffsets` não torna tudo imutável: `BtlObjMdl`
  reescreve os alfas de `e->clut` em `gfxm_e_b.c`. Paleta de arquivo requer prova
  própria, além de excluir os pacotes montados pela CPU em `GfxClut_InitPacket`.
- No cadastro conservador de origens, memorizar também a ausência de registro.
  Caso contrário, o mesmo envio desconhecido varre milhares de faixas por
  quadro. A revisão do cadastro invalida essa memória negativa; ponteiro e
  conteúdo iguais em uma vida útil anterior não autorizam reuso depois de carga.
- A prova de VRAM adiada força materialização dos 4 MB antes de cada assinatura.
  Contadores dessa prova não medem o tráfego obrigatório do produto. Fazer um
  censo separado sem hash de VRAM nem reconferência de bytes da origem, e comparar
  suas listas com as da prova pesada. Guardar ambos os denominadores por janela.
- `c89.py --grupo` filtra o prefixo real do grupo, não cria um nome de saída.
  Pedir `--grupo jogo_` preparou zero fontes e saiu com 0. Para uma lista mista
  de fontes do jogo e `port/src`, omitir `--grupo` e conferir a quantidade de
  arquivos gerados, além do código de saída. Nenhuma prova de C89 pode aceitar
  apenas "0 falhas" sem fontes preparadas.
- O resumo do backend falso precisa ser registrado na inicialização do backend,
  não no primeiro `GsVu1_Call` ou `GsVu1_Unpack`. Opções terminou normalmente
  com 5.330 quadros e nenhuma chamada à VU1, deixando ambos os logs sem resumo.
  A rodada oficial parou corretamente nessa ausência. Registrar uma única vez
  no `fake_init` também conserva a ordem com a parada das threads; não dispensar
  o resumo no conferidor. As cópias sem resumo e com resumo repetido também
  precisam ser recusadas pelos negativos.
- As contas do GS e a medida de `passos.c` existem mesmo sem `rastreia luta`.
  História terminou com 10.433 listas iguais e uma janela de três passos, mas
  não imprimiu `roteiro: janela`: esse rastro é opcional nos roteiros antigos.
  Conferir sempre as contas contra `passos: janela`; quando o roteiro pede o
  rastro, exigir também sua presença e igualdade com a medida. Não dispensar
  cobertura: cópias sem contas, sem medida, com medida repetida/diferente e
  com rastro pedido ausente ou repetido precisam falhar antes da rodada longa.
- As referências antigas de Opções e História antecedem as linhas `roteiro: pads`
  introduzidas em `210f960c`. A rodada de origem parou na referência de Opções,
  embora repetição, PPC, memória, save e 11 imagens coincidissem. Antes da rodada
  longa, revisar os dois rastros do controle com origem desligada: retirando só
  essas linhas adicionais, todas as linhas antigas, quadros e vblanks precisam
  coincidir integralmente. `origem_referencias.py` exige também fim, carimbo e
  formato esperado dos pads, preserva a antiga e os SHA256 em pasta própria e
  recusa cópias adulteradas. Não usar `REF=1` sem revisão nem alterar as referências
  globais para obter código zero. A comparação oficial subsequente é integral,
  incluindo os pads do controle, contra as referências locais revisadas.
- O piso de disco precisa identificar a etapa que ainda não iniciou. A rodada
  `55095311` terminou o controle de História com sucesso e parou antes do
  candidato por espaço no C:, mas o resumo ainda apontava o controle. Medir
  bytes sem o arredondamento para cima de `df -BG`, registrar livre/mínimo na
  recusa e selecionar a etapa antes da verificação. O serviço aguarda 56 GiB
  livres antes de ocupar uma vaga: piso de 40 GiB mais reserva de 16 GiB. Essa
  espera não consome o limite de seis horas da rodada. Não retirar dados de
  outras tarefas para conseguir espaço; preservar os logs e as provas julgadas.
- O anel do rastreio adia a anotação da leitura. Guardar nele também a origem
  no instante da leitura: consultar a sombra do endereço ao esvaziar o anel
  atribui o uso à próxima ocupante da pilha depois de `memcpy`, `memmove`,
  `memset` ou escrita larga. História acusou `FlashDraw_PutSprite` lendo quatro
  bytes no cabeçalho de registro Flash em `00460.bin@0x1AF200#bpe:0xA95E2`.
  O conversor estava correto; não acrescentar exceção de largura. O piloto
  corrigido termina e seu mapa volta às duas larguras conhecidas do GSDT.
  `teste_rastreio_origem.py` reproduz as quatro reutilizações e recusa a
  consulta tardia, exigindo origem, contagem, largura e leitor corretos.
- Repartir `origem_rodada.sh` em três grupos depois de congelar as cinco builds:
  Duelo, dividido e menus/provas de listas/save. Cada grupo usa uma chamada do
  `~/vez.sh`, pasta e resumo próprios, com os passos dependentes em sequência.
  O coordenador espera todos e recusa o fechamento se qualquer grupo falhar.
  `REUSA=x86` reaproveita também a x86r e o mapa; não serve quando o próprio
  rastreador mudou. Também não há modo de refazer só a x86r conservando os
  registros normais e seus carimbos antigos. Nessa correção da ferramenta,
  os quatro roteiros afetados precisam de rastreio novo; a repetição das
  provas de produto continua distinta de uma regressão de todos os roteiros.

### Contador por quadro e variante da cópia no envio (gravorig3, 12/11/2026)

- Mutante que só pula a materialização é equivalente: a página fica `pendente`
  e o leitor copia de novo. Para ver a variante do envio falhar, o mutante tem
  de estragar o que foi copiado (uma página a menos, a origem errada, o destino
  errado). Num mutante assim a VRAM errada chega ao hash do jogo antes da
  comparação de VRAM: `origem_confere.py` o recusa por "estado final do jogo
  diferente". Aceitar esse motivo no `grep` do script, junto com VRAM e listas.
- Rodada no headless com `BT3_SAVES` já usado diverge no boot ("4000 quadros
  sem mcflow 10"). `lista()` recusa uma pasta de saves existente; cada
  execução, inclusive de mutante, usa uma pasta inédita.
- Árvore nova (git worktree) não tem `port/build/gen`: rodar `gen_data.py --asm
  $PWD/asm` e o link `port/build/gen/gs` antes da x86gv. Sem os dados a build
  sai com centenas de stubs e a `.text` diferente da base, sem erro de build.
- Rebuildar a x86gv depois de um commit parcial (para o commit atômico) e não
  restaurar faz o ramo "variante" sair igual ao candidato. Antes de julgar um
  par de logs, conferir o carimbo da build e `no_envio` na saída.
- `local a=$1 b=$a/x` sob `set -u` lê `$a` antes de existir. Separar o `local`
  da atribuição derivada.
- Nunca `pgrep -f`/`pkill -f` com um texto da tarefa: a linha de comando do agente
  carrega a tarefa inteira e o padrão acha o próprio agente. Guardar o PID
  (`$!`) e usar `kill -0`/`wait`.
- Verificador de soma por quadro: mutar o log sem as linhas da GPU, senão o
  cruzamento dos G recusa antes da soma e o teste não prova a soma.
- Custo da variante: copiar no acerto copia páginas que nunca seriam lidas. No
  Duelo (janela 1, WSL) foram 171.595 páginas contra 20.470 do candidato (cerca
  de 8 vezes, 1,4 GB contra 168 MB). Medir no Xenon antes de concluir.

### Juntar duas passadas num desenho só sem mudar um bit (pendência 28, 13/11/2026)

- Um vertex shader novo que repete o texto da posição de outro não sai com as mesmas instruções: o fxc do XDK reordenou a
  soma da matriz da tela (a translação somada no fim em vez de no começo da cadeia de `mad`), outra conta em float e outra
  cobertura nas bordas. Chamar a função original (`VuSaida s = vs_vu0(e);`) e só acrescentar as saídas novas deu a
  mesma sequência de instruções, conferida na listagem (`fxc /Fc`) com os registradores trocados por um nome só. Fazer
  essa comparação antes de confiar que dois shaders calculam a mesma posição.
- O backend não pode provar "mesmos vértices" lendo os vértices: com o `BT3_VU1_DIRETO` eles estão em memória de escrita
  combinada, que a CPU lê sem cache. A prova vem de quem grava (a marca no `GsDraw.src` dos desenhos da camada 1 no
  `GsGpu_DrawVu0`), e o backend só confere a contagem.
- A mistura do GS refeita no shader depende de como o alvo de 8 bits arredonda a cor e de a mistura do hardware usar a
  fonte como byte ou como float; o host não sabe. Um autoteste de boot (`toon_autoteste`) desenha as duas versões sobre
  65536 pares de valores e desliga a junção se um byte diferir fora do meio exato entre dois bytes.
- Profundidade: com A em GEQUAL e escrita e B em GEQUAL, B só passa no último triângulo de A que passou no pixel, e a
  junção dá o mesmo, a não ser num empate exato de z entre dois triângulos da mesma parte (B subtrairia duas vezes). Nenhum
  estado exclui isso; só a comparação das capturas no console.

### A cadeia dos lutadores compilada (BT3_LUTADOR_CADEIA, 14/11/2026)

- Os programas 0 e 2 chamam a MESMA cadeia da parte (`part->chain` é `part + 0x60`), com double buffers diferentes
  (0x22/0x1EF e 0x13/0x1F6). Compilar por cadeia e guardar o estado final da VU1 por double buffer (a variante); os lotes
  só saem iguais nas duas porque todo UNPACK dos modelos é relativo ao TOPS. Assim a primeira emissão de um lote no quadro
  serve à camada 1, às outras vistas e ao programa 2.
- Censo fora do jogo, lendo a ISO pelo `imagem_bt4.py` sem gravar nada em disco (o conteúdo vai por um pipe para um
  varredor em C): 79.791 cadeias em 1.594 modelos, 12 lotes de 12,6 vértices, 3,5 lotes por corrida, cabeçalho e
  vértices em UNPACKs separados, o TEX0 da camada 0 no contexto 0 e o da camada 1 no 1. O primeiro varredor recusou
  tudo por ler o cabeçalho com o deslocamento relativo à etiqueta somado ao começo do ARQUIVO: conferir o varredor com
  o dump de uma cadeia antes de tirar conclusão de uma recusa em massa.
- O custo dos lutadores é quase todo por lote (12,6 vértices), e cada lote do programa 0 vira dois desenhos que não se
  juntam (as camadas alternam e o uniforme difere no `misc.w`). A repetição mantém os desenhos e a ordem; poupa o VIF, o
  Unpack, a chamada da VU1, a busca das vistas, o uniforme (uma vaga por CALL e camada) e, nos lotes seguintes da
  corrida, o estado, quando a memória do estado acertaria sem `texture_get` (a mesma condição do `est_acerta`, conferida
  no fim do primeiro lote).
- Mutantes que sobrevivem mostram verificação redundante no domínio gerado: a recusa das constantes só morreu com um
  UNPACK a mais que dá a volta às constantes sem estragar o lote; a contiguidade do cabeçalho, com o +4 reescrito por outro
  UNPACK; a comparação das variantes, estragando a compilação gravada (com UNPACKs relativos as duas variantes nunca
  diferem). Gerar o caso em que só aquela verificação segura, em vez de tirar o mutante.

### O caminho direto da GIF no Tag Team (14/11/2026)

- **Somar a origem de um envio dentro da cópia, em lotes, saiu mais caro que a passada à parte.** No console, Tag Team em
  quatro vistas, mesma build e imagens idênticas: a soma do `BT3_ENVIO_ORIGEM` em lotes de 4096 bytes entre as faixas da
  cópia deu gravação mediana 46,9 ms (p90 68,5) e a passada à parte logo antes da cópia 45,6 ms (p90 65,8). A hipótese é
  que o lote atrapalha a pré-busca e a cópia por linhas de cache, e a passada à parte já deixa a origem quente para a
  cópia. Não juntar duas passadas sobre a mesma memória no Xenon sem medir as duas na mesma build.
- **O `Gs_Gif` inclusivo mistura o caminho direto com o que a VU1 chama.** O `hle_program0` chama o `Gs_Gif` (o TEX0 de
  cada camada) e o `Gs_RegWrite` (o PRIM); a tabela da pilha do amostrador conta a função uma vez por amostra em qualquer
  ponto da pilha, e a de pares só tem folha e chamador. Para ratear, somar os pares folha/chamador de cada filho e dividir
  os filhos compartilhados (o `draw_state` vem do `GsGpu_Draw` e do `draw_state_vu`) pela proporção do tempo próprio de
  cada chamador.
- **A janela do roteiro emudece os trechos do diário**: o resumo de 60 quadros de uma chave nova não sai durante a luta do
  `tag_q4`. Uma chave que precisa provar algo na luta escreve também o acumulado da rodada inteira na saída do jogo
  (`Port_Sair`).
- Uma memória de estado testada por um modelo do que a função chama só vale se a rodada de referência chamar a função
  como o código antigo chamava, e não pelo invólucro novo com a chave em 0: o mutante que errava o topo no invólucro
  passava porque a referência passava pelo mesmo erro.

### O que sobrava dos lutadores (BT3_LUTADOR_RAPIDO, 14/11/2026)

- Com a cadeia repetida, o resto ficou por corrida e por desenho: no Tag Team uns 1.140 estados pedidos por quadro (o
  primeiro lote de cada corrida e camada), a maior parte falhas da memória do estado, que guarda um por contexto e é
  trocada a cada corrida de outro material; uns 3.500 desenhos pelo GsGpu_LcDesenha completo; e a verificação da cadeia
  em cada CALL. A memória do estado dos lutadores com vagas escolhidas pela chave (pelo `sEstBase`, como o
  BT3_GIF_ESTADO), os lotes rápidos escritos direto na lista e a verificação uma vez por quadro atacam os três.
- Juntar as duas camadas de lotes seguidos (levar o `misc.w` para os vértices) muda a ordem dos desenhos (A1 B1 A2 B2 para
  A1 A2 B1 B2): a camada B subtrai sobre a A com GEQUAL, e a igualdade só vale sem empate de profundidade entre lotes.
  Não há conferência de listas que prove isso; ficou de fora.
- Um verificador novo da gravação só vale visto falhando: `BT3_LUTADOR_RAPIDO_ESTRAGA=1` tira de propósito a marca do toon
  dos lotes rápidos, na lista e na coleta, e a conferência tem de contar divergências de desenhos.

### A cópia adiada dos envios de textura (BT3_TEX_ADIADA, 14/11/2026)

- **Adiar uma escrita na VRAM emulada só é seguro se a origem for lida dentro do mesmo trabalho que a citou.** O jogo
  reescreve dados da lista depois de esperar a gravação (Port_GsEspera, a entrega, o canal da GIF), e os REF pequenos
  que ele refaz antes já vão copiados na entrega. Por isso a materialização do que ficou pendente é no fim de cada
  trabalho (o run_chain de uma lista, o gif_corpo do canal da GIF), antes de o jogo ser solto, e nunca no quadro
  seguinte. Um pacote da GIF montado fora da memória do jogo (o XGKICK do interpretador, num buffer da pilha) não se adia.
- **Achar todos os leitores antes de adiar.** A sVram é estática no gs_core.c e só é lida por funções dele (vram_rw,
  Gs_BlockPtr, Gs_PageHash, Gs_TexDecode, Gs_TexOrigem, o envio igual, o StateKeep); as escritas que não cobrem a linha
  inteira também leem o conteúdo velho. Cada uma tem um gancho e um mutante no teste; a conferência no console põe um
  veneno na VRAM no lugar da linha adiada, para um leitor esquecido mudar a imagem.
- Um teste que roda várias rodadas no mesmo processo tem de zerar o estado estático de quem ele inclui: o deslocamento
  das gerações do StateBack (sMoved) se acumulava de uma rodada para a outra e fez o hash de página da referência sair
  da memória de outra rodada, uma falsa divergência.

### Os vértices diretos da GIF de uma vez (BT3_GIF_VERTICES, 14/11/2026)

- **Ratear o perfil pelos inclusivos encaixados antes de desenhar a solução.** No Tag Team em quatro vistas (quadros
  lentos, gravação): reg_write 7,8 ms inclusivos, que contêm o vertex (6,9), que contém o GsGpu_Draw (5,3), que contém o
  draw_state_gif (2,3). Separando: despacho (Gs_Gif e reg_write próprios) uns 2 ms, montar o vértice 1,4 ms, corpo do
  GsGpu_Draw (put, same_state, conversões) uns 3 ms e o estado 2,3 ms, para umas 2.240 primitivas e 6.240 vértices.
- **Os efeitos do jogo são um GIFtag por primitiva** (`src/battle/eft_*.c`: REGLIST de 12 ou 14 registradores, com o PRIM
  e o TEX0 regravados iguais em cada partícula), não PACKED com NLOOP grande. Ler os construtores de pacote no código do
  jogo antes de escolher o formato a acelerar; o PACKED só vale para o resto (sprite.c, xgkick).
- **A junção de primitivas já existia no fim** (same_state junta ao desenho anterior): o custo era refazer o estado e o
  corpo para chegar lá. O desenho seguido arma no fim de um GsGpu_Draw completo e só segue com uma testemunha igual; a
  testemunha é a chave do est_acerta mais o que pode mudar sem desenho novo: um draw_state recusado (da VU1 ou de outra
  primitiva) liga o `cleared` de um alvo sem abrir desenho (por isso a checagem do alvo em tbp / 32), um desenho da VU1
  mexe no sLast sem mexer nos vértices da CPU (por isso a contagem de desenhos e o sLast reposto), um marcador muda a
  âncora, a vista e a cadeia do desfoque sem desenho (por isso o contador do GsGpu_Native).
- **Mutante que sobrevive mostra verificação redundante no domínio do teste.** O tipo 3 na continuação é redundante com o
  PRIM na testemunha (o tipo vem do PRIM); a contagem de desenhos só morreu quando o teste pôs um desenho da VU1 entre
  duas partículas iguais (o contorno nativo vinha por marcador, que o contador dos marcadores já via); o XYZ3 do REGLIST
  só quando o sorteio passou a gerar REGLIST com registradores sorteados.
- **O gs_draw.c inteiro roda no host** sem janela: compilado como na x86gv (`-Iport/x360/src/gs/sdl -include
  port/x360/headless/gpu_pivos.h`, `-DBT3_TESTE_VU1`), com um backend mínimo que numera texturas e pipelines, os stubs que
  o caminho dos desenhos chama (Port_Setting, MenuText_Render e RenderGlyphs, MenuText_IsBattleTexture, TagView_HudRect) e
  `-Wl,--unresolved-symbols=ignore-all` para o resto. Um modo por processo filho (fork, resultado em mmap compartilhado):
  o estado estático do GS não precisa ser zerado entre os modos.
- **Digestão por passo só do que o passo pode ter mudado.** Com a lista inteira a cada passo o teste ficou quadrático
  (minutos por modo e os mutantes em paralelo sem terminar); os desenhos a partir do penúltimo, os vértices novos e o
  estado por passo, e a lista inteira e a VRAM no fim de cada quadro: um segundo por rodada de sete modos.
- **`pkill -f` com o caminho do teste matou o próprio shell** (saída 144): o mesmo cuidado do `pgrep -f` acima vale para
  diretórios temporários que aparecem na linha de comando do shell.

### As oito chaves de otimização viram padrão 1 no 360 (14/11/2026)

Provadas no console (capturas idênticas, 0 divergências nas conferências), as chaves abaixo valem sem aparecer no
`environment.txt`: ausente = ligada no 360, `=0` desliga, `=1` liga. Fora do 360 (PC, WSL) o padrão continua 0. As
conferências (`*_CONFERE`) continuam padrão 0. A linha do diário de cada chave diz `(por padrão)` ou `(pelo environment.txt)`.
As dependências seguem: as da gravação só agem com o `BT3_VU1_DIRETO`, e o `BT3_LUTADOR_RAPIDO` só com o `BT3_LUTADOR_CADEIA`.

- `BT3_CENARIO_CADEIA`: padrão 1 no 360 (14/11/2026); desliga com `BT3_CENARIO_CADEIA=0`.
- `BT3_VU0_BLOCOS`: padrão 1 no 360 (14/11/2026); desliga com `BT3_VU0_BLOCOS=0` (a linha `vu0: blocos` diz a origem).
- `BT3_LUTADOR_CADEIA`: padrão 1 no 360 (14/11/2026); desliga com `BT3_LUTADOR_CADEIA=0` (e leva o rápido junto).
- `BT3_LUTADOR_RAPIDO`: padrão 1 no 360 (14/11/2026); desliga com `BT3_LUTADOR_RAPIDO=0`.
- `BT3_TEX_ADIADA`: padrão 1 no 360 (14/11/2026); desliga com `BT3_TEX_ADIADA=0`.
- `BT3_GIF_ESTADO`: padrão 1 no 360 (14/11/2026); desliga com `BT3_GIF_ESTADO=0`.
- `BT3_GIF_VERTICES`: padrão 1 no 360 (14/11/2026); desliga com `BT3_GIF_VERTICES=0`.
- `BT3_ENVIO_PIXEL`: padrão 1 no 360 (14/11/2026); desliga com `BT3_ENVIO_PIXEL=0`.
- `BT3_ENTREGA_UNICA`: padrão 1 no 360 (14/11/2026, consolidado 6); desliga com `BT3_ENTREGA_UNICA=0`.
- `BT3_LUTADOR_ENXUTO`: padrão 1 no 360 (14/11/2026, consolidado 6); desliga com `BT3_LUTADOR_ENXUTO=0` (e só age com o
  `BT3_LUTADOR_RAPIDO`).
- `BT3_VU0_DIRETO`: padrão 1 no 360 (14/11/2026, consolidado 6); desliga com `BT3_VU0_DIRETO=0` (a linha `vu0: direto` diz
  a origem).
- `BT3_SOMA_MEMO`: padrão 1 no 360 (14/11/2026, consolidado 6); desliga com `BT3_SOMA_MEMO=0` (só age com o
  `BT3_ENVIO_ORIGEM`).
- `BT3_TRANSICAO_B14`: padrão 1 em toda parte desde a pendência 41 (só age no BT4); desliga com `BT3_TRANSICAO_B14=0`.
- `BT3_CENARIO_ENXUTO`: padrão 1 no 360 (14/11/2026, consolidado 7); desliga com `BT3_CENARIO_ENXUTO=0` (só age com o
  `BT3_CENARIO_CADEIA`).
- `BT3_VU0_DIRETO2`: padrão 1 no 360 (14/11/2026, consolidado 7); desliga com `BT3_VU0_DIRETO2=0` (a linha `vu0: direto2`
  diz a origem).
- `BT3_BRILHO_GPU`: padrão 1 no 360 (14/11/2026, consolidado 7); desliga com `BT3_BRILHO_GPU=0`. Muda a imagem de propósito
  (o brilho depois do especial do Hit volta à GPU), então a referência dele é a captura de antes do especial e o par do BT3.
- `BT3_VU0_LUZ`: padrão 1 no 360 (14/11/2026, consolidado 8); desliga com `BT3_VU0_LUZ=0` (a linha `vu0: luz` diz a
  origem).

- `BT3_CLUT_DIRETO`: padrão 1 no 360 (14/11/2026, consolidado 9); desliga com `BT3_CLUT_DIRETO=0`.
- `BT3_COPIA_ANTES`: padrão 1 no 360 (14/11/2026, consolidado 9); desliga com `BT3_COPIA_ANTES=0`.
- `BT3_SOMA_PEDE` segue 512: no console 2048 e 4096 pioraram a gravação (34,0 para 35,9 e 37,5 ms nos lentos do Tag
  Team), o pedido longe expulsa do cache o que ainda vai ser lido.
- O código frio fora das funções quentes (consolidado 9) não tem chave: só muda onde o código mora.
- O `BT3_PALETA_RAPIDA` (provado no console, 14/11) segue padrão 0: com o brilho na GPU ele só pega a passada das paletas.
- Ambiente de referência de uma rodada: as dezoito `=0` explícitas (`environment_*off.txt`); o `BT3_TRANSICAO_B14` fica de
  fora, porque muda a cena e não só o tempo.

### A entrega numa passada só (BT3_ENTREGA_UNICA, 14/11/2026)

- **Andar a lista de desenhos depois de gravá-la custa uma falta de cache por desenho.** No Tag Team são uns 5.000
  desenhos de uns 130 bytes por quadro, e quando a entrega começa eles já saíram do cache (os envios de textura e a VU1
  passaram por cima): uma passada simples custava de 0,2 a 1,2 ms, uns 200 ns por desenho. A entrega fazia cinco, e a do
  desenho_entrega ia fora (a entrega do backend apagava o limpa[] e refazia). Antes de somar mais uma passada pela lista,
  ver se ela cabe numa que já existe, e pedir a linha do desenho seguinte (dcbt) na que fica.
- Um teste que extrai o laço de dentro de uma função pelo texto precisa achar o fim dele pela coluna: o primeiro "}"
  depois do corpo era o do if de dentro, e o laço extraído não fechava.

### O custo por desenho dos lutadores (BT3_LUTADOR_ENXUTO, 14/11/2026)

- Juntar lotes seguidos da mesma camada num desenho só não cabe na ordem A1 B1 A2 B2: entre A1 e A2 há sempre o desenho
  B1, e a junção (por constante indexada ou por instância) mudaria a ordem. O que juntaria sem mudar a ordem é o par
  fundido A+B de lotes seguidos, mas ele é decidido no backend (toon_par) e precisaria das fronteiras dos lotes para
  voltar atrás; ficou fora desta frente.
- Sobrou tirar o que é fixo de cada desenho: o primeiro lote da corrida pelo mesmo caminho do lote rápido, sem as cópias do
  GsDraw (o cl chama o memcpy para copiar uma struct de 140 bytes), sem chamar o date_snapshot quando ele voltaria logo, e
  o A+D das duas camadas num Gs_Gif só, tirado da corrida compilada.

### O custo fixo das corridas do cenário (BT3_CENARIO_ENXUTO, 14/11/2026)

- **O inclusivo de uma função que despacha para outra conta a outra.** No perfil da gravação do consolidado 6 (Tag Team,
  quadros lentos) o `GsVu1_CenarioCadeia` tinha 14,8 ms inclusivos, mas ele passa os CALLs dos programas 0 e 2 ao
  `GsVu1_LutadorCadeia` (10,9 ms) e o `lc_verifica` aparece como filho dele (0,7 ms): o cenário mesmo era uns 3,1 ms, mais
  o `cc_verifica` (0,6 ms), que o amostrador põe embaixo do `run_chain`. Antes de atacar o maior inclusivo, subtrair o que
  ele chama de outra frente.
- **No amostrador do 360, a folha que monta quadro sem guardar o LR perde o chamador direto** (o `cc_verifica`, chamado só
  pelo `GsVu1_CenarioCadeia`, sai como filho do `run_chain`; o `lc_verifica`, do `GsVu1_LutadorCadeia`, sai como filho do
  `GsVu1_CenarioCadeia`), e o inclusivo do chamador pulado não a conta. O `memcpy`, que não monta quadro, sai com o chamador
  certo. Ratear com isso em mente.
- **"Normal" e "lento" do amostrador misturam vistas.** Com o `BT3_VISTAS_TURNO` o quadro estável desenha duas vistas e o
  cheio quatro: os quadros lentos da luta são os de quatro vistas (uns 660 CALLs repetidos e 4.200 lotes do cenário), e os
  normais incluem menus. O crescimento de normal para lento não é o custo de um quadro pesado, é outro trabalho.
- Cada CALL do cenário é uma corrida só (um material por malha), e cada vista repete as mesmas: a verificação da cadeia
  uma vez por quadro (como no `BT3_LUTADOR_RAPIDO`) e o A+D tirado da corrida compilada deixam as outras vistas sem tocar
  a cadeia. O estado de cada corrida pedia o draw_state completo, porque a memória da VU1 guarda um estado por contexto e
  cada material a trocava; a memória com vagas pela chave dos lutadores serve igual (o teste do host reaproveita o
  `teste_gif_estado.c` com `-DTESTE_CENARIO_ESTADO`, o draw_state e o est_acerta reais). As vistas diferem na tesoura,
  que está na chave: uma vista não acerta o estado de outra.
- **Um estrago condicionado à forma dos dados pode nunca agir.** O primeiro `BT3_CENARIO_ENXUTO_ESTRAGA` mandava o A+D da
  corrida anterior a partir da segunda corrida da cadeia; no console o diário dizia que ele estava ligado e a conferência
  contou 0 divergências em 830.825 repetições, porque cada CALL do cenário é uma corrida só. O estrago tem de agir em
  qualquer dado (um bit do valor escrito, uma vez em cada N, contada fora da forma da cadeia), e o teste do host tem de
  provar que ele muda o que a conferência compara, com um mutante do estrago que não muda nada.

### A soma lembrada no trabalho (BT3_SOMA_MEMO, 14/11/2026)

- **Adiar a soma junto da cópia não rende.** As linhas trocadas antes de escritas na VRAM ainda são usadas: cada vista
  pede o hash das páginas da textura dela (pela assinatura, sem ler a VRAM) antes de a vista seguinte reescrever o mesmo
  endereço, e a assinatura precisa da soma. O que se repete é o conteúdo: as quatro vistas enviam as mesmas texturas do
  mesmo lugar da memória do jogo. A soma lembrada por ponteiro e tamanho vale dentro do trabalho, pela mesma regra da
  cópia adiada (a memória citada pela lista não muda até o jogo ser solto), e nunca para o buffer de um XGKICK.
- **Um mutante que troca a chave de uma memória por hash só é visto se duas entradas caem na mesma vaga.** A vaga pelo
  ponteiro e o tamanho deixava passar o mutante que não compara o tamanho; a vaga só pelo ponteiro e um caso direto com
  dois ponteiros da mesma vaga (procurados em 4 MB) pegam os dois.

### As cores da paleta direto da VRAM e a distância do pedido da soma (BT3_CLUT_DIRETO, BT3_SOMA_PEDE, 14/11/2026)

- **Ler uma paleta cor a cor pelo `vram_rw` paga o gancho de cada pixel; os ganchos de leitura são dois e baratos de repetir.**
  O `clut_hash` lia as 256 cores (16 a 42 paletas por quadro, 186 no bloco das quatro vistas) uma a uma pelo `vram_rw`, que
  a cada cor calcula o bloco (`ei_bloco`), marca o bloco lido e materializa a linha da cópia adiada. `BT3_CLUT_DIRETO=1`
  (padrão 0; `_CONFERE=1` calcula pelos dois e conta divergências; `_ESTRAGA=1`, só com a conferência, erra um bit para ver a
  conferência acusar) lê as cores direto da `sVram` com a mesma conta de endereço (largura 1, PSMCT32, PSMCT24, PSMCT16,
  PSMCT16S), a mesma ordem (a CSM1: 16 x 16 para as 256; no 360, duas linhas de oito para as 16) e os mesmos ganchos: a
  marca de lido uma vez por bloco (idempotente), e a linha da cópia adiada pixel a pixel (`AD_LINHA` é um teste e um desvio
  quando nada está pendente). **Hookar por bloco as duas linhas de 128 bytes parecia equivalente e não é:** as 16 cores
  (8 x 2) tocam só uma linha do bloco e o teste via a VRAM diferente da referência (materializar a mais é inofensivo, mas o
  teste compara exato e a referência é o `vram_rw`).
- **Mutante equivalente: o PSMCT16S das paletas.** Nos 16 x 16 pixels de uma paleta a tabela de blocos do PSMCT16S é a do
  PSMCT16 (a diferença está em colunas de bloco mais à direita), então trocar uma pela outra não muda nada e o teste, com razão,
  não o acusa. Antes de dizer que um mutante escapou, ver se ele muda o resultado em algum caso do domínio.
- **A distância do pedido adiante da soma (`BT3_SOMA_PEDE=N`, bytes, 0 sem pedido; padrão 512, o de antes).** O `eo_soma`
  pede uma linha de 128 bytes a 512 bytes (quatro linhas) adiante a cada 128 bytes somados; a origem é fria e quatro linhas
  não cobrem a latência da memória do Xenon. No host (`port/x360/tools/bench_soma_pede.c`, anel de 256 MB, só indicativo:
  linhas de 64 bytes e prefetcher de hardware) o ns por KB cai de 61 a 71 (sem pedido ou 512) para 52 a 61 a partir de 2048 (o ganho é menor nos pedaços de 1 KB) e
  não melhora além; o pedido é por soma de ponteiro (`dcbt` com deslocamento 0 e base adiantada), que serve a qualquer
  distância. A soma não muda com a distância (o benchmark confere). A distância boa no 360 se escolhe no console.

### Os vértices diretos da GIF na segunda rodada (BT3_GIF_VERTICES, 14/11/2026)

- **Um ponto de entrada ligado ao `reg == 0` dispara a cada volta, não a cada GIFtag** (segunda rodada, 14/11). Um GIFtag
  de NREG 1 volta ao registrador 0 a cada quadword: o decodificador recusava o mesmo A+D milhares de vezes por quadro
  (gv_entra com 0,85 ms próprios), comendo quase todo o ganho da primeira rodada (0,4 ms no console), e o contador "GIFtags
  com A+D" do diário contava escritas. Pôr a tentativa no começo do GIFtag (uma marca na leitura da tag) e conferir no
  host que o contador de recusas por tipo bate com o número de GIFtags gerados.
- **Antes de subir a taxa de uma memória, contar por que ela falha.** O desenho seguido armou só 37 vezes por quadro de luta
  contra uns 1.400 desenhos completos: o motivo não é a testemunha, é o que nem chega a armar (sprites, FST, HUD). O
  `BT3_GIF_VERTICES_DIAG` conta o primeiro motivo de cada caso; o teste confere que os motivos somam o total.

### O retângulo na memória de textura depois do especial do Hit (BT3_PALETA_RAPIDA, BT3_PALETA_DIAG, 14/11/2026)

- **Um custo constante que não acompanha a cena é um trabalho fixo que mudou de caminho.** Depois do especial do Hit no
  BT4 a etapa gif da gravação passou de 1,6 para 92,5 a 93 ms num quadro só (o 9086, 65 quadros depois do especial) e ficou
  ali até o fim, com o número de chamadas variando de 1.900 a 2.560: o custo não segue os efeitos. No perfil, tudo é o
  draw_sprite do caso 6 (o sprite de FBW 1 numa página que já recebeu envio vai ao rasterizador de software, porque quem
  lê o resultado lê a VRAM).
- **A regra do caso 6 não esquece.** A página é "memória de textura" quando `gGsPageGen` dela não é 0, e a geração só
  sobe. Quem desenha sprites de FBW 1 no jogo: a passada das paletas dos lutadores (`ObjDraw_AddClutPass`, até quatro
  sprites de 64x64 sem textura por modelo, só com escurecimento, fade, tinta ou flash) e o brilho (`GfxPost_DrawGlow`,
  todo quadro pelo `ObjGlow_Draw`: dois sprites de 64x64 para a página 0x1F6 e dez passadas entre 0x1F6 e 0x1F8, com
  textura e mistura). As páginas do brilho nunca recebem envio no jogo normal e vão à GPU; um único envio que toque uma
  delas (o alocador de VRAM dos efeitos cresce de 0x2A00 para cima, sem teto, e as tabelas do jogo e as páginas do brilho
  estão em 0x3E64 a 0x3F1F; o laço das páginas do transfer_data também marca uma página a mais quando o envio acaba no
  fim de uma) manda o brilho ao software para sempre. Hipótese do código, a provar pelo `BT3_PALETA_DIAG=1` (por quadro,
  os sprites de FBW 1 por página, à memória ou à GPU, e o primeiro e o último envio de cada página).
- **O draw_sprite tem uma assimetria a copiar**: com x fora de ordem ele troca os vértices, mas o y0 e o y1 da
  interpolação de t e v ficam os dos vértices de antes da troca. Um caminho rápido que interpola pelos vértices trocados
  difere em sprites com x invertido (o mutante `troca_y` do teste).
- **No host o caminho novo rende só 2,7x** (196 contra 73 us num sprite do brilho, x86): lá as chamadas e as conversões de
  float são baratas. No Xenon o draw_sprite paga em cada pixel umas seis chamadas com o salvamento de 18 registradores e as
  conversões entre int e float pela memória; o ganho no console tem de ser medido, não tirado do host.

### A regra do caso 6 com volta (BT3_BRILHO_GPU, 14/11/2026)

- **Quem decide entre a GPU e o software é quem escreveu por último o que o desenho lê, não se a página já recebeu
  envio.** O registro já existia: a vaga da GPU guarda a geração da página no último desenho dela (`gsTargets[].gen`,
  gravada pelo `GsGpu_Draw`), e envio e desenho em software sobem a geração. A regra nova (`caso6_memoria`, gs_core.c)
  manda o sprite de FBW 1 à GPU quando o destino está numa vaga com a geração da página (motivo "destino") ou quando a
  textura é uma vaga que o `draw_state` leria como alvo (página inteira, 32 ou 24 bits, cleared, não stale, com a geração da
  página; motivo "textura"); senão à memória, como antes. Olhar só o destino não basta: o próprio desenho em software sobe a
  geração e a página nunca mais vira da GPU (o mutante `so_destino`). O brilho volta no primeiro sprite que lê a 0x170.
- **A passada das paletas fica no software por dois fatos do código, cada um com mutante:** a faixa de CLUT do modelo é
  enviada em todo quadro logo antes da passada (`ObjDraw_UploadTextures`), o que tira a validade de qualquer vaga velha da
  página (`destino_sem_geracao` a manda à GPU), e os sprites dela são PRIM 0x46, sem textura: o TEX0 que sobrou de outro
  desenho no registrador não pode contar (`tme_ignorado` a manda à GPU, porque o TEX0 que sobra costuma ser um alvo).
- **A causa medida (hp_diag, 14/11) é um envio de verdade, não a página a mais:** no quadro 9085 do roteiro do Hit uma
  textura PSMCT32 de 256x128 em 0x3D40 com DBW 4 cobre as páginas 0x1EA a 0x1F9 (quatro faixas de quatro páginas), as do
  brilho entre elas, e do 9086 em diante os 24 sprites do brilho por quadro vão à memória. O teste no host tem esse envio
  (com a passada das paletas no mesmo quadro).
- **O laço das páginas do transfer_data não é exato:** a conta linear vai até a página seguinte à última (o `+ 8191` com o
  `<=`), então todo envio marca uma página a mais; e com DBW maior que 1 e menos de 32 linhas ele marca menos páginas do
  que o retângulo toca (uma faixa de 32 linhas tem DBW páginas lado a lado). Mexer nele muda a validade das texturas no jogo
  inteiro e fica para uma chave própria; o `BT3_PALETA_DIAG` diz agora, na linha da página, se o primeiro envio dela estava
  "dentro do retângulo" ou "FORA" (a página a mais).
- **No teste que inclui o gs_core.c com `--unresolved-symbols=ignore-all`, definir `gsSkipFrame` e `gPortResim`.** Sem
  eles o `GS_NO_PICTURE` lê lixo e o vertex descarta todo desenho que não é sprite de FBW 1: a 0x170 nunca era desenhada e
  os contadores saíam errados sem erro de compilação nenhum.

### Código frio fora das funções quentes (bt4-codigo-frio, 14/11/2026)

- **O cl salva todos os não voláteis que algum caminho da função usa, no prólogo, mesmo que o caminho comum seja curto.** Na
  gravação do Tag Team `__savegprlr_14`/`__restgprlr_14` somavam 2,4 a 2,9 ms nos quadros lentos. A listagem de máquina diz
  quanto cada função paga: `cl ... -FAcs -Fa<saida>.cod` sobre o `.c` que o `c89.py` escreve (as mesmas opções do
  `build_f2.sh`; a pasta tem de estar dentro da raiz montada no contêiner), e em cada `PROC` o `bl __savegprlr_N` salva de rN a
  r31 (32-N registradores) e o `stwu r1,-X` é o quadro. `port/x360/tools/cl_listagem.sh` e `cl_regs.py` fazem isso.
- **`__attribute__((noinline))` sumia na preparação.** O `c89.py` apaga todo `__attribute__`, então a função estática de um uso
  só era embutida pelo cl e o código frio voltava para dentro da quente. Agora o `c89.py` troca o atributo que contém
  `noinline` por `__declspec(noinline)`; no código do port se escreve `GS_FRIO` (gs_internal.h), que no gcc é o `noinline`.
- **O que adiantou (registradores salvos, antes e depois):** `gv_entra` 11 para 5 (a conferência com dois `GsState` na pilha
  foi para `gv_confere`), `transfer_begin` 13 para 4 (os dois `fprintf` do despejo), `vram_rw` 11 para 0 no caminho de
  sempre e 4 no `vram_rw_nuc` (os ganchos do ENVIO_IGUAL e do ENVIO_ORIGEM foram para `vram_rw_ganchos`; o pequeno `vram_rw`
  que sobra o cl embute nos chamadores). `lc_enx_um` e `vif_cortes_corpo` ficaram em 18 e 17: o caminho comum delas chama
  muita coisa com muitas variáveis vivas, e tirar a coleta e o despejo não muda isso (só o quadro de pilha do `lc_enx_um`
  caiu de 400 para 272 bytes). Antes de mexer numa função, ver na listagem se o que ocupa os registradores é frio de verdade.

### A cópia dos REF pequenos antes da espera (BT3_COPIA_ANTES, 14/11/2026)

- **Mudar de lugar uma cópia que protege a gravação pede saber o que roda entre o lugar novo e o velho.** No Gfx_EndFrame,
  entre o Vu0_CheckState e o Dma_Flush, o jogo só espera (sceGsSyncPath, Vsync_Wait com o vblank do port e o
  Vsync_Handler), manda o clear pelo canal da GIF e escreve os registradores do vídeo; o Dma_Flush só fecha a lista com um
  CNT e um END onde o gDmaCur aponta. Mas nem todo Gfx_EndFrame é seguido do Dma_Flush: o filme (movie.c) faz o Dma_Flush
  antes, e entre o Gfx_EndFrame e o Dma_Flush seguinte espera mais duas vezes e manda a imagem pelo canal da GIF. Por isso
  a cópia antes só vale com um portão na entrega (a mesma lista, o mesmo gDmaCur, exatamente duas esperas e uma
  transferência pela GIF, sem Dma_ResetBuffers no meio); o que foge disso desfaz a cópia antes e copia como hoje.
- **Copiar antes com a lista anterior em gravação pede duas áreas.** A cópia adiada dos envios de textura materializa da
  sCopia até o fim do trabalho e o BT3_SOMA_MEMO lembra somas por ponteiro dentro dele: com uma área só a cópia antes
  reescreveria o que a gravação ainda lê (o mutante `uma_area`). A garantia deles fica a mesma, com o instante da cópia no
  lugar do da entrega.
- **Desfazer uma cópia que troca ponteiros na própria lista vai de trás para a frente.** O passeio pode visitar o mesmo REF
  duas vezes (um CALL cuja cadeia volta por NEXT deixa o endereço na pilha, e um RET depois volta por ele); a segunda
  visita copia da própria cópia e guarda como origem o endereço da primeira. Desfeita na ordem do passeio, a etiqueta
  ficava apontando para a cópia velha; o sorteio do teste achou pela conferência (a estrutura diferente), e o caso entrou
  fixo (o mutante `ordem`).
- **No teste que move a gravação à mão, o jogo do teste também obedece à regra do jogo.** As cadeias de fora (NEXT e CALL)
  eram reescritas pela lista seguinte com a anterior em gravação, e o passeio da gravação caía: uma cadeia por buffer.
  Um teste que inclui o gs_core.c e chama o Port_GsVif1Chain com `--unresolved-symbols=ignore-all` precisa definir o
  `gGsMainFbp` (o render_post o lê) e compilar com `-no-pie` (os endereços da lista são de 32 bits, como no 360). Um
  mutante que anda pelo lixo cai: o teste trata a queda (SIGSEGV) como falha acusada.

### A conversão no Windows (pacote de PC, 13/11/2026)

- O conversor para Windows sai do Linux sem sudo: `pip install ziglang` num venv e `python -m ziglang cc -target
  x86_64-windows-gnu -mcpu=baseline`, com os mesmos fontes e o mesmo `-std=c89 -O2` do gcc (`conv_windows.sh`). O lld
  exporta as funções globais da DLL sem `__declspec` (`-Wl,--export-all-symbols`), e o `ctypes.CDLL` acha
  `Conv_Formato` como no `.so`. O `unsigned long` de 32 bits do Windows não muda nada: o mesmo código já roda no 360,
  onde o `long` também é de 32 bits.
- Sem `-s`, o executável leva o caminho da pasta de quem compila (o PDB) e o carimbo do PE muda com a pasta: dois
  `conv_tool.exe` dos mesmos fontes saíam diferentes. Com `-s` saem iguais byte a byte em qualquer pasta, o que importa
  porque o `convert_iso.py` grava o SHA-256 do `conv_tool` na marca da ISO (e não vaza o caminho da máquina no pacote).
- A ISO do BT3 convertida no Windows é igual à do Linux byte a byte, menos os 32 bytes da marca com o SHA-256 do
  `conv_tool` usado (o `.exe` e o ELF são programas diferentes; o leitor do 360 só registra esse campo no diário).
  Para provar, trocar esse campo na referência do Linux pelo SHA-256 do `.exe` e comparar o MD5. A do BT4 sai igual
  inteira (a cauda não guarda o conversor).
- O `write_text` do upstream (`extract_bt4.write_catalog`) grava em modo texto: no Windows o `native-roster.tsv` sai com
  `\r\n` e a parte `.001` do BT4 muda (mutante visto falhando: `.001` com MD5 diferente). O `imagem_bt4.py` desfaz a
  troca ao ler (inverso exato), sem mexer no upstream. No `os.open` de arquivo binário, `os.O_BINARY` (só existe no
  Windows); `os.pread`/`os.pwrite` não existem lá: posicionar e ler ou gravar.
- O conv_tool imprime UTF-8 ("números"); fora do modo UTF-8 do Python, o `subprocess` com `text=True` decodifica pela
  página de código do Windows e a conferência da cobertura por expressão regular falharia. Passar `encoding="utf-8"`.
- O Python embutido tem o `python3XX._pth`, que liga o modo isolado: ignora `PYTHONUTF8` e não põe a pasta do script no
  `sys.path`. O `.bat` passa `-X utf8` e os scripts já se põem no `sys.path` sozinhos.
- No Windows o `os.rename` (MoveFileExW sem `MOVEFILE_REPLACE_EXISTING`) recusa destino existente com `FileExistsError`
  e, no mesmo volume, é atômico: serve de `renameat2(RENAME_NOREPLACE)`. O `os.link` do `dividir_imagem.py` funciona no
  NTFS e também recusa destino existente.
- Pela sessão do OpenSSH do Windows o `\\wsl.localhost\...` não aparece (o provedor de rede do WSL é da sessão
  interativa). Para levar uma ISO do WSL ao Windows: `wsl.exe -d Ubuntu-24.04 -- cp ... /mnt/c/...`.
- Tempos no Windows do mantenedor (SSD, ISO no mesmo disco): BT3 em 66 s, BT4 `--teste` em 85 s, contra uns 6 min do
  BT3 no Linux de trabalho.
- **Promover uma receita de teste a normal é lista explícita, não regra** (1.2.0, decisão 40). As cinco entradas
  (`LIBERADAS_TESTE` no censo) passam pela receita _teste no modo normal e voltam `convertido`; o resto da base segue
  recusando. O que contava "cinco pendências" (`teste_imagem_bt4.py`, `banco_imagem_bt4.py`) passou a rodar com a lista
  vazia (`liberadas=frozenset()`), senão a base deixava de ser vista recusando. A prova de host usa um conversor falso
  e três mutantes (lista aceitando tudo, modo normal sem a lista, passar sem a receita converter), em
  `teste_liberadas_bt4.py`; a imagem inteira normal só se prova com a ISO.

### Modificadas, selo e partes da ISO (4/11/2026)

- A PT-BR tem 64 KiB além do volume ISO 9660 declarado. Conferir que o volume cabe na imagem, usar o volume como
  limite dos arquivos e preservar a cauda externa. Exigir igualdade entre tamanho físico e volume recusou a
  primeira tentativa antes de alcançar os formatos. Isso não autoriza referências de arquivo fora do volume.
- Oito erros de conversão da PT-BR eram cópias do mesmo pacote, não oito variantes dos formatos esperados:
  MD5 `176976160773ea1ff81706025f6b4b0f`, 3.023.136 bytes. Conferir igualdade dos conteúdos e os leitores antes de
  relaxar contagens. A investigação posterior com os leitores reais está em "PT-BR intacta: conferir a premissa antes da conversão", abaixo.
- O primeiro ensaio de partes achou a assinatura truncada por um `memcpy` com 13 em vez de 14 bytes. O teste deve
  abrir o manifesto que o próprio produtor gravou, além de testar planejamento e arquivos individuais.
- Depois da pré-conferência integral, contar interseções de cada leitura contra todas as anteriores superconta
  índices lidos pela terceira vez. A simulação mantém a união dos intervalos, com posições e contadores de 64 bits.
  Exigir que bytes lidos menos repetidos fechem exatamente no tamanho da origem, e sabotar também o registro.
- O cruzador da PPC não pode gerar o executável de referência do selo. `HOST_CC` compila o `conv_tool` que entra
  na procedência; `CC` compila o adaptador sob ensaio. A simulação PPC precisa de `_FILE_OFFSET_BITS=64` para arquivos
  acima de 2 GiB, mesmo usando posições de 64 bits na interface C.
- O setor de sistema usado para conferir o espaço da marca v5 não é um índice imutável. Guardá-lo no cache dos
  índices fez a primeira releitura integral aprovar o hash e depois recusar o próprio selo, comparando a marca
  com os zeros da origem. Ler esse setor sem cache e conferir o selo separadamente, como já se faz para v4.
- Mudar uma frase pode trocar o primeiro erro de um mutante de fonte: a primeira proposta sem vírgula só chegava
  à guarda estática dos glifos. Conservar pontuação usada no texto e exigir a acusação efetiva, sem contar apenas
  o código de saída. A prova de desenho voltou a acusar todos os treze mutantes pelo motivo previsto.

- Uma prova integral do leitor com a USA não cobre a marca v5 nem o volume de uma modificada. `teste_iso.sh`
  aceita `DADOS` como os roteiros: referências privadas cruas, convertidas pelo próprio ensaio e comparadas
  com a ISO única e o conjunto em partes. Conferir também que byte de conteúdo e marca adulterados em cópias
  fazem o ensaio falhar. O controle com entradas restauradas nunca prova aceitação da PT-BR intacta.

### PT-BR intacta: conferir a premissa antes da conversão (4/11/2026)

- `7z` escolhe o UDF da PT-BR, cujos nomes são minúsculos ou mistos. O comando de extração do port, com filtros
  `DATA BIN SLUS_216.78`, terminou com sucesso sem extrair arquivo algum. Para investigar essa imagem, extrair
  as regiões do `convert_iso.inventario` (ISO9660 e AFS), conservando os nomes do port; conferir o número de
  arquivos e os dois executáveis. O SHA256 do AFS1 extraído pelo UDF e lido pelo ISO9660 foi idêntico, portanto
  a falha em Opções não veio da escolha do sistema de arquivos. Não alterar os dados compartilhados.
- Uma linha `tela 62` só confirma a troca do modo. `Option_Init` ainda não terminou. A PT-BR crua chegou a essa
  linha e caiu em `Res_RelocateOffsets`, chamado pelo `OPT_RES(14)`. Exigir o fim do roteiro e a inicialização
  concluída antes de dizer que o menu abriu. A x86 instrumentada repetiu a queda. Para guardar seu rastreio,
  o gdb chamou `exit(139)` depois do sinal, acionando o `atexit`; isso é diagnóstico de falha, nunca aprovação.
- 03358..03383 ficam depois das 161 vagas do elenco. Nessa faixa, a tabela do conversor se refere a modelos
  extras de golpes e a atores de Shenlong. Calcular o id por `índice + 1`, depois usar `BTL_FILE_OBJECT` no
  `BtlLoad_StepObject`, em vez de tentar escolher supostos personagens 193..196 na seleção. A sonda
  `sondar_tabela_modelo.gdb` chama o `BObjFile_GetEntry` real, sem criar objetos: nos sete arquivos da PT-BR,
  a entrada 3 aponta exatamente ao fim do arquivo. A sonda não prova a alcançabilidade de cada golpe.

### Dublagens: inventário, contagem e mídia (4/11/2026)

- Conferir as 3.366 entradas individualmente, sem parar na primeira recusa. A Latino apresentou 86 e a BR BETA2
  156 recusas distintas no primeiro censo. Um executável USA intacto não prova os formatos dos recursos; não
  classificar todas as falhas de tabela, costura, lábio ou recompressão como corrupção antes de ler seus consumidores.
- A BR acrescenta AFS1/03399. O id global seguinte já é AFS2/00000: `File_OpenById` e `File_StartAdxById` usam
  `FILE_PT2_FIRST_ID=0xD48`. Validar e preservar a entrada extra; não deslocar a faixa de vozes nem ampliar
  automaticamente contagens em todas as partições.
- O pacote 00004 da Latino tem 23 entradas, com doze avisos de outros idiomas depois das posições que os leitores
  USA usam. A folha dos ícones continua na entrada 8 e tem o mesmo formato. Conferir a folha, os avisos extras e os
  limites, em vez de retirar a conferência estrutural para aceitar qualquer contagem.
- O núcleo e o PC aceitam posições de 64 bits, mas o adaptador do console recebe origem em arquivo único FATX.
  Recusar tamanho acima de 0xFFFFFFFF antes da pré-conferência, com orientação para converter no PC e levar partes.
  O teste precisa exercer esse ramo no host, cujo sistema de arquivos permite abrir a Latino inteira.

- `IC_TAMANHO` já é a constante histórica do tamanho da USA. O novo retorno do adaptador chama-se
  `IC_ORIGEM_GRANDE`, sem reutilizar o nome da macro; a primeira compilação da PPC acusou essa colisão.
- Ao sabotar a contagem de um pacote, conservar um fim de tabela coerente se a intenção é alcançar a guarda de
  contagem: trocar 23 por 22 sozinho fez a validação da cauda acusar primeiro os últimos avisos. O negativo final
  também move o novo sentinela para o fim da cópia e exige a mensagem de contagem 22.


### Dublagens: tabelas compactas e origem dos verificadores (4/11/2026, noite)

- `roteiros.sh` exportava BT3_DATA, mas `roteiros.py confere` e a memória por tela conservavam o argumento
  padrão `gamedata`. Com outra ISO, isso trocava seções válidas por nomes `@0x...` e acusava ganchos ausentes.
  Passar DADOS explicitamente aos dois. O mesmo registro da BR passa com seus dados e falha com os da USA.
- MPACK_AT não consulta o deslocamento seguinte: uma tabela compacta pode não ter sentinela. A Latino usa
  esse caso em 00452, 00473 e num subpacote das Opções. Não generalizar para BObjFile_GetEntry, que compara
  os dois índices. A função da tabela compacta só atende os leitores MPACK.
- Nos primeiros BPE de 00452/00473, rawSize coincide com o fim externo e supera a expansão real. Bpe_Decode termina
  por packSize; exigir saída exatamente igual à reserva recusava conteúdo que o jogo usa. Validar o formato
  nos bytes efetivamente produzidos e preservar a reserva. O `conv_tool` também precisa usar esse tamanho
  efetivo ao validar o rastreio. Nunca permitir expansão além da reserva nem validar números na cauda não produzida.
- Duelo e Torneio da Latino declaram 30, mas os leitores só usam 27 e os três índices extras são zero. Essa
  variante exige o fim antigo correto e índices extras vazios; não basta aumentar o máximo de Conv_Tabela.
- Um negativo de Conv_Arquivo precisa conservar um nome reconhecido pela tabela: um rótulo inventado recebe
  0 (sem conversor) e não alcança a guarda que se pretende testar. Usar o nome real e estragar apenas a cópia.
- Não promover os marcadores fixos 00923/00921 do roteiro Duelo a cobertura de qualquer grade modificada.
  A BR terminou a luta e deu as mesmas imagens, mas esses marcadores não provaram os retratos exigidos.
  Investigar a seleção e o bloco vivo, sem dispensar a comparação por ela ter dado ambiguidade.
- `memdiff.pelo_formato` recebe `de` antes de `original` e `convertido`. Passar as referências por nome:
  a chamada posicional do teste de menus pôs os bytes originais em `de` e abortou com TypeError, depois
  de conferir os 690 arquivos USA. Essa interrupção não é divergência do conversor nem teste aprovado.
  Exigir também a memória íntegra conforme e as cópias crua e adulterada reprovadas antes de retomar a rodada.


### Dublagens: julgar a rodada e seguir os deslocamentos (retomada de 4/11)

- O serviço r3 saiu com 0 embora os dois `roteiros.sh` saíssem com 1. O serviço apenas coletava
  evidências. Julgar cada código da tabela; os 9/9 PPM do Duelo não aprovam as marcas de memória.
  Opções passou nas duas ISOs depois de passar DADOS ao verificador.
- A grade da modificada pode mudar tanto a posição dos marcadores como a quantidade de linhas.
  `ChrGrid_MoveUp` salta células vazias à direita. Conferir as células reais e escrever o percurso
  correspondente, conservando o requisito de cada retrato vivo; não retirar a marca que reprovou.
- `ObjSeam_Transform/Draw` somam seamOfs ao modelo, independentemente do fim das malhas. A igualdade
  desses pontos era uma observação da USA, não uma regra do leitor. Preservar a lacuna, recusar
  sobreposição e conferir limites por divisão antes de multiplicar contagens. Isso não explica
  conteúdo desconhecido depois da costura: sete casos continuam recusados em outra posição.
- A tabela externa de 00463 Latino declara 28, mas CharRef só pede a seção 1, com o fim em 2 e o
  restante zerado. Reconhecer essa variante também na conversão antecipada dos BPE, conservando
  os índices. Converter só o cabeçalho faria o passo seguinte percorrer as 28 seções inexistentes.
- Sondas do roteiro precisam de cartão vazio: reutilizar a pasta de saves transforma o New Game
  em Continue e dá uma espera falsa por McFlow 10. Os percursos desta retomada só foram considerados
  concluídos depois de repetir com a pasta privada de cartão removida. Uma tentativa de breakpoint
  sobre `diz` foi ineficaz por inlining e não prova o personagem no marcador; a prova é a memória
  comparada na rodada oficial, que segue pendente.

### Dublagens: GSDT compartilhado e palavras sem operando (5/11/2026)

- `GscTask_NextOperand` ignora o tipo declarado e devolve o endereço calculado por
  `GscTask_PeekOperand`. Inteiro e float podem compartilhar a mesma palavra, pois ambos
  precisam da troca u32. A exclusividade observada na USA não é regra do leitor. Não retirar
  a recusa entre número e cadeia, nem os limites do índice e das cadeias.
- O GSDT também contém palavras não nulas sem operando. Conservar esses bytes, em vez de
  exigir zeros ou inferir um tipo. As cadeias ainda reservam suas palavras e não podem ter
  operandos dentro delas. Os handlers da luta não chamam `Gsc_GetString` para percorrer arrays.
- Uma sonda deve ligar os leitores reais, e comparar posição relativa e valor, além do
  conversor. `teste_dublagens_gsc.py` cobre os 100 arquivos das duas ISOs e vê o comparador
  independente falhar com cabeçalho, valor e palavra sem leitor adulterados. A opção PPC
  também sabota um valor realmente lido; só pode ser executada pela vez do emulador.

### Dublagens: limites dos textos do Ultimate Battle (5/11/2026)

- DP 4 não indexa uma tabela de quatro regras: `MisSel_Draw` usa a linha `0x156 + dp`,
  e o switch de `UbTeamSel_Init` só habilita DP nos casos 1, 2 e 3. Exigir que a linha
  exista, sem supor que 3 seja o maior valor possível. Na BR há 350 linhas e sete missões
  com DP 4. A x86 crua da missão 22 confirmou DP 4, flags/dpMax/dpLevel zero, vitória e save.
- Não classificar como descarte os bytes após um sentinela MPACK sem seguir os índices
  internos. No Disc Fusion BR, o sentinela externo continua em 1.570.304, mas a expansão
  tem 1.572.192 bytes. A seção 12 de textos cresceu exatamente 1.888 bytes. `MPACK_AT`
  usa seu início, e a tabela interna alcança essa extensão. Converter a última seção
  até o fim real, conservando o sentinela externo, e validar os textos inteiros.
- A sonda crua deve criar a pasta privada de trabalho antes de iniciar o jogo. Uma
  `BT3_SAVES` sob um pai inexistente levou o boot a McFlow 17, sem sequer chegar à missão.
  Repetir com o diretório criado e cartão novo; isso não é defeito do pacote do modo.
- A r4 aprovou os dois retratos do Duelo depois dos percursos específicos. Suas falhas
  restantes são outras: reserva BPE de Evolution Latino fora do conteúdo marcado,
  buffer 0x20800 de Referência BR fora da lista de telas e sete cópias ShenWish por
  `ShenList_Fill` em posições diferentes das da USA. Conservar dumps e os executáveis
  usados antes da próxima build. Não ampliar exceções só para obter saída zero.

### Dublagens: recusa seguinte e índices compartilhados das bocas (5/11/2026)

- A r5 parou no teste de limites porque ele ainda exigia a recusa BR em 00451,
  corrigida no commit anterior. O adaptador recusou 00681 com o retorno esperado 4;
  foi a expectativa antiga do verificador que falhou. O teste de AFS/FATX deve
  conferir o retorno, o contexto do formato e a limpeza do destino. A primeira
  recusa exata e sua igualdade PC/PPC são conferidas pelo ensaio dos instaladores
  contra o censo atual. Rever os dois ao resolver a primeira recusa de uma ISO.
- `BtlScript_GetFile8Entry` não compara dois índices nem consulta o próximo. Na BR,
  00681 e 00731 repetem o início 0x500 nas entradas 81..300, depois de inícios maiores.
  Conservar os ids e converter cada faixa física distinta uma vez. Ordenar apenas
  uma cópia dos inícios para conferir as fronteiras; não relaxar `Conv_Tabela` dos
  modelos, cujo leitor é diferente. A sonda dos 300 arquivos das três ISOs compara
  os ponteiros pelo leitor real x86/PPC e todas as chaves, sem provar um episódio
  inteiro. Verificadores vistos falhando com índices, chaves e bytes adulterados.
- Não tratar uma assinatura deslocada como cauda sem leitor antes de seguir o
  consumidor. Em 01474 Latino, a entrada 53 começa com 20 zeros e só então `LIPS`;
  o leitor atual vê contagem zero em +8. Isso não autoriza mover a assinatura,
  restaurar a USA ou declarar queda. A recusa permanece até uma prova dirigida.


### Dublagens: julgar recursos alcançados e espaço BPE (5/11/2026, r6)

- A r6 chegou ao fim, mas reprovou História nas duas ISOs, Missão 22 BR e
  Disc Fusion BR. Julgar cada rede: História teve 14/14 imagens, rastro e luta
  iguais, porém mapa e memória reprovados. Missão/Disc Fusion só têm imagens
  iguais até a carga dos recursos recusados; não usar esse prefixo como aceite.
- A ambiguidade do diálogo de save não é dado quebrado: os conteúdos 460 s4 e
  473 s2 das dublagens são semelhantes, mas não idênticos. A regra de metade
  dos trechos de memória casa ambos com o mesmo bloco. Não escolher o primeiro
  nem ampliar classes de memória. Conservar dumps e executáveis da rodada.
- A recusa de recompressão também não prova formato inválido. Os cinco BPE BR
  00791/00795/00838/00839/00858 cabem ao variar a divisão dos blocos e a reserva
  de códigos da gramática. Tentar a receita histórica primeiro para manter os
  bytes USA; cada alternativa ainda precisa expandir inteira e coincidir com
  a conversão do conteúdo. Não mover entradas nem truncar o fluxo.
- `Snd_SetupBank` e `bank_parts` delimitam a sequência por endOfs, sem incluir
  bytes posteriores. Oito bancos das duas ISOs têm cauda física não nula.
  Conferir a tabela até o fim declarado e preservar a cauda, sem estender
  essa regra aos modelos ou aos índices internos de textos.
- Uma sonda que liga `snd.c` na x86 de 32 bits precisa também de `-DPORT`:
  sem isso, `dma.h` pede inteiro TI de 128 bits que esse alvo não oferece.
  A tentativa anterior não compilou e não constitui prova do leitor.

### Dublagens: diagnósticos da busca por partes (5/11/2026, revisão)

- Uma recusa do manifesto pode ser apagada antes mesmo do laço de `*.iso`:
  a tentativa do nome público único também precisa conservar o motivo e o
  caminho mais informativos. O teste com só `.idx` e `.000` de outra região
  mostrou primeiro resultado 3 e depois a falha, resultado 2. Não basta
  testar partes compatíveis nem deixar outra ISO na pasta.
- A versão esperada da marca depende da posição: 4 no AFS0 da USA, 5 no
  setor de sistema da modificada. Conferir a própria linha do diagnóstico,
  incluindo marca ausente zerada e bytes desconhecidos, além do retorno.
- A caixa pública não deve mandar ler um log desligado por padrão. A frase
  proposta orienta conferir a origem e o armazenamento. O teste de textos
  recusa uma cópia que restaure a orientação antiga para `bt3xbx.log`.

### Dublagens: lábios vazios e restos das animações (5/11/2026, r8)

- Assinatura deslocada não exige mover o recurso: o leitor usa o início
  registrado. Count zero no lábio ainda lê `keys[-1].frame`, em +0x0C,
  depois volta ao repouso sem percorrer chaves. Converter esse u16, provar
  a leitura com valor não nulo e preservar o restante; contagens que
  ultrapassam a entrada continuam recusadas. Isso resolveu 01498 Latino,
  mas não 01474, que depois encontra 164 chaves fora da entrada 60.
- As lacunas e caudas de uma animação não são trilhas implícitas. Seguir
  os 71 inícios e as contagens de eventos, volumes e chaves. Os 26 modelos
  com essa recusa passaram, sem mudar os números ou a ordem das chaves.
- O file[1] usa BObjFile_GetEntry e Bpe_Decode: a cauda externa não aumenta
  packSize nem a expansão. A BR 02241 tem 2.113 bytes após o fim declarado,
  preservados. Não extrapolar essa conclusão para o file[0] ou file[2].
- A sonda de lábios precisa do auxiliar Vec4_Set também no retorno ao
  repouso, além das tabelas de conversa referenciadas por outros ramos.
  O controle USA 02756 é traje ausente de 64 bytes, não modelo de 252
  entradas. Usar controles existentes, sem promover falha da sonda a
  corrupção dos dados. As primeiras tentativas incompletas não valem.
- O leitor independente de menus exige rawSize positivo. Animações têm
  BPE vazios de rawSize 0, packSize 6 e gramática identidade. Conferir
  esse caso exato e o decodificador real, sem enfraquecer o teste de menus.


### Dublagens: o próximo índice não limita as chaves (5/11/2026, r9)

- `BObjFile_GetEntry` só compara o par de índices para distinguir NULL.
  `BtlObj_SetSubState` e `BObjFace_StepLipData` leem pelo count. Uma faixa
  pode atravessar o início de outra sem sair do arquivo. As 164 chaves
  da Latino 01474 não eram prova de corrupção: cabem na área de lábios.
  Não mover assinaturas ou reparar contagens para fazer o recurso caber.
- Chaves compartilhadas podem cobrir o count de outra entrada. Primeiro
  guardar todas as contagens cruas, depois trocar a união dos campos u16
  uma vez. Conferir o mapa de bits também, pois nele não há largura para
  distinguir uma segunda troca. Não aplicar a regra a outros formatos.
- A cauda externa de file[0]/file[2] não pertence a entrada alguma. Validar
  o sentinela e preservar esses bytes, mantendo estritas as tabelas dos
  recursos internos. Na BR 02242 isso apenas alcançou a recusa seguinte,
  da câmera; não resolveu a Missão 22. O mesmo vale para novos sintomas
  em modelos antes recusados pela cauda. Não contabilizar uma troca de
  diagnóstico como arquivo aceito.
- O teste de slots usa a ferramenta r8 para comparar os recursos que não
  mudaram, sobre uma cópia privada com lábios zerados e sem cauda. Só a
  área de lábios, os índices e a cauda têm comparação independente nova.
  Não atribuir independência a todos os formatos de modelo. Os leitores
  reais conferem os 200 índices de lábios e as chaves, mas não demonstram
  todas as falas em jogo ou a alcançabilidade de cada técnica.

- O primeiro censo r9 encontrou 13 recusas novas por uma guarda de
  alinhamento indevida. `BObjFile_GetEntry` faz `offset >> 2 << 2`,
  inclusive quando o índice termina em 2. Nesses modelos, o lábio lido
  tem count zero, e o LIPS dois bytes depois não autoriza mover o ponteiro.
  Arredondar como o consumidor antes de coletar os campos; repetir o
  censo completo e incluir os 13 controles nos leitores. A tentativa
  intermediária não conta como regressão aprovada. Os formatos anteriores
  aos lábios continuam comparados à referência, sem alegar que esta
  correção resolva todos os recursos desalinhados dos modelos.

- Em ctypes, guardar `marcas.raw` uma vez antes de percorrer seus bits.
  Acessar a propriedade dentro de cada iteração copia o vetor inteiro a
  cada byte conferido. A primeira execução ampliada foi encerrada por essa
  lentidão; a prova nativa foi refeita inteira após corrigir o verificador.

### Dublagens: tamanho da chave e bytes efetivamente lidos (5/11/2026, r10)

- BR 02172/02242 têm 34 chaves no último canal de câmera, com os três
  campos lidos da última presentes e 16 bytes opacos faltando depois.
  `DemoCam_EvalAnim` só lê flags/time/value nos primeiros 12 bytes, com
  passo 0x20. O tamanho da struct inteira não é o mínimo da última
  leitura. A sonda x86 chama o fixup e a avaliação reais, com guarda de
  memória imediatamente após o recurso; não preencher o final com zeros
  para fazer essa prova. Converter somente os três campos da última
  incompleta, preservar a receita USA das completas e testar a falta de
  um byte lido. Esta regra não se aplica aos lábios ou a outras structs.
- A Latino 02242 possui uma câmera válida, mas o arquivo inteiro ainda
  é recusado pela tabela de efeitos. O primeiro ensaio nativo parou ao
  tentar usá-lo como controle aceito. Usar um controle inteiro realmente
  aceito pela versão anterior; não transformar uma mudança de diagnóstico
  em arquivo resolvido. A prova foi refeita inteira com a Latino 01482.
- Os primeiros slots curtos são diferentes da câmera: Latino 01514 já
  não tem o cabeçalho do lábio 252; BR 01490 não tem os de 251/252.
  O jogo dispõe de reservas maiores que o arquivo. A sonda de limites
  não prova uma queda da x86 crua nem autoriza completar o arquivo ou
  preservar números crus que possam ser lidos. Manter a recusa e seguir
  os consumidores e a inicialização da reserva.


### Dublagens: fim declarado e bytes realmente lidos (5/11/2026, r11)

- O sentinela do modelo completo pode incluir enchimento ausente sem
  faltar nenhum campo de lábio. BObjFile_GetEntry só compara o último par;
  os leitores de lábio seguem count. Conservar o sentinela original e
  validar todos os inícios e campos nos bytes presentes, sem acrescentar
  dados nem usar a reserva maior como substituto da origem. A exceção
  não vale automaticamente para efeitos ou tabelas internas.
- Vinte e um slots tinham os lábios presentes, mas só doze converteram
  inteiros: nove escondiam outra recusa de VIF, tabela ou textura. O ensaio
  completo precisa da referência de todos os recursos. A primeira prova
  parou em BR 01765 por VIF; não contar esse arquivo como aceito porque
  seu lábio isolado é válido. USA 01482 também é efeitos, não modelo:
  usar USA 01473/01483 como controles desta sonda.
- Uma página de guarda exige alinhamento. Nos modelos com tamanho ímpar,
  arredondar a quatro e envenenar os até três bytes adicionais, deixando
  esse limite explícito. O negativo que retira a última chave termina
  alinhado, exatamente junto à página inacessível, e deve receber SIGSEGV
  pela função real, com core desativado.
- Uma guarda de fim maior que o arquivo deixa de ser negativa nesse
  formato quando só falta enchimento. Sabotar campo lido, início ou ordem
  para testar a regra atual. Latino 01695/01699 têm início no fim físico,
  mas falta o cabeçalho: exigir essa causa, sem pedir a mensagem de início
  fora dos bytes. As execuções com expectativa incorreta param e não
  substituem a rodada inteira corrigida.

### Dublagens: tabela compacta dos efeitos e bits indiretos (6/11/2026, r12)

- O N=11 dos efeitos do personagem não obriga a existir um sentinela.
  Há tabelas de 0x30 com os índices 10/11 zerados e a palavra seguinte já
  pertencendo ao bloco de bits. Os leitores MPACK só usam o início pedido.
  Não generalizar para BObjFile_GetEntry, que compara dois índices.
- Seguir a leitura inteira dos bits: TestCharPackBit consulta a entrada 1
  duas vezes. A segunda usa o deslocamento em +4 do bloco. Exigir zero
  nessa variante antes de usar a palavra inicial como máscara. A prova
  inclui o deslocamento adulterado, além dos três bits dos recursos
  ausentes e das quatro combinações de tipos de rajada em EftChar_Init.
- Dezesseis candidatos tinham a tabela externa dessa variante, mas só
  sete converteram inteiros. O primeiro ensaio parou na Latino 02132,
  cujo conjunto de emissores tem outra tabela recusada. A execução nativa
  completa é pacotes-nativo3.log; os nove candidatos restantes precisam
  continuar recusados. Uma troca de diagnóstico não resolve o arquivo.
- Uma referência com tabela canônica só confere os recursos anteriores.
  Interpretar independentemente os índices originais, bits e caudas, sem
  atribuir independência aos demais formatos. Os gerenciadores registrados
  pela sonda não são partículas executadas nem cobertura de todas as técnicas.

### Dublagens: distinguir início ativo de limite não consumido (6/11/2026, r13)

- Os gerenciadores de técnicas leem três pares de índices das câmeras,
  não N câmeras. Em 03002 BR, o quinto índice inválido não é consumido.
  Em cinco outros arquivos BR, o limite seguinte antigo não impede a
  leitura da câmera presente depois do fim interno. Seguir os campos
  até o fim externo presente, somente na variante de oito recursos com
  os posteriores desativados. Não usar a reserva de heap como origem.
- A cauda do pacote não pode ser marcada como opaca antes de converter
  a câmera que a ocupa. Adiar a marcação e preservar só o que sobrou.
  Guardar os índices crus antes de trocar a tabela: a igualdade usa os
  bits baixos originais, o arredondamento só vale para o ponteiro.
- Um negativo que iguala o segundo índice ao terceiro pode apenas mudar
  o espaço da técnica que seleciona a mesma câmera, sem criar início
  inválido. O primeiro ensaio nativo parou por essa expectativa errada.
  Usar início ativo além do fim, não o próprio valor do sentinela antigo.
  A terceira execução nativa inteira é a válida, com o comparador de
  avaliação também visto recusando chave adulterada. Os três candidatos
  sem campos presentes continuam recusados; não contar diagnóstico novo
  como conversão resolvida.


### Dublagens: recusas encadeadas e limites físicos (6/11/2026, r14)

- Corrigir só o sentinela de BR 01782 revelou N=0 na sub 3; tratá-la
  como tabela inválida escondia o cabeçalho vazio que LoadSet lê no
  próprio pacote. Depois apareceu a câmera na cauda. Investigar as três
  recusas antes de contar um arquivo resolvido. A prova usa a origem
  intacta; as normalizações só fornecem a referência dos outros recursos.
- Passar o fim físico a todas as câmeras de oito recursos ampliou a
  regra indevidamente: o censo preliminar aceitou Latino 02222 e o teste
  anterior o acusou. O ensaio foi reprovado. Restringir a extensão à
  forma de câmera única no segundo espaço, com todos os limites finais
  iguais e os recursos posteriores desativados. A rodada nativa completa
  refeita mantém 02222/02642 Latino e 02032 BR recusadas. Não transformar
  um diagnóstico novo ou uma guarda mais larga em prova de conversão.
- Sondas com as structs do jogo usam os tipos de port_compat.h, inclusive
  u64 de 64 bits. Esse header também redireciona malloc para Port_Malloc;
  numa sonda isolada com a libc comum, desfazer somente esse redirecionamento
  no header gerado da sonda. A primeira ligação dos gerenciadores falhou
  por essa dependência; a execução inteira foi refeita após a correção.
- O sentinela além do fim só era enchimento no conjunto BR 01782. Nos
  dois 02132, a última chave começa já fora do conjunto. São casos
  distintos; a regra dos arcos não permite lê-la do próximo recurso.


### Dublagens: preservar a receita quando a câmera já cabe (6/11/2026, r15)

- A r14 oficial parou no comparador integral de BR 02242. A forma de
  câmera única no segundo espaço também aparece nesse controle antigo:
  ampliar sempre até o fim físico transformou a última chave curta em
  completa e trocou oito bytes que a referência preservava. Houve
  diferenças em 0x9D07C..0x9D07F e 0x9D084..0x9D087, sem falta de cobertura.
  Não atualizar a referência para acomodar essa regressão.
- Antes de ampliar, conferir sem mutação se cabeçalho, pose, tabela de
  canais e os três campos lidos de cada chave já cabem no limite interno.
  Se couberem, conservar o limite e a receita anteriores. Em BR 02242 o
  último campo termina em 0x9D07C, antes de 0x9D080; a cauda não precisa
  participar. BR 01782 ainda exige extensão: quatro canais ultrapassam
  o fim interno 0xBD0D0, com campos presentes até 0xBF06C no arquivo.
- A seleção do limite não substitui a validação de Conv_Camera. Manter
  a forma delimitada da r14 e conferir todos os campos contra o limite
  escolhido. Os testes antigos de câmeras, índices e pacotes precisam
  continuar passando junto da sonda nova. A r14 não executou as etapas
  posteriores à falha; as provas integrais anteriores continuam sendo r13.


### Dublagens: retorno de índice e cabeçalhos ausentes (6/11/2026, r16)

- Latino 01765/01769 não têm a tabela quebrada só porque o índice 226
  volta ao 222. BObjFile_GetEntry só compara o par para reconhecer NULL,
  e os campos lidos cabem. Exigir ordem nos recursos anteriores e limites
  físicos em todos os lábios; preservar os índices e trocar a união dos
  campos uma vez. Não aplicar isso às tabelas que delimitam pelo próximo
  índice. A prova atualizada falhou antes da correção e passou depois em
  44 arquivos, com referências anteriores e cópias adulteradas.
- Uma recusa do conversor e uma queda da sonda ao imprimir chaves não
  demonstram uma queda no leitor do jogo. Exigir o SIGSEGV dentro da
  função real e conferir entrada, ponteiro e tamanho. Nas primeiras
  recusas, Latino 01514 e BR 01490, BtlObj_SetSubState cai lendo count
  em +8 além do arquivo. O mesmo foi demonstrado em 20 arquivos, usando
  os tipos de port_compat.h e o redirecionamento de malloc desfeito só
  na sonda. Os outros 15 ensaios exploratórios não provam esse resultado.
- Essas entradas pertencem à segunda língua, escolhida pela máscara 1 de
  gSaveData->flags em BtlObj_BindTables. A sonda força o uso do recurso:
  não demonstra que um diálogo comum pede aquele índice, nem permite
  dispensar a língua, completar zeros ou usar a reserva de heap. Uma
  visão com troca só dos campos presentes serve ao diagnóstico PPC e
  não constitui conversão integral ou aprovação da ISO.

### Dublagens: contagem declarada e salto da última chave (6/11/2026, r17)

- Em BR 02309, buf[0] é 251, mas os índices até buf[253] existem na
  tabela de 0x400 bytes. BObjFile_GetEntry não consulta a contagem, e
  BtlObj_BindTables usa índices fixos até 252. Não reduzir o percurso a
  251 nem corrigir a origem para 252: validar todos os índices presentes
  e conservar a palavra original. A exceção só vale nessa forma do
  modelo, sem relaxar as tabelas internas. O teste atualizado falhou na
  versão anterior e passou nativamente em 45 arquivos após a correção.
- A guarda de uma página após o arquivo não cobre uma leitura que salta
  count registros de quatro bytes. Um count u16 pode saltar 256 KiB e
  alcançar outro mapeamento. Reservar toda essa faixa inacessível e
  exigir a queda no campo lido da função real, com índice e ponteiro
  conferidos. Queda na impressão da sonda não comprova queda no jogo.
- A r16 demonstrou 20 contagens ausentes; a sonda ampliada também
  demonstrou 13 últimas chaves ausentes nativamente, com controles e
  mutantes. Não confundir esse uso dirigido com a chamada automática
  numa luta. A visão PPC não pode acrescentar bytes nem restaurar USA;
  trocar só os campos presentes permite testar a mesma ausência.

### Dublagens: cauda da cadeia da boca (6/11/2026, r18)

- BR 02623/02624/02627/02628 não têm um pacote inválido só porque há
  bytes não nulos após end. O pacote da entrada 4 termina em 0x46FB0,
  antes do próximo índice em 0x49250. MdlTex_RebaseChain(1) para em end;
  o desenho escolhe o início pelo índice da boca e o DMA ret retorna
  após QWC. Preservar os 8.864 bytes seguintes, sem converter outra
  cadeia nem mudar os limites das malhas ou das texturas.
- O controle USA 02623 não tem cadeia de boca. A primeira versão do
  teste parou ao pressupor que ela existia; esse ensaio não valia como
  falha anterior da correção. O teste corrigido usa USA/Latino 01473 e
  falhou precisamente na recusa de BR 02623 antes da mudança. Depois
  passou nos seis arquivos, com comparação integral, mapas, negativos
  e rebase real com guarda. Uma entrada USA adulterada também o fez
  falhar. Não contar somente o desaparecimento da primeira mensagem:
  o censo deve demonstrar que os quatro arquivos convertem inteiros.

### Dublagens: caudas de texturas e controles antigos (6/11/2026, r19)

- As entradas 12..17 de file[0] podem conter bytes não nulos depois da
  tabela e do último pacote referenciado. Res_RelocateOffsets percorre
  count e entOfs; TexFile_UploadAll segue os pares ofs/size. Preservar
  essa cauda como bytes, conservando os limites da entrada. As lacunas
  anteriores continuam exigindo zeros; DIRECT, tamanho, tabela e rosto
  da HUD mantêm as verificações. O ensaio anterior recusou BR 01603
  precisamente nessa cauda. A r19 passou em dez arquivos, 20 recursos,
  mapas bytes/bits, relocação e envio reais x86/PPC com guarda, incluindo
  cópias sabotadas. O registro do DMA não executa GPU nem prova uma luta.
- Atualizar também os negativos de outras famílias quando uma recusa
  conhecida passa a ter suporte. A r19 parou em fins porque BR
  02454/02457/02458 ainda eram esperadas como recusadas por textura.
  Esses controles agora exigem aceitação e mapas iguais; a prova
  integral fica no teste específico de texturas. O teste corrigido
  passou nativamente e recusou uma cópia BR 02454 com DIRECT sabotado,
  saída 1. Não retirar o controle sem substituir sua expectativa.
- Ao copiar uma rodada, conferir também os arquivos de entrada privados
  lidos pelos scripts. A r19 não tinha novas-entradas.json, exigido por
  ppc-entradas.py; teria parado mais adiante. Gerar a lista da referência
  preservada e acrescentar as oito novas entradas BR sem duplicatas.


### Dublagens: sentinela por palavra nas malhas (6/11/2026, r21)

- Não confundir o sentinela do rebase com uma etiqueta DMA executada.
  Nas quatro malhas BR 01765/01769/02415/02419, ret/QWC termina antes
  do quadword final. MdlTex_RebaseChain(0) procura a palavra 0x70000000,
  que aparece na segunda ou terceira posição, após NOP/MSCNT. Preservar
  QWC, next e as palavras; não mover o sentinela para imitar a USA.
- Normalizar só a primeira ocorrência revelou outras cinco no mesmo
  modelo. Conferir todos os registros e o arquivo inteiro antes de
  contar uma recusa resolvida. As 22 variantes dos quatro arquivos
  passaram nativamente com mapas e rebase real; PPC fica para a rodada.
  A referência r20 normalizada só fornece os recursos que não mudaram.
- Manter a exceção na lista de malhas: boca e cenário têm outros
  chamadores e não foram demonstrados com essa variante. O teste inclui
  boca adulterada, palavras desconhecidas, sentinela retirado, QWC e next
  ruins. A cópia sem sentinela fez o verificador inteiro falhar, saída 1.
  Fins agora exige aceitação dos quatro modelos, em vez da recusa antiga.
- Apagar ensaios na ext4 do WSL libera blocos internos, mas pode não
  diminuir o arquivo virtual no C:. Conferir também o df de /mnt/c antes
  da rodada grande, sem inferir seus 40 GiB livres pelo df de /home.


### Dublagens: limites antigos das câmeras e negativos ativos (7/11/2026, r22)

- Um fim interno maior que a origem não prova chave ausente. Nos nove
  novos casos de câmeras, os três pares selecionam campos presentes,
  ou nenhum recurso em BR 02152. Seguir GetCharPackEntry e os dois
  gerenciadores; preservar os índices e limitar só a visão local aos
  bytes físicos. BR 02632 tem ainda a palavra 12 antiga dentro da câmera,
  sem consumidor. Não ampliar os demais pacotes por essa observação.
- Manter a precedência do limite antigo quando os campos já cabem.
  O controle BR 02242 continua igual por byte à receita anterior; a
  cauda física maior não autoriza converter mais campos da chave curta.
- Não presumir o espaço da câmera pela aparência dos índices. A primeira
  sonda de BR 02632 esperou o segundo espaço; os dois gerenciadores reais
  devolvem o terceiro. Derivar e conferir os três pares da origem.
- O negativo que muda apenas o fim desativado deixou de ser negativo.
  O primeiro teste de pacotes parou por esperar recusa do índice 9 maior
  que o arquivo. Agora sabota a ordem ou um início ativo além do fim
  físico; os controles Latino 02222 e BR 02032 exigem aceitação e mapas
  iguais, com a prova inteira no teste novo. Latino 02642 e BR 02192
  conservam as recusas por início ativo fora do pacote. O diagnóstico
  dirigido r24 abaixo distingue os dois casos nos bytes da origem.
- Usar port_compat.h também nas sondas de seleção e avaliação. Desfazer
  malloc só no header privado da sonda. O tipo u64 de types.h sozinho
  tem largura errada nessas builds de 32 bits. A regressão nativa foi
  refeita com os tipos do port em pacotes, índices e limites de câmeras.
- A limpeza autorizada de final-r1 removeu 29,226 GiB lógicos de saídas
  antigas e preservou logs/tabelas/fontes. O C: ficou com 63 GiB livres
  antes e depois: apagar na ext4 não implica encolher o arquivo virtual.

### Dublagens: a sonda de câmera também precisa de SSE (7/11/2026, r23)

- A r22 parou antes da rodada integral: a avaliação de BR 02632 no teste
  de pacotes diferiu em 69 das 905 linhas entre x86 e PPC. A compilação
  x86 dessa sonda tinha apenas `-m32`, usando intermediários x87. Recompilar
  somente a sonda com `-msse2 -mfpmath=sse`, mantendo os mesmos bytes e o
  leitor real, deu as 905 linhas idênticas à PPC. As demais sondas de
  câmera já usavam essas opções e todas conservam `-ffp-contract=off`.
  Manter a comparação exata; não introduzir tolerância nem mudar dados
  ou conversor para compensar a precisão intermediária do teste.
- Depois do ajuste, as provas específicas PPC passaram: dez pacotes,
  incluindo seleção e avaliação de BR 02632, e onze arquivos com doze
  câmeras nos limites físicos. Os dois verificadores inteiros recusaram
  novamente cópias de origem sabotadas, com retorno 1. A r22 não tem tabela
  integral nem as cinco builds da rodada: não lhe atribuir etapas que
  não começaram.

### Dublagens: ponteiro anterior não é falta de bytes na origem (7/11/2026, r24)

- Latino 02642 tem o terceiro índice de câmera 0xFFFFEE80. A soma real
  de 32 bits de BtlScene_GetPackEntry volta de 0xC7F40 para 0xC6DC0,
  dentro do arquivo. A recusa por sair do pacote não prova falta física.
  A chamada dirigida pelos gerenciadores reais seleciona esses bytes;
  needsFixup e defaults são zero. DemoCam_SetAnim não reloca e o avaliador
  cai ao copiar a pose padrão nula. A segunda câmera do mesmo arquivo
  é válida e avalia igualmente na x86 e na visão PPC.
- BR 02192 é outro caso: as câmeras 2/3 começam em 0x99BC0/0x9EB00,
  com arquivo de 0x99BC0 bytes. DemoCam_FixupAnim cai ao ler needsFixup,
  quatro bytes após cada início. A guarda deve cobrir também o salto
  maior, pois uma única página pode deixar outro mapeamento ser lido.
- A sonda registra o endereço da falha com sigaction/write e o compara
  nas duas arquiteturas; a x86 também exige a expressão real pelo gdb.
  Calcular a posição dos dígitos por sizeof do prefixo: um índice manual
  errado no primeiro registro ocultou o espaço, sem mudar a falha real.
- Nenhuma dessas chamadas dirigidas prova o uso automático numa luta.
  A visão PPC troca somente tabelas e campos presentes que serão lidos;
  não repara a origem nem passa pelo conversor. Conservar a recusa até
  resolver esse uso. O teste inteiro também deve recusar um controle
  USA sabotado, além dos registros de diagnóstico adulterados.


### Dublagens: costura vazia ainda lê TEX0 sobre o cabeçalho (7/11/2026, r25)

- Latino 01996/02000 têm seamOfs não nulo e os quatro campos da costura
  zero. ObjSeam_Draw ainda lê os dois TEX0 de triOfs+0x10/+0x18 antes
  dos laços. Como triOfs=0, os bytes são os u32/float do cabeçalho do
  modelo, não uma segunda área livre para converter por u64. Recompor
  baixa/alta no leitor big-endian somente nessa forma preserva ambos
  os usos e todos os 128 bytes do DMA vazio; não basta ignorar o desenho.
- A cauda após essa costura não tem leitor nos laços vazios. A sonda
  conserva a origem crua na x86 e testa a conversão na PPC com toda a
  cauda retirada e guarda logo após os 16 bytes da costura. O DMA fica
  igual. Outra guarda demonstra que a leitura TEX0 existe mesmo com
  triCount zero; gdb confirma rawBase em ObjSeam_Draw. Não generalizar
  para costuras com outros campos ou para alcance automático em luta.
- Conv_RestoBytes precisa vir depois da marcação da lacuna anterior:
  a primeira tentativa marcou a lacuna como opaca e tentou marcá-la
  novamente. A cobertura recusou a conversão por marca duplicada. Não
  relaxar esse verificador; ordenar a marcação e repetir a prova inteira.
- O censo salva resultados em resultados/nome/codigo, não em erros.
  Uma comparação local usou a chave errada depois de salvar o censo
  Latino. Conferir o JSON já salvo e calcular só o BR que faltava evita
  repetir extração e 3.366 conversões sem mudar fonte nem hipótese.
### Sondas do conversor global (pesquisa 05)

- O rastreio da base das dublagens ainda consultava a origem ao esvaziar o anel. A pesquisa usa as duas correções
  da `bt4-base`: guardar a origem no instante da leitura e só reconhecer reescrita se ela continuar igual.
  `teste_rastreio.py --mutantes` confere as duas, incluindo reutilização da pilha. Sem isso uma leitura antiga
  pode ser atribuída ao arquivo seguinte e inventar conflito de larguras.
- `headless.py --alvo x86 --cargas` cria a variante de teste `x86q`, fora da build normal e do produto.
  `BT3_CARGAS=arquivo` registra volumes de leitura e descompressão e os tempos das regiões de carga.
  A `x86r` também aceita essa variável, com a origem dos BPE, mas seus tempos não servem para desempenho.
  Bytes lidos, bytes descomprimidos e bytes numéricos distintos são denominadores diferentes. A união do
  rastreio multiplicada pelas cargas é orçamento da amostra, não prova de conversão nem receita universal.
- Os 360 ns por cópia de 264 bytes da F5/08-gravacao, seção 13, medem cópia VIF no Xenon, com pré-carga.
  Dividir dá uma referência de 1,36 ns/byte, não uma medição de troca de bytes. Campos pequenos dispersos,
  validação e relocações precisam de medida própria no console antes de prometer o tempo de carga.
- Sondas dirigidas precisam instrumentar somente o leitor, não o código que imprime os campos para conferência.
  `sonda_conversor_global.py` faz isso e marca a origem no fread da sonda. A resolução pendente do rastreio tem
  de acontecer antes de free/munmap do recurso, pois o harness não recebe callbacks de escrita do compilador.
  Também é preciso esvaziar o anel antes de testar se a tabela de usos existe: menos de 32 leituras podiam
  terminar sem produzir rastreio. O mutante do anel final em `teste_rastreio.py` demonstra essa perda.
- Na repetição do estudo global, o verificador recusou o reuso do mapa: contagens de uso/escrita do rastreio
  variaram em Duelo, embora volumes, união numérica e orçamento coincidissem. Igualdade dos totais não prova
  igualdade do rastreio. Não afrouxar o verificador para obter reuso: recalcular o mapa contra a build nova e
  conservar a recusa como diagnóstico. A tabela de investigação mantém separada a saída bruta 1 da História,
  pelas duas larguras já documentadas de itens, da conclusão dos roteiros.

### Piloto híbrido: BPE, gerações e sondas (7/11/2026)

- O inventário de `roteiros.py` também depende das linhas do fonte. A r4
  aprovou memória, rastro e 9/9 imagens do Duelo USA, mas `confere` terminou
  com `KeyError: loading.c:178`: CONTEUDO e ESSENCIAL ainda usavam a linha 166.
  Atualizar ambas e conferir todas as chaves contra `unpacks.levantar()` antes
  de cruzar a rodada. `teste_roteiros_inventario.py` recusa cópias com linha
  antiga, essencial antigo e folha sem conversão. Não dispensar a folha nem
  alterar o consumidor para fazer o inventário passar.
- BootCard_Init passa pack[0] ao gancho mesmo com rawSize=NULL. Deixar o cabeçalho
  LE permite expandir corretamente e entregar tamanho invertido ao gancho. A primeira
  PPC caiu em Res_RelocateOffsets de Dialog_Init. Materializar somente o cabeçalho
  uma vez, com geração e limites, atende os dois leitores e conserva o fluxo.
- Na sonda de modelo, nem toda textura tem CLUT. A leitura incondicional caiu no
  resumo da sonda. Ponteiros ausentes devem ser normalizados como zero: subtrair
  a base de NULL fazia o hash depender do mmap e inventou divergência x86/PPC.
  Com isso corrigido, duas cargas e duas ligações por carga coincidiram para 01473
  das duas dublagens, sem reconversão na ligação. Não era falha do conversor.
- O BPE sintético precisa de alinhamento u32. O vetor local de 15 chars ficou
  desalinhado e a guarda nova o recusou. Usar armazenamento de u32 com 15 bytes
  úteis; não retirar a guarda para acomodar o teste.
- O nome lógico game:\\bt3-x360.iso também representa as partes dos ambientes:
  somente se o arquivo único estiver ausente, o leitor tenta bt3-x360.idx.
  Arquivo único presente e inválido continua recusado, sem outra tentativa.
- A memória do piloto não tem o fluxo BPE recomprimido da ISO legada: o
  contêiner CRU_LE conserva os bytes comprimidos da origem. Usar seu `.convertido`
  legado acusou milhões de bytes diferentes, mesmo com 11/11 imagens iguais.
  `hibrido_memoria.py` gera uma referência exata por ponto, somente para os
  contêineres crus autenticados: índice nativo e cabeçalhos já consumidos nativos,
  restante idêntico à origem. A sequência de cargas/BPE vem da x86r com
  `BT3_CARGAS`, inclusive geração e vblank, sem consultar bytes PPC. Recarga
  reinicia os cabeçalhos; BPE futuro não se antecipa. Conteúdos expandidos e
  LEGADO_BE continuam com as marcas anteriores. O memdiff não foi relaxado.
  `teste_hibrido_memoria.py` vê índice cru, cabeçalho não convertido, fluxo
  adulterado e conversão prematura reprovarem, além dos insumos corrompidos.
- No manifesto híbrido, `comum4` LEGADO_BE também conserva a aplicação dos
  ícones do 360 da receita legada. Na BR BETA2 ele é idêntico à USA; comparar
  só pela inversão da origem PS2 acusou 9.321 números/bytes diferentes, apesar
  de 11/11 imagens iguais. A referência reproduz `conv_tool --icones360` sobre
  a origem autenticada e exige tamanho e SHA256 armazenado no manifesto.
  Só esse estado recebe a referência com arte; CRU_LE mantém sua origem.
  Nenhum byte da instalação ou da PPC escolhe o resultado esperado. Os dumps
  preservados passaram no fim e em Opções, sem alterar o produto ou o memdiff.
  O teste vê ícones ausentes, hash errado, receita ausente e conversor que
  falha serem recusados, incluindo o despacho por estado no preparador.

### Caminho dos mods: pacote e registro cumulativo (7/11/2026)

- A USA original tem bytes ocupados na área de sistema usada pela marca v5.
  Ao reaproveitar `IsoImagem_Inventariar` para um pacote separado, autenticar a
  ISO inteira primeiro e marcar `im.original` antes do inventário. Sem isso a
  USA correta é recusada por uma exigência que pertence à instalação híbrida.
- A referência do pacote precisa vir do conversor anterior: comparar PC com
  `conv_tool` novo apenas prova dois chamadores da mesma implementação. O
  ensaio compara também cada payload com a receita anterior e cada hash com
  SHA256 independente, e faz o auditor recusar uma cópia adulterada.
- O arquivo solto antigo não aplica os ícones 360 de `IsoConv_Entrada`.
  Comparar essa abertura com um menu sem a troca de ícones, sem corrigir o
  comportamento legado como efeito colateral da tarefa dos mods.
- Na sonda de `iso360.c` em x86/PPC de 32 bits, usar `_FILE_OFFSET_BITS=64`
  também na unidade do leitor e da API simulada. Sem isso o `open` da ISO
  esparsa de 3 GB falha com `EOVERFLOW`, antes de ler qualquer cabeçalho.
- Sem a pasta, a tela de mods retorna antes de criar auxiliar ou tocar saves.
  Com a pasta, metadados, hashes do índice e registro ficam na auxiliar de boot e a
  main continua apresentando. Uma medida no qemu não é tempo do Xenon: FATX,
  fragmentação e armazenamento exigem medição no console.
- Nesta base a triagem ainda não tinha o rodapé automático de `troca/main`.
  A integração de `modded-setup` precisa preservar a alteração aprovada em
  6/11 e o teste do rodapé, além de conferir o novo texto exato.
- O hash de identidade da entrada do pacote zera a posição antes de calcular
  SHA256. O hash do índice inteiro ainda protege a posição real. Usar o
  registro físico inteiro como identidade faria a remoção da primeira entrada
  avisar de novo sobre todas as seguintes, contrariando o fluxo aprovado.
  O ensaio remove a primeira entrada e desloca os demais payloads de propósito.

### Mods: custo do boot e diferença dos headers do XDK (8/11/2026)

- `xtl.h` do XDK 2.0.21256 não define `FILE_ATTRIBUTE_REPARSE_POINT`.
  A enumeração usa uma guarda local com o valor 0x400. Compilar C89 no WSL
  não descobre uma constante ausente dos headers do SDK. A prova da UI usa
  outro `xtl.h`, próprio, e tampouco prova isso. O teste localizado compila a
  enumeração com um header mínimo sem a constante e reproduz a falha ao
  remover a guarda; a build XDK completa continua responsabilidade da revisão.
- Não autenticar gigabytes de payload em `Mod_Abrir`: esse custo retorna em
  todo boot, mesmo quando o registro já confirmou os avisos. Conferir no boot
  apenas cabeçalho, base, catálogo, hash do índice, descritores, ordem, limites
  e tamanhos das partes. Com receita, o buffer de abertura já passa por
  `Hb_ConferirEntrada`; OPACO usa SHA256 em blocos de 64 KiB na primeira
  abertura da sessão e memoriza sucesso ou falha, com a trava das partes.
  Uma recusa registra o caminho antes da queda, sem devolver handle ou bytes.
- A prova de custo precisa incluir pacote grande: 2 MB não representa os
  4,4 GB do caso real. O ensaio gera mais de 2 GiB e 29 mil entradas de uma
  amostra da ISO própria, fora do git. Além do tempo, contar bytes lidos pelo
  adaptador: depois da correção o boot lê só cabeçalho e índice, qualquer que
  seja o total do payload. As sondas recusam boot que lê um byte de payload
  e cache que reconfere; ambas são vistas falhando com cópias sabotadas.

**Ramo do Xbox que só o console exercita (mods, 11/11/2026).** A varredura da pasta `mods` tem um ramo POSIX (o que os
testes do WSL rodam) e um ramo `FindFirstFile` só do Xbox. Com a pasta base terminando em `\`, o ramo do Xbox montava
`mods\\pzs3us2\*`: na raiz (`mods\\*`) passava, na subpasta o `FindFirstFile` recusava, e o boot mostrava "Cannot load
mods" com `mods: nenhum`. Nenhum teste via isso, porque o POSIX aceita barra dupla. A separação no console foi barata (um
arquivo solto na raiz, depois o mesmo numa subpasta, sem roteiro). Agora a junção é uma função pura testada nos dois
estilos de separador e o diário diz o caminho e o erro de qualquer falha da varredura (`mods: varredura: ...`). Lição:
código com ramo próprio do Xbox precisa de uma prova no console logo na primeira build, e falha nele tem de dizer onde.

### Conversor global, etapa 2a: merge do piloto sobre a 1.2.0 (17/11/2026)

- **Selo da USA.** O selo carrega o SHA256 das fontes dos conversores e do conv_tool: qualquer mudança em
  `port/x360/conv` muda 64 bytes da USA convertida. Na 2a a USA chegou a gravar o selo fixo da 1.2.0 para sair igual
  em todos os bytes; o mantenedor preferiu o selo variável, como na 1.2.0. A prova é o `compara_usa.py`: todos os bytes
  iguais à referência fora do selo e o selo com o formato e os campos dela (os 64 bytes dos hashes livres, ou os deste
  commit com `--conv-tool`).
- **Pré-conferência só onde precisa.** O piloto lia a ISO inteira antes de decidir USA ou modificada e fazia um SHA256
  por entrada na passagem. A USA já se autentica pelos marcos de 64 MiB da passagem única: o tamanho escolhe o caminho,
  e só a falha dos marcos (uma modificada do mesmo tamanho) recomeça pelo híbrido. O `teste_iso_console.py` acusa a
  leitura a mais (`duplicados` acima dos índices e executáveis).
- **Restos do selo v5.** O inventário ainda exigia o setor de sistema livre, que só servia ao selo v5 da modificada; o
  híbrido forçado sobre a USA parou nisso na primeira rodada. Ao tirar um caminho, procurar as guardas dele nos
  outros módulos.
- **`#pragma warning(suppress)` atinge a próxima linha do fonte**, e um `#endif` conta como ela: dentro de
  `#ifdef _MSC_VER` não suprime nada (custou uma build do XDK). Usar `push`/`disable`/`pop` em volta da chamada.
- **Dois formatos com a mesma assinatura `BT3X360-PARTES`.** O índice das partes da 1.2.0 (40 + 8 N bytes, nomes
  `<base>.000`) e o manifesto do conjunto do piloto (512 bytes, `bt3-x360.idx` e `bt3-x360.000`) conviveram no leitor,
  separados pelo tamanho do `.idx`. Na etapa 2b viraram um formato só, com versão (`formatos/iso-partes.md`): a v1 é o
  da 1.2.0 sem mudar um byte (a imagem normal do BT4 continua igual) e a v2 é a v1 com o SHA256 lógico no fim, gravada
  pelos conversores em C. Um transporte só no iso360.c (`partes_abrir`), decidido pela versão: dois campos com a
  mesma assinatura e significados diferentes no mesmo offset são uma armadilha para o próximo leitor.

### Conversor global, etapa 2b: o BT4 modificado no conversor de PC (18/11/2026)

- **Prova que ninguém roda apodrece em silêncio.** O `teste_leitor_bt4.py` não compilava desde o merge do piloto (o
  iso360.c passou a pedir inventário, manifesto e mods) nem desde o complemento do BT4 (o `plat_game.c` chama a caixa
  do `main360.cpp`), e o `achar()` em unsigned da 2a deixou comparações de sinal misto que só o `gcc -m32 -Werror`
  dessa prova acusa. Custou três idas ao WSL. Ao mudar o leitor do 360, rodar também as provas do leitor do outro
  jogo (BT3 ou BT4), mesmo que a mudança pareça de um só.
- **A identidade do BT4 inclui o índice dos volumes.** O BT4 guarda o tamanho de cada entrada no `DBZ4.BIN`, um dos três
  programas que identificam a B14 Rev2: um mod que muda o tamanho de qualquer entrada muda o DBZ4 e cai como revisão não
  suportada. O sintético das provas troca bytes só dentro das entradas, sem mudar tamanho (decisão pendente do
  mantenedor, relatório da 2b).
- **Conversão na carga no BT4 = a receita do PC sobre o arquivo inteiro.** Toda receita do BT4 preserva o tamanho, então
  a entrada crua se converte na abertura com a mesma `Conv_Formato` e o corpo que o PC provou, e o que o jogo recebe é
  byte a byte o da imagem normal; nenhum gancho por família é preciso, ao contrário do BT3 (cujo piloto converte por
  família, no consumo).
- **O catálogo não pode ter extensão `.bin`.** O `pacote_confere.py` recusa `.bin` (a extensão dos dados do jogo); o
  blob vai no pacote como `catalogo-bt4.cat`, conferido pelo SHA256 fixado no `imagem_bt4.py`.

### Conversor global, etapa 3: a Latino pela conversão na carga (18/11/2026)

- **O roteiro escolhido pode não passar pelo gancho novo.** O `duelo_latino` e a `historia` não carregam nenhum
  file[1] nem file[2] modificado: os lutadores deles só mudam o file[0], que o piloto já cobria. Antes de rodar,
  cruzar o `lidos.txt` da x86 com a lista das entradas CRU_LE por formato; para alcançar o que falta, gerar um caso
  pelo `roteiro()` do `f7_elenco.py` com a grade da TeamSel tirada dos dados da própria ISO (`f7_elenco.py sonda`
  com `BT3_DATA` neles; a grade da Latino não é a da USA). Assim saiu o `latino_elenco`.
  (Desde 19/11 os roteiros de mod, `duelo_latino`, `duelo_br_beta2`, `missao_br_beta2`, `historia_br`,
  `latino_cenario` e `latino_elenco`, não moram no repositório: nada específico de uma ISO modificada entra nele. O que
  vale para qualquer ISO é o gerador: `roteiro(caso, grade, tab)` do `f7_elenco.py`, com a grade tirada dos dados da ISO.)
- **Uma receita pode aceitar no modo de bytes e recusar no de bits.** A carga materializa pelo modo de bits
  (`Conv_FormatoMedido`, um bit por byte, sem largura); o censo e o `conv_tool` usam o de bytes. O cenário do BT3
  conferia os aliases pela marca de largura e recusava até a USA no modo de bits. Recontar as recusas no modo da
  carga (`hibrido_custo.py`, o `Conv_FormatoMedido`), não pelo `Conv_Arquivo`, e comparar os dois modos em todos os arquivos do
  formato (`teste_cenario_bits.py`) antes de ligar um formato novo na carga.
- **Buffer fixo que recebe ora cru, ora convertido.** O retrato da CharSel se expande no mesmo buffer a partir de um
  arquivo CRU_LE (saída registrada como descritor) ou LEGADO_BE (caminho normal, sem registro). Sem invalidar o que
  havia sobre a saída na expansão normal, o descritor do retrato cru anterior continuava valendo e o gancho de
  conteúdo parava o Duelo. Todo caminho que escreve num buffer sem passar pelo híbrido tem de apagar os descritores
  dele.
- **Pasta com "@" no nome.** O `memdiff.py` excluía as referências antecipadas por um `@` no caminho inteiro; a pasta
  de um `marca memoria ARQUIVO` se chama `mem_pzs3us1_00923.bin@0x0#bpe`, e nenhum resto de arquivo anterior era
  conferido ali (a memória da Latino falhou pelo fim do 00813, convertido pela receita da ISO na PPC e cru na x86).
  Teste de nome se faz no `basename`.
- **Gerar caso de luta em time pelo `f7_elenco.py`**: o `confere voz` executa como `confere dividido` (as duas usam a
  condição 6 no `roteiro.c`, e o ramo do dividido vem antes): a x86 para logo depois do boot. E o `termina luta perde
  apos N` recusa N zero: o lado 1 precisa de dois membros. Cada um custou uma rodada.
- **Dois conteúdos reclamando o mesmo bloco numa ISO modificada.** O diálogo do save da História (460 s4) e o da tela
  do cartão (473 s2) são iguais na USA e diferentes na Latino; o `memdiff.py` passou a decidir pelo único cujo tamanho
  é o pedido do bloco (o `Sprite_Unpack` sem destino aloca o rawSize exato).
- **O que ficou aberto nos casos em time da Latino** (fora dos ganchos desta etapa, sem efeito visto no rastro, nas
  imagens, no hash da luta nem no save): o `LARGURA_CONHECIDA` do `roteiros.py` é por deslocamento, e o `00005` da
  Latino tem os dois casos conhecidos da USA 0x20 bytes antes; dois u32 do 448 s2 lidos pelo `Flash_ClipSetUv`
  (`TeamSel_Draw`, `mc_custom_text_off/on`) que a receita marca como byte; restos de leituras anteriores depois do
  retrato vivo nos buffers 0x16800 da TeamSel que as referências antecipadas não acham; e o contexto vivo da luta
  (`memoria_luta.py`, "pool nativo com nó sem dono") no ponto do resultado.

### Conversor global, etapa 4: a BR BETA2 pela conversão na carga (18/11/2026)

- **A boca de uma luta da História é a da história, não a do primeiro episódio.** O primeiro episódio usa a boca 00710
  (voz do New Game), igual à da USA na BR; as bocas que a BR modifica são as das histórias 19 a 30, 34, 45 e 47, a saga 4
  (`ModeMenu_GetLine`: 3 + 4 + 7 + 5 episódios antes dela). Achar o episódio pela x86 nos dados crus, com o `gdb` e um
  `dprintf Port_FileReadAt` (a x86 normal não tem o `BT3_LEU`), e só então fixar o roteiro.
- **O episódio também escolhe os lutadores.** O primeiro item da saga 4 carrega o 02013 (lutador 59, traje 0), que a
  receita recusa: a PPC parou na carga, depois de converter a boca. Cruzar os arquivos de lutador lidos na x86 com a
  lista das recusas antes de escolher o caso (`sonda_ep.sh`, fora do repositório, fazia isso por episódio).
- **Carrossel da História sem condição de cursor.** Com o guia falando na primeira visita, o `HistSel_Input` não roda;
  no foco 0, a DIREITA não anda. Quatro DIREITA e um X por volta levam à saga 4 na primeira volta com o carrossel aberto.
- **O `.idx` da instalação híbrida mudou com o merge do BT4** (o índice `BT3X360-PARTES` com versão, d243f486): o
  `.000` da BR é o mesmo da 2a e a auditoria dá os mesmos números; comparar instalação de antes e depois desse commit
  pelo `.000` e pela auditoria, não pelo `.idx`.

### Conversor global, frente D: o BT4 que muda o tamanho das entradas (19/11/2026)

- **Antes de propor a saída, abrir o arquivo que "guarda os tamanhos".** O `DBZ4.BIN` parecia um programa da identidade
  da B14; aberto, é só as quatro estruturas de partição do ADXF (cabeçalho e um u16 de setores por entrada) e zeros.
  Com isso a saída ficou pequena: a imagem já leva o DBZ4 da própria ISO, o leitor já montava a tabela por ele, e
  bastou trocar a identidade do DBZ4 pelo SHA256 com as quatro tabelas zeradas e aceitar outro tamanho de volume na
  modificada. A posição de uma entrada é a soma dos tamanhos anteriores: mudar um tamanho desloca todo o resto do
  volume, então o sintético tem de refazer volume, DBZ4, diretório e PVD como uma ferramenta de mod.
- **O último argumento de `File_LoadSync` e `File_Request` é a capacidade do buffer do chamador, e era ignorado.** Na B14
  Rev2 o maior retrato, fundo de estágio, imagem do torneio e página do treino enchem o buffer exatamente (92.160,
  243.712, 61.440 e 57.344 bytes): qualquer mod maior estoura em silêncio. O `File_Request` era declarado com dois
  parâmetros e todos os chamadores passam três (casts de ponteiro, redeclarações e um `__asm__` de apelido); a guarda
  (`PORT_BIG_ENDIAN`) deu a ele o terceiro. O `BtlRes_LoadFile` do `btl_obj.c` passa o tamanho do arquivo, não a
  capacidade: auditar chamada por chamada antes de confiar no argumento.
- **25 das 45 receitas do BT4 exigiam o fim da estrutura no último setor** (`sem_cauda`): um mod alinhado a mais de um
  setor ficava sem receita. Medido com uma sonda (setores de zeros a mais numa entrada de cada receita) antes de mudar.
- **O conferidor comparava a LEGADO_BE com a imagem normal pela geometria da ISO modificada.** Com tamanhos iguais dava
  no mesmo; com outros tamanhos a base está em outro lugar. A geometria da base sai do DBZ4 e do diretório que a própria
  imagem normal leva.
- **No WSL de 32 bits, `-I/usr/include/x86_64-linux-gnu` antes dos headers do jogo troca o `sys/file.h` do jogo pelo do
  sistema** (o `file.c` não compila com tipos do ADXF "desconhecidos"); os headers do sistema vão com `-idirafter`. E a
  prova do stdio do `teste_leitor_bt4.py` não ligava desde o 89934b1d: quem embrulha funções da libc no harness tem de
  levar os mesmos `--wrap` a toda prova que liga o `iso_stdio.c`. Com o `fread` indo direto ao leitor, o FILE da glibc
  nunca vê o fim: o `feof` da prova passou a falhar com os bytes iguais; o fim se confere por uma leitura que devolve 0.
- **O `converter_pc.py` exige o `conv_tool` também para o BT4** (confere antes de saber o jogo): numa árvore sem ele, a
  conversão do BT4 sai em 0,05 s com "the converter is missing". No pacote ele sempre vai; na rodada, compilar o
  `conv_tool` antes de qualquer `converter_pc.py`.
- **Para o `troca`, só push que avança** (sem `-f`): a configuração recusa o forçado. Commit novo em cima, nunca
  reescrever o que já foi.

### A Latino pelo .idx: o harness tem de ler como o 360 (18/11/2026)

- **As provas híbridas das etapas 3 e 4 liam a pasta extraída** (o adaptador `Port_HbTesteCarga` do `inverter.c`), sem
  passar pelo `IsoArq` do `iso360.c`. O primeiro caminho de ponta a ponta pela imagem em partes achou um defeito do
  produto que nenhuma delas via: o `IsoArq` guardava o nome em 16 bytes, o "pzs3us1/00004.bin" virava
  "pzs3us1/00004.b", o `Conv_FormatoDe` não achava formato e a carga parava em "arquivo cru sem contrato" no primeiro
  CRU_LE do boot (c71397b3). Prova híbrida que vale para o console passa pelo leitor do produto (`roteiros.sh` com
  `ISO=` e `HIBRIDO=`, a5d2e40e).
- **O `fopencookie` da glibc não lê como o shim do 360.** O FILE do cookie passa o `fread` pelo `_IO_default_xsgetn`,
  que chama o leitor em pedaços (o buffer de 4096, ou um byte por vez com `_IONBF`); o `Iso_Ler` recusa carga parcial
  de arquivo da imagem híbrida. O `_IONBF` sozinho não bastou (26acccc0): o harness embrulha `fread`, `fseek`, `ftell`
  e `fclose` e manda os FILE da imagem direto ao leitor, como o `posix360.c` (89934b1d). Antes de concluir "é só do
  harness", seguir os dois caminhos até a função que recusa e fazer o harness ler como o 360: o defeito de verdade
  estava logo atrás do falso.

### Conversor global, frente C: os verificadores reconhecem os casos conhecidos pelo leitor (19/11/2026)

- **Caso conhecido se registra pela função do jogo que lê os bytes, não pela posição no arquivo.** Uma ISO modificada
  desloca as posições (o `00005` da Latino tem o count do sprite 0x20 bytes antes; o comando 12 do `00531` da BR pôs
  quatro constantes de id de item noutro lugar do GSDT) e o `LARGURA_CONHECIDA` por posição acusava casos já provados.
  Ele virou `CLASSES_LARGURA` (`roteiros.py`): (largura lida, marca do conversor, leitores). Uma posição "com outra
  largura" do `conv_tool --mapa` passa se o rastreio da rodada mostrar que TODO leitor dela está na classe (e a lista de
  4 pcs não encheu); `leitores()` lê as cópias de vetor (coluna 11) quando a posição não tem leitura direta. Classes:
  count do sprite (2 lidos, meio de número, `Font_ReadChar`), id de item do comando 12 (2, 4, `BattleSetup_SetMemberByItemIds`
  e `BtlFacade_SetMemberItems`), cópia de `EftOColor` (4, 1, `EftRays_SetKey`) e de `ShenWish` (8, 4, `ShenList_Fill`).
  `teste_larguras.py` vê falhar: leitor trocado, leitor a mais, lista cheia, posição sem leitor, largura sem classe,
  detalhe truncado e a lista vazia (a USA acusa).
- **O resolvedor de nomes tem de ser o da build que gravou o rastreio.** O `addr2line` de um x86r de outro commit deu
  `BattleSetup_InitCharaBits` e `BtlFacade_SetCtrl100` para duas das quatro constantes da BR que a build certa
  (`529a1235`) dava como os dois leitores da classe; rejulgar rodada antiga pede o x86r dela.

### Conversor global, frente C: a prova da USA e a origem dos restos de 6 bytes (19/11/2026)

- **A referência do `f7_dividido` tem as linhas do observador.** O `f7_dividido.sh` roda com `BT3_DOIS=1`, e então o
  `roteiro.c` escreve `roteiro: pads ...` e `roteiro: selecao ...` (os quatro controles). A referência guardada
  (`~/referencias/f7_dividido.telas`, vinda da gravação de 07/11) tem essas linhas; o `roteiros.sh f7_dividido` solto,
  sem `BT3_DOIS=1`, não as escreve e sai com 1 por "rastro diferente da referência" sem diferença nenhuma (o rastro sem
  as linhas `roteiro: pads` e `roteiro: selecao` da referência é igual linha a linha). Rodar com `BT3_DOIS=1` ou
  filtrar os observadores (como o `release110_confere.py`) antes de acusar regressão.
- **O deslocamento de 6 bytes entre x86 e PPC nos buffers 0x16800 da TeamSel não é cópia nem troca de bytes.** São restos
  de um arquivo de menu (00865, 00911) lido num bloco do heap da luta e depois reaproveitado como buffer do retrato: a
  x86 guarda o fluxo BPE do disco (`.orig`) e a PPC o fluxo que a conversão recomprimiu (`.convertido`, `comprimir` em
  `conv/menus_iso.c`, outro codificador do que o do PS2), no mesmo deslocamento do bloco; o `.convertido` tem os
  mesmos bytes do `.orig` movidos de 6 a 10 bytes e o tamanho final igual. Conferido byte a byte: nas quatro lacunas
  (heap#532 +0xff28, +0xff70, +0x10038, +0x10074) a x86 é `.orig` e a PPC é `.convertido` no mesmo deslocamento de arquivo
  (0xfed0, 0xff18, 0xffe0, 0x1001c), e o mesmo no heap#533 (00911, 0xe43c). O `memdiff.py` já sabe julgar esse resto
  pela referência (`fragmentos_antecipados`), mas só acha trecho com âncora de 128 bytes e 64 não nulos; os cabeçalhos
  `TBHS` de blocos antigos da luta cortam o resto em pedaços de 0x8 a 0x28 bytes, sem âncora, e a comparação por
  palavra os acusa.
- **Worktree novo para rodada com PPC pede `gen_data.py`.** As builds x86/x86r/ppc de um worktree novo não trazem
  `port/build/gen/data`, e o `roteiros.sh` sai em 7 segundos com "campos.py --globais falhou: tabelas das globais
  ausentes ou incompletas". `python3 port/tools/gen_data.py --asm asm` (um minuto, dentro de `port/build`, ignorado
  pelo git) resolve antes de lançar.
- **Experimento com os roteiros da Latino sobre dados da USA.** A grade da TeamSel não é a da USA: regerar com o
  `f7_elenco.py` (`sonda` com os dados da USA, depois o `roteiro()` com os mesmos ids e estágio). O gerador antigo
  deixa `confere voz 1`, que no `roteiro.c` tem o mesmo `cond` 6 do `confere dividido` (`roteiro.c` 1110 e 1615): o
  roteiro para com "confere dividido: tela, regra ou controles trocados" ainda no menu principal. Tirar a linha na cópia
  (o defeito é do `roteiro.c`, frente B).
- **As leituras u32 do 448 s2 pelo `Flash_ClipSetUv` não são só da Latino.** Com dados da USA e o roteiro em time que passa
  pela TeamSel (o `latino_elenco` regerado), o rastreio mostra o mesmo `Flash_ClipSetUv` lendo 4 bytes onde a receita marca
  byte, nas duas posições do 448 s2 (`@0xDC080#bpe`, 0x49BC e 0x8F58) que a USA registrava por posição como `EftOColor`
  (856 e 177 leituras). O registro por posição escondia isso; por leitor a USA também acusa neste roteiro (os cinco roteiros
  da prova da USA não passam por ali). Decidir uma vez para as duas ISOs: corrigir a receita do menu ou aceitar a classe.

### Conversor global, frente B: nada de mod específico no repositório (19/11/2026)

- **Regra do mantenedor:** o repositório só leva o que vale para qualquer ISO modificada. As bases suportadas (BT3 USA,
  BT4 B14 Rev2) podem ter hash e contagem próprios, porque são o catálogo; uma modificada específica (Latino, BR BETA2,
  PT-BR) não pode virar regra, nem de contagem, nem de tamanho, nem de roteiro.
- **Entradas extras do AFS** (`iso_imagem.c` e `convert_iso.py`): em qualquer volume, entradas além da contagem da USA
  (1, 3399, 65201) ficam cruas, com os limites validados e sem deslocar os ids. O executável da USA não as alcança por id
  global: `File_OpenById` e `File_StartAdxById` mandam ids <= 0 ao AFS0 (índice <= 0), 1..0xD47 ao AFS1 e 0xD48 em diante
  ao AFS2 (índice id-0xD48). O AFS2 não passa de 70000 entradas, onde começam as fases do port (`PORT_ADDED_STAGE_FILE`).
  `teste_afs_extras.py` monta cópias sintéticas esparsas da USA (extra em cada volume, 70000 entradas no AFS2) e as
  recusadas (contagem abaixo da USA, 70001, limite estourado, sobreposição, tabela de nomes errada); C e Python têm de
  concordar. Para esticar a tabela de um AFS real sem relocar, a cópia desloca todos os dados (a imagem é esparsa).
- **Duas condições internas iguais passam como uma só.** `confere dividido` e `confere voz` do `roteiro.c` usavam a
  condição 6; a avaliação do 6 vinha primeiro e tratava a voz como dividido, então os `f7_elenco_*` da USA paravam depois
  do boot. Ao dar número a uma condição nova, procurar `p->cond = N` e `p->cond == N` por colisão.

### Conversor global, frente A: a conversão tolerante na carga (19/11/2026)

- **A forma dos defeitos das dublagens, olhando os bytes.** Os 33 lábios recusados são de duas formas: o arquivo
  truncado no fim (os últimos lábios sem cabeçalho, às vezes metade de um) e índices que caem 6 bytes (ou 1) antes
  do `LIPS`: o count lido é o "PS" da assinatura, 21328, e as chaves de todos os lábios se atravessam até o fim da
  área. Como os leitores só leem u16, cada campo u16 presente se troca uma vez (a união) e o resto o leitor lê do
  buffer, como no PS2. Antes de desenhar a tolerância de um tipo, abrir os bytes de cada arquivo: a mensagem da
  receita não diz qual é a forma.
- **Mutante que não morde num arquivo não é verificador quebrado.** O mutante "sem a contagem do lábio parcial"
  passou nos cinco arquivos da BR: lá a contagem de cada lábio parcial cai sobre as chaves do lábio anterior, já
  trocadas. Mutante de tolerância se julga sobre todos os arquivos do tipo (tem de ser recusado em algum) e tem de
  estragar o que só a tolerância faz (o lábio parcial inteiro cru, a câmera fora convertida).
- **A sonda dos lábios não linkava desde a junção do BT4** (`BObjFile_GetEntry` pede `PortGame_IsBT4`): o
  `teste_dublagens_labios_crus.py` também estava quebrado sem ninguém ver. Sonda nova sobre leitor do jogo: compilar
  na própria branch antes de armar a rodada (custou uma rodada da PPC).
- **Worktree nova no WSL precisa do `gen_data.py`** (`python3 port/tools/gen_data.py --asm asm`) antes do
  `roteiros.sh`: sem as tabelas das globais o `campos.py --globais` falha em segundos e os quatro roteiros saem
  com 1 (custou uma rodada).
- **Nem todo arquivo recusado é selecionável.** Pelo número no AFS (chara x 10 + 1423 + k: k 0..3 trajes, 4..7 os
  danificados, 8 o file[1], 9 o file[2]) e a contagem de trajes do ChrTbl, 23 dos 48 só aparecem pelo traje
  danificado ou por um traje além da contagem (79/2 da BR): roteiro de luta não os alcança; a prova deles é o teste
  da carga e o leitor real.
- **Roteiro de ISO modificada fora do repositório.** Fica em `~/roteiros-mods/` no WSL. Desde a pós-junção o
  `roteiros.sh` lê `ROTEIROS_DIR` (`ROTEIROS_DIR=$HOME/roteiros-mods`) e nada se liga em `port/x360/roteiros/`; antes
  era um link ali com o padrão no `info/exclude` do clone (que é compartilhado entre as worktrees do clone).
- **O `roteiro.c` lê cada linha num buffer de 300 bytes** (em UTF-8, os acentos contam dois): um comentário longo
  no cabeçalho de um roteiro gerado vira um passo com o resto da linha ("passo desconhecido: pacote") e a x86 para na
  linha 2. Quebrar os comentários gerados em linhas curtas (custou os dois roteiros de luta de uma rodada).
- **Os verificadores da rodada híbrida convertem como a carga.** O `conv_tool --mapa` e o `--marcas` usavam só a
  receita estrita e saíam com 1 no arquivo que a carga agora converte em parte (02013 da BR na História); com
  `--tolerante` (o `roteiros.sh` passa quando há `HIBRIDO`) o arquivo recusado sai pelo mesmo modo tolerante, e a
  linha "parcial" vai ao stderr (`conv-parcial.txt`): no `conv.txt` o `roteiros.py confere` e o `larguras` a tomavam
  por diferença (custou a rejulgada das três rodadas).

### Conversor global, junção 2: o que custou rodada ao juntar as frentes A a D (20/11/2026)

- **Roteiro de mod fora do repositório, ligado em `port/x360/roteiros/`, suja a árvore.** O `roteiros.sh` recusa com
  "builds de origens diferentes ou fora de commit" e o `ensaio_jogo_imagem_bt4.py` com "o ensaio exige HEAD limpo"; a
  primeira rodada inteira da junção (as duas correntes, 5 s por item) saiu assim. Antes de ligar os `ln -s`, pôr cada
  nome no `info/exclude` do clone (`git rev-parse --git-path info/exclude`, que vale para todas as worktrees dele): o
  arquivo some do `git status` e o carimbo continua `diff:da39a3ee5e`. Apagar os links e as linhas do exclude no fim.
- **`conversor-bt3` não cria a pasta de saída.** `conversor-bt3 ISO PASTA` com a pasta inexistente sai com "falha de
  E/S ou memória" (resultado 2), e o `hibrido_piloto.py` seguinte cai em `FileNotFoundError`. `mkdir -p` antes.
- **`teste_referencia_imagem_bt4.py` não liga nem na base** (0303b490 e na junção: `Port_X360ComplementoBT4Corrompido`,
  `Mod_BaseUsa` e `Hb_Ler32` indefinidos no `gcc -m32` do teste). Defeito do teste, anterior às frentes; a referência
  x86 do BT4 fica provada pelos ensaios que a leem (`ensaio_jogo_imagem_bt4.py --busca`).
- **Junção de seção de guia por `git merge` dá conflito sempre no fim do arquivo** (cada frente acrescenta a sua
  seção ali): é justaposição, mantém as duas, e vale conferir que sobrou nenhum marcador (`grep -c '^<<<<<<<'`).
- **Com a C e a A juntas, o `conv_tool --mapa` da Latino acusa o 448 s2 por `TeamSel_Draw`** (4 lidos onde a receita
  marca 1, posição 0x5C04 do `#bpe` em 0xBE2B0), não por `Flash_ClipSetUv`: é a mesma classe aberta (C1), só que o
  leitor que o rastreio anota na tela de times é outro. Aceitar a classe tem de valer para os dois leitores, ou a
  rodada da Latino continua saindo com 1 por ela.
- **Não se corta uma corrente de um serviço matando o subshell dela.** O `kill -9` do subshell fez o `wait` do script
  principal voltar, o serviço terminou e o systemd matou, junto, o `roteiros.sh` do `f5_duelo` que seguia órfão (horas
  de rodada perdidas). Para rebalancear as vagas, lançar a parte adiantada como outro serviço (`systemd-run --user`) e
  parar o serviço inteiro só quando a corrente que sobra estiver entre dois itens, ou reduzir o script antes.

### Conversor global, pós-junção: B, C, D e A2 a A4 (20/11/2026)

- **A guarda dos buffers fixos do `btl_obj.c` passou a valer e mostrou dois arquivos que não cabem.** A capacidade do
  modelo (0xCE000, 0xE6800 no BT4), da anim0 (0x160800) e da anim1 (0xCE800, 0xD3800 no BT4) vai agora ao
  `File_Request`, no lugar do `File_GetSize` (que devolve o tamanho em setores, o mesmo que a guarda mede: ela nunca
  disparava). Numa varredura da AFS1 (chara x 10 + 1423 + k, k 0..7 modelo, 8 anim0, 9 anim1) a USA, a Latino e a
  PT-BR enchem a capacidade exatamente e não passam; a BR BETA2 tem dois modelos (trajes danificados, k 5) de 0xCF800 e
  0xD0000, acima dos 0xCE000. No PS2 eles passavam por cima do buffer vizinho; no 360 a carga agora para com a
  mensagem da guarda. Decisão do mantenedor (ampliar o buffer do spare ou aceitar a parada).
- **`PORT_TEST_X360` vale também na x86 sem janela.** Mudança de produto só no 360 e na PPC vai em `PORT_BIG_ENDIAN`
  (onde o `File_Request` tem o terceiro parâmetro); com `PORT_TEST_X360` a `.text` da x86 muda.
- **Teste de um `.c` do jogo no host** (`teste_btl_res_cabe.py`): compila o arquivo real com as flags do
  `teste_carga_cabe.py`, liga um `main` com stubs e `-Wl,--unresolved-symbols=ignore-all` (o que não é chamado não
  precisa existir); o bloco de trabalho do `BtlObjWork` do port é bem maior que os 0x6B740 do original (16 MB de
  sobra). `gcc -m32` só funciona no WSL (o Linux daqui não tem a libc de 32 bits).
- **O manifesto híbrido recusava extra no AFS0 e mais de uma no AFS1.** A prova é a instalação inteira sobre a imagem
  sintética do `teste_afs_extras.py --conversor` (de zeros, esparsa: cada arquivo conhecido sai CRU_LE e o resto
  OPACO; uns 4 minutos por caso): o `Hb_Abrir` do fim da instalação dava "contrato interno inválido".
- **`conv_tool --mapa` aceita 4 bytes sobre byte pelo valor, não pelo leitor ou pela posição.** Quatro bytes
  palíndromos (b0 igual a b3, b1 igual a b2) dão o mesmo u32 nas duas ordens: o 0xFFFFFFFF do `Flash_ClipSetUv` e do
  `TeamSel_Draw` (USA também) deixa de ser divergência, e a posição em outro arquivo ou ISO entra pelos mesmos bytes.
  Valor assimétrico continua erro (`teste_mapa_simetrica.py`).
- **O `memdiff` aceita o resto curto pelo deslocamento de um fragmento ancorado.** Pedaços de poucas palavras entre os
  cabeçalhos de blocos antigos não têm âncora de 128 bytes; valem pelo deslocamento de arquivo de um fragmento
  ancorado da mesma referência, dentro do trecho dele e com duas palavras ao menos.
- **O teste do conversor tolerante prova a cauda nula e a receita estrita.** Um byte não nulo logo depois do sentinela
  de um arquivo de lábios com chaves fora da área faz a carga parar; os tipos sem pedaço cru são aceitos também pela
  receita estrita (mutantes que restauram o `c->tolerante` são acusados).
- **`git stash pop` no clone compartilhado aplica o stash de OUTRA frente** (a lista de stashes é do clone): uma
  worktree limpa ficou com oito arquivos em conflito. Nunca usar stash aqui; commitar. E `git commit -a` leva junto
  uma mudança que ainda não era para aquele commit: adicionar por caminho.
- **Serviço de rodada parado no meio deixa saída parcial que a ferramenta recusa** (`imagem_bt4.py`: "a saída já
  existe: ....imagem.tmp"): ao reiniciar, apagar a pasta de saída do serviço parado.
- **Testes e sondas com ids de uma ISO de mod recebem os ids por argumento** (B4). `sonda_conversor_global.py` e o
  `teste_hibrido_carga.py` já não trazem Latino, BR nem um id no código: `--dados ROTULO=PASTA` (repetível) e, na
  sonda, `--casos CASOS.json` (fora do repositório, em `~/sondas-mods/` no WSL). A prova do refator é a mesma sonda
  antes e depois sobre os mesmos dados: `tabela.json` igual byte a byte. Os 21 `teste_dublagens_*.py` seguem como
  estavam (ver a entrega: cada um é a prova de um defeito achado num arquivo específico).


### Conversor global, pós-junção, segunda parte: B3, A4, C2b e o rastreio de oito leitores (23/11/2026)

- **Forma, não arquivo** (B3). O pacote de menu que declara 3 a 31 seções e traz só a primeira (tabela de 32 palavras,
  início em 128, o resto zero) vale para qualquer nome, porque só atinge um arquivo que a receita normal recusaria
  (`teste_menu_pacote.py`). O sentinela externo atrasado do Disc Fusion vale pela tabela passar da palavra 13 (primeiro
  início em 56 ou depois, alinhado), não pelo valor 0x40 (`teste_disc_fusion_sentinela.py`). Os cenários de 24 entradas
  (R5) não são regra de mod: são a forma de 24 posições que o BT4 B14 e a Latino compartilham, e a entrada 25 não tem
  leitor; ficaram como estão. R13 já tinha saído com a classe por leitor (a posição do 00531 só aparece num teste).
- **Leitura de lábio atribuída a um arquivo que não é o dono do buffer** (A4). O rastreio marca a origem de cada byte
  pelo arquivo que o escreveu por último com `Port_FileReadAt`; um modelo de lábio parcial da carga tolerante (contagem
  absurda das chaves) lê `keys[count-1].frame` depois do fim do arquivo, no resto do buffer, e o rastreio atribui a
  leitura ao arquivo que esteve ali antes (o 02183 da BR). Para achar isso: `gdb` sobre a x86 com um `break` em
  `BtlObj_SetSubState` imprimindo `slot->file[0].buf/id` e `mdl.lip[arg]` (as variáveis de ambiente do roteiro, as de
  `roteiros.sh:131`, têm de estar todas; sem `BT3_GS=none BT3_SETTINGS= BT3_SOUND_TICKS=1 BT3_NOMOVIE=1 BT3_MENU_ITEM4=0
  BT3_DESBLOQUEIO=1` o roteiro de mod para na TeamSel e parece que o gdb atrapalha). Vira classe por leitor e só vale
  na rodada com lábio parcial (`--parcial conv-parcial.txt`).
- **Resto curto sem âncora** (C2b). Nos buffers de 0x16800 o arquivo velho sobra cortado em pedaços de uma a poucas
  palavras, sem âncora de 128 bytes nem fragmento ancorado no bloco (a C2 não alcança). Conferido byte a byte nas
  rodadas `tol_luta_br` e `tol_luta_latino`: x86 igual ao original e PPC igual ao convertido do mesmo arquivo na mesma
  posição do buffer. O `memdiff` só reclassifica palavra que seria "diferente", exige a x86 igual ao original de uma
  referência (palavra não nula, saída convertida única) e a PPC igual ao convertido: a PPC nunca escolhe.
- **O rastreio guarda oito pontos de leitura por posição** (eram quatro). O id de item do GSDT é lido por mais de quatro
  chamadas das mesmas duas funções; com a lista cheia o veredito por leitor recusava posição de classe conhecida (o rc 1
  do `tol_historia_br`). "Cheia" passou a ser "nenhuma vaga vazia" (vale para a rodada antiga de quatro e a nova de oito).
- **Para ler com o `python3 -` pelo `ssh` ao WSL**: um script Python com heredoc dentro de outro heredoc é recusado pelo
  gancho da máquina; escrever o `.py` num arquivo e mandar pelo `ssh ... python3 - < arquivo`.
- **Diferença de memória com dono: `watch` do gdb no endereço da x86** (C3). O endereço do trecho que o `memdiff` lista
  (coluna `x86`, a segunda palavra da linha original) é o mesmo em toda rodada do mesmo roteiro; um `break` num ponto
  depois da alocação, `watch -l *(int*)ENDEREÇO` com `commands` que imprimem `bt 3` e continuam, dá o escritor em dois
  minutos (as mesmas variáveis de ambiente do `roteiros.sh:131`). Assim saíram os dois casos do ponto do resultado do
  cenário: o +0x28f4 do `BtlMgrChr` é o w do `savedRot` (`Vec4_Copy` de um `rot` local sem w em
  `BtlActSwitch_SaveEntryPlacement`; vale como diferença conhecida, só aqueles quatro bytes e só com o dono), e o
  heap#412 é um anel de pontos de lâmina (`EftBlade_AddPoint`/`EftBlade_Spline`, `eft_aa.c`): os valores são iguais bit a
  bit nas duas máquinas e **a PPC está uma amostra à frente da x86** (`ppc[i] == x86[i+1]`). Isso **não é** lacuna do
  validador: a quantidade de pontos inseridos difere, e a hipótese é o limiar `Vec3_Length(d) <= 1.0f` do
  `EftBlade_AddPoint` (arredondamento de ponto flutuante). Sem provar a causa não se amplia o verificador.
- **O ponto do resultado só roda nos roteiros com `--pontos`** (`f5_*`, `f7_elenco_*`, `f7_dividido`,
  `f7_transformacao`): um roteiro de mod com outro nome passa sem o `mem_ponto_resultado`. Para provar o ponto de um
  roteiro de fora, copiá-lo como `f7_elenco_99.txt` no `ROTEIROS_DIR`, e a rodada guardada para uma pasta com esse
  nome (`REUSA=x86` roda só a PPC e os dumps); o `.git` de uma cópia `cp -a` de worktree aponta para o HEAD do original:
  `DESENVOLVIMENTO=1`.
- **Os roteiros `f5_*` não admitem `REUSA=1` depois de mudar de commit**: o `roteiros.py f5` e o `passos.py` recusam o
  log de x86 de outra build ("log de outra build: origem ..."). Rejulgar só vale para o que não depende do carimbo; o
  `f5` pede a rodada inteira de novo.

### Conversor global: os 10 arquivos que ainda paravam (20/11/2026)

- **Um recurso lido por outro leitor sobre os bytes do vizinho não tem conversão única.** O PS2 lê os mesmos bytes crus
  com a largura de cada leitor; no 360 o vizinho já os converteu com a dele. Duas saídas: a cópia crua do pedaço,
  convertida com a largura do emprestador, entregue ao jogo por um gancho no ponteiro (`ConvAlias`,
  `BtlScene_GetPackEntry` em `#ifdef PORT_BIG_ENDIAN`), ou parar. Antes de escolher, conferir se há um leitor que também
  grava no vizinho (o `BtlObjMdl_CopyTexAlpha` grava 16 bytes de alfa na lista de golpes no PS2). Em 23/11 se
  mediu que esse caso não precisava reproduzir a escrita: ela cai nos registros 169 e 170 da lista de golpes, e o
  jogo só indexa 0 a 162 (`BTL_ATK_COUNT`). **Antes de dar um defeito como sem saída, medir se os bytes gravados
  são alcançáveis por algum leitor** (aqui o limite do índice estava no código). A saída foi tirar o pacote
  incoerente do caminho do upload (o registro passa a apontar para o pacote do quadro 1; em efeitos, tamanho 0, que o
  `EftVram_Upload` pula) em vez de tentar converter os mesmos bytes duas vezes.
- **O alias é tirado antes de o vizinho converter.** `Conv_Alias` exige os bytes ainda sem marca (o emprestador vem
  antes do vizinho na ordem de conversão) e recusa o arquivo se não estiverem. A cópia só nasce no modo tolerante; sem
  alias registrado o ponteiro de função do gancho é NULL e a USA e o BT4 não mudam.
- **O gancho big-endian não pode exigir símbolo de outro arquivo.** Os harnesses das dublagens compilam o
  `btl_scene.c` com `-DPORT_BIG_ENDIAN` e sem o `hibrido_carga.c`: o ponteiro de função é definido no `btl_scene.c` e
  o `hibrido_carga.c` (que só o referencia sob `PORT_BIG_ENDIAN`) o liga ao registrar o primeiro alias.
- **Um defeito pode esconder outro na mesma tabela.** O 02132 parecia só "recurso no fim do pacote", mas a tabela do
  conjunto não tinha sentinela próprio (o primeiro início, 0xA0, caía em cima da palavra n+1): a primeira tentativa
  parou em "início fora dos bytes presentes". A palavra é a máscara da entrada 1, u32 nos dois papéis; a receita
  tolerante a deixa para a entrada 1 converter.
- **Um pacote de técnica todo de zeros e uma câmera 2 de 16 bytes sob uma câmera 3 que começa dentro do cabeçalho dela**
  (BR 02652) eram dois defeitos em fila: o segundo só apareceu depois de tolerar o primeiro. A câmera 3 é o mesmo trecho
  lido por outro ponteiro, e o leitor real dá a mesma pose na câmera 2 e a mesma falha na 3 (x86 crua contra PPC).
- **`systemd-run ... > log` redireciona o `systemd-run`, não o serviço.** O log do serviço fica no `journalctl --user -u`.
  Para ter arquivo, o redirecionamento vai dentro do `bash -c` do serviço.

### Conversor global, junção 3: a prova de luta na PPC (24/11/2026)

- **`luta_caso.sh` e `compara_luta_caso.py` (`port/x360/tools`)** rodam o roteiro curto de um caso na x86 crua e na PPC
  pela imagem híbrida e comparam os valores de luta do `BT3_HASH` (hp, posições, relógio e `rnd`, as colunas 4 a 16 das
  linhas de 17 campos) e as imagens. **Os checksums das colunas 2 e 3 não servem entre x86 e PPC** (dependem da ordem dos
  bytes) e o `rnd` da PPC vem com as metades de 32 bits trocadas. A primeira versão só lia linhas de 3 campos (as de
  fora da luta), dizia "com valor de luta 0" em todo caso e nunca aprovaria uma luta real: o verificador tinha sido
  visto falhando, mas nunca visto passando num caso real. **Todo verificador também se vê passando num caso real
  conhecido, e "zero itens comparados" tem de ser falha.** A versão nova exige linhas de luta nos dois lados, diz quantos
  vblanks são comuns e quantos um lado tem a mais (a PPC pára no teto `LUTA_TP_PPC`) e olha o `rc.txt`. Não substitui o
  `compara.py` (F1). Pastas por variável (`LUTA_ROTEIROS`, `LUTA_SAIDA`, `LUTA_ARVORE`), nunca no código. Visto falhando: `hp`
  trocado numa cópia, PPC sem linhas de luta, `rnd` sem a troca de metades, arquivo ausente; passando: 2746 de 2746 no 70
  da BR e 14858 de 14858 no 122.
- **A imagem de PPC pela imagem híbrida sempre leva a troca dos ícones** (o `hibrido_instalar.c` chama `IsoConv_Entrada`,
  que troca `pzs3us1/00004.bin`, sem chave para desligar): nos casos de luta (`luta_caso.sh`) as imagens com botão na tela
  (HUD de técnica e de golpes) diferem da x86 crua só dentro da caixa do ícone (70 e 122 da BR: x 38..73, y 386..423;
  133 da BR: 27 x 35 px em x 432..458, y 367..401; o recorte mostra o círculo do PS2 contra o B do 360). Todo o resto da
  imagem e todos os valores de luta são iguais. O controle sem ícones é o mesmo roteiro na USA com a ISO `--sem-icones360`
  (caso `c58_usa`: 2600 de 2600 vblanks de luta iguais e 4 de 4 imagens iguais). Os roteiros de personagem escolhem
  por linha e coluna da grade da TeamSel, que muda de ISO para ISO (o 70 da BR não cabe na USA: "300 quadros sem time 0
  chara"): o roteiro da USA parte das posições do `rot-usa2`.
- **Nunca reescrever um script que um serviço de shell ainda está executando.** O bash lê o arquivo aos pedaços pelo
  deslocamento: trocar o texto no meio fez o serviço seguir para um pedaço errado (um `teste_hash_memoria.sh` virou
  `este_hash_memoria.sh`). Um arquivo por tarefa, e arquivo novo para mudar.
- `teste_hash_memoria.sh` precisa do `dados/` (com `disc/`) de uma rodada do `roteiros.sh` que ainda exista: o da
  `usa-f5_duelo` some; o do `duelo` serve. Visto passando e o mutante visto falhando (rc 1).
- O C3 (anel do EftBlade, heap#412 de +0x1334 a +0x25c0, e `BtlMgrChr+0x28f4`) sai **igual na 1.2.0**: não é do conv-global.
- **Os testes `teste_dublagens_*` leem ids e resultados esperados de um JSON fora do repositório** (R10, opção a):
  `BT3_DUBLAGENS_CASOS` ou `~/.config/bt3xbx/dublagens_casos.json`, uma seção por teste, rótulos `mod1` e `mod2`
  (argumentos `--dados-mod1`, `--dados-mod2`; o `teste_dublagens_limites` procura `mod1.iso` e `mod2.iso` em `--isos`).
  Módulo `dublagens_casos.py`: sem o JSON ou sem a seção o teste diz "PULADO" e sai 0 (nunca "tudo certo"); JSON
  ilegível sai com erro; chave faltando na seção dá `KeyError`. Visto falhando com a seção adulterada. Cuidado: a
  conversão foi feita sem os dados do jogo, então rodar os 22 contra as ISOs (no WSL) é a prova que falta.
- **Os 22 `teste_dublagens_*` contra as ISOs (24/11, no WSL): 12 não rodavam, por podridão e não por regressão do
  produto.** Nada os tinha exercitado desde 5/11 e a árvore mudou em volta: (1) os fontes de `src/` que eles compilam
  sem o port inteiro passaram a pedir `PORT_FIGHTER_CAPACITY` (modos de equipe), `PortGame_*` (BT4) e `Port_HbBpe`
  (carga híbrida), e o `btl_script.c` ganhou `for (int ...)`: `headless/teste_dublagens_compat.h` (por `-include`) e
  `.c` (funções fracas, perdem para quem já define a sua) entram nas compilações, e o `bocas` compila em gnu99;
  (2) os dois que espelham o `ConvCtx` em ctypes (`cameras`, `movimentos`) morriam com SIGSEGV porque a estrutura ganhou
  `medidas` no começo e campos no fim (folga de 4 KB no espelho). **Todo espelho ctypes de struct do produto precisa de
  teste que o confira ou de folga**; (3) o argumento `--conv-anterior` é um `conv_tool` **por teste**: o do commit pai do
  que criou o teste (a mensagem "slot: fim fora do arquivo" nem existe antes de 203d7307 e some do 1.2.0), nunca um
  só; (4) dois negativos deixaram de valer por decisão do produto (menu com 27 seções declaradas pela estrutura, textos
  fora de ordem aceitos pela receita estrita) e viraram positivos ou outra contagem; (5) o `.get` da seção de
  variantes só da ISO que as tem (o `KeyError` que só aparece depois de abrir os dados). Visto falhando com o JSON
  adulterado depois de compilar e abrir os dados (`fim_vif`: variantes 6 para 7; `fins`: chave `sentinela_vif` removida).
- **Tela de progresso da conversão: porcentagem em 0% por minutos e indicador parado em pé (console, 28/11).** O
  caminho híbrido (BR BETA2 crua, 4,19 GB) lia a origem inteira para conferir (uns 2 minutos) sem chamar o progresso
  nenhuma vez, e o giro andava por entrada convertida ou lote gravado, contadores que o híbrido nunca atualiza: ficava
  em `|` o tempo todo. **O giro de uma tela de espera anda pelo relógio, a cada quadro; o que diz se o trabalho avança é
  a barra**, e esta tem de cobrir todas as etapas (no híbrido, três terços iguais em bytes: conferir a origem, copiar e
  converter, reler, em `Hb_Progresso`) e nunca voltar (`IsoContas_Porcento` guarda o maior já mostrado, e a USA
  recusada no fim da passagem que cai no híbrido não puxa a barra para trás). Prova sem o jogo:
  `teste_progresso_hibrido.py` roda o núcleo real sobre uma origem sintética de zeros, com E/S em memória e o inventário
  trocado por uma tabela (o manifesto exige a sequência de índices da família, quase toda de arquivos vazios), e
  `prova_tela.py` confere o giro pelo relógio; as duas vistas falhando no código de antes. Sem a ISO, o caminho da USA
  fica provado só pelo `teste_iso_console.py` (WSL), que já exigia 101 valores, de 0 a 100, sem retrocesso.

### Divisão por zero no código do jogo no 360

A aritmética de float do código do jogo no 360 usa o FPU, não o modelo PS2 da x86 e da PPC headless. Uma divisão por zero vinda dos dados pode produzir infinito ou NaN onde o PS2 devolve o maior número finito com sinal. A animação 0x14B do Goku 220 tem duração zero: `frame / length` contaminou a pose e travou o laço angular da câmera. Na decisão 52, `BtlAnim_GetProgress` usa o modelo PS2 para duração zero e `Mathf_WrapAngle` protege contra entrada não finita. Ao investigar outras divisões, confira os operandos e os destinos antes de generalizar a correção.
