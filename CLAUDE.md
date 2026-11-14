# bt3xbx: port do BT3 para Xbox 360

Fork do [Tenkaichi3Decomp](https://github.com/z3xox/Tenkaichi3Decomp) (port de PC sobre a decomp
BT3-Decompiled) com um backend de Xbox 360 (RGH, `.xex` de título). Plano em `docs/x360/plano.md`,
decisões numeradas em `docs/x360/decisoes.md`, estudos em `docs/x360/pesquisa/01..04`.
**`docs/x360/guia-de-port.md`**: setup, ferramentas, processo, método com agentes e aprendizados, para
acelerar outros ports. Todo aprendizado que custou uma rodada entra lá no mesmo commit da correção.
O que vem do upstream (`src/`, `include/`, `port/` fora de `port/x360/`, `docs/` fora de `docs/x360/`)
segue as regras dele (`docs/agent_rules.md`, `docs/port/`).

## Regras do projeto

- Tudo em português, sem travessão em texto público e nos documentos do projeto.
- Commits atômicos, mensagem em português com o porquê, **sem nenhuma atribuição ao Claude**
  (nada de `Co-Authored-By` nem `Claude-Session`). Identidade local do repo: conta pessoal Lucas-Tito.
- Repositório **público** (desde 30/10/2026): nada pessoal (IPs, caminhos, nomes de máquinas) entra em commit nem em release; isso fica em
  `~/.config/bt3xbx/maquinas.env` (não versionado, modelo em `port/x360/maquinas.env.example`). `gh`/push só pela conta pessoal:
  `GH_TOKEN=$(gh auth token --user Lucas-Tito) git push ...`, sem trocar a conta ativa do `gh`. Quem faz o push ao
  GitHub é quem orquestra, depois de revisar e reconferir (nada pessoal, nada do jogo, árvore limpa); agente lançado não
  faz push ao GitHub (o `troca` do WSL continua como está). O que o usuário final lê (README, pacote, textos de issue)
  segue esperando a auditoria do mantenedor antes de subir. **Quem orquestra não trabalha direto na `main`** (11/11):
  tudo vai no branch `dev`, que é o que sobe; branch separado só quando a frente precisar (por exemplo uma build que vai
  ao console isolada), sem prefixo de agente; a `main` avança pelo mantenedor. (A configuração de modo automático da máquina recusa push na `main`, e o mantenedor preferiu manter.)
- **Nenhum byte do jogo no repositório nem no release** (ISO, ELF, AFS, dados extraídos). O usuário
  fornece a própria ISO USA SLUS-21678.
- Pode subir build no console por FTP sem pedir; se demorar, parar e perguntar. Antes de apagar algo
  no console, listar e identificar o conteúdo.
- Merge do upstream só de propósito (`git merge upstream/main`), nunca automático.
- **Tudo do projeto mora dentro do repo** (12/11): worktree novo em `.worktrees/<frente>` (nunca irmão em
  `~/Documentos`), e o que não se versiona (logs, capturas e ambientes do console, builds de console, o que vem do
  WSL) em `local/`, os dois no `.gitignore`. Worktree cujo branch já entrou no `dev` e está limpo se remove
  (`git worktree remove`, o branch fica). `local/` tem imagens do jogo: nunca `git add -f` ali.

## Agentes

- Todo agente lançado escolhe o modelo. Tarefa manual ou mecânica (varrer log, ler arquivos, montar pacote ou
  ambiente, implementar com especificação fechada, testes com mutantes descritos) vai para `model: "sonnet"`; quem
  lança fica com a avaliação do que voltar. O modelo maior só para julgamento fino (desenho, revisão adversarial de
  verificador), dizendo por quê.
- O gancho em `.claude/settings.json` recusa qualquer chamada de agente sem `model` (menos o `fork`, que herda o
  modelo de quem lança).

## Passagem de chat

Quando o contexto estiver grande, quando o mantenedor pedir ou antes de parar por muito tempo, passar o que só está no
contexto (detalhes no guia, seção 4, "Passagem de chat"): decisões no `decisoes.md`, aprendizados no guia (mesmo
commit), e o estado (frentes do Codex, console, pendências com o mantenedor) na memória `passagem`, um arquivo só,
sobrescrito, escrito a partir do `port/x360/tools/status_wsl.sh` e não de lembrança. Chat novo: ler a memória `passagem`
e rodar o `status_wsl.sh` antes de agir.

## Console

Xbox 360 RGH com dashboard (FreeStyle/Aurora) e DashLaunch (o plugin **xbdm** do XDK abre o jogo daqui; modelo, kernel, versões e pasta do jogo ficam no `maquinas.env`, não aqui). Rede por **cabo** (IP por DHCP, achar pela porta 21). Relógio zerado: não usar datas.

## Toolchain (Linux, sem Windows)

- XDK 2.0.21256 extraído em `~/Documentos/CollectionUI/sdk/XDK` (nunca copiar para o repo).
- Imagem Docker `collectionui-xdk:light` (wine 11.18, `cl.exe` 16.00.11886 PPC). Modelo de build:
  `~/Documentos/hiddriver/tools/build.sh` (monta `lib/xbox` inteiro só leitura, roda como root,
  `chown` no fim). Não fixar `WINEPREFIX` nem usar `--user`. O wine da imagem veio do master sem tag:
  fazer backup antes de reconstruir.
- Cadeia: `cl` → `link -XEX:NO -MAP` → `imagexex -config:xex.xml`. Nunca `<dvdxgd2/>` em
  `mediatypes` (o console recusa o `.xex`). `imagexex -dump` não aceita `-nologo` junto.
- `cl.exe` em modo C (`-TC`) é **C89**; `char` é signed; `inline` não existe em C (`__inline`).
  O código do jogo é `gnu89` para GCC. Troca de bytes: `__loadwordbytereverse` (`ppcintrinsics.h`).
- Compilar Release para o console (`d3d9d.lib` espera XBDM).

## Deploy (FTP da FreeStyle)

`xbox`/`xbox`, só com o console parado na FreeStyle, uma conexão por vez, sem `QUIT` (usar
`close()`), sem `REST`, `RETR` só depois de `CWD`. Envio: nome temporário → `DELE` → `RNFR`/`RNTO`
→ conferir md5. Abrir o `.xex` pelo xbdm: `port/x360/tools/xbdm_console.py` (`estado`, `abre`, `espera`, `fila`; regras no
guia, "O xbdm no console"): só abre com o console na dashboard, toda abertura sai com vigia que termina sozinho, nada
de captura de tela nem leitura pelo xbdm durante abertura que mede tempo, e sessão livre ou de mão do mantenedor não se
toca.

## Lições do 360 que custaram rodadas

- `main` nunca retorna; em falha, laço com cor de tela por fase.
- Log em arquivo: o diário (`port/x360/src/diario.c`) guarda as linhas num anel em memória e uma thread de baixa
  prioridade grava em lote; `Diario_Descarregar` no filtro de exceção e na saída. Gravar com flush por linha na
  thread do jogo custava uns 30 ms por linha e engasgava os menus (F5, etapa 8); `BT3_LOG_SINCRONO=1` volta a esse jeito.
  `SetUnhandledExceptionFilter` registrando `Iar`, `Lr` e endereço acessado, resolvidos pelo `.map`. **Fazer o programa dizer onde
  morreu antes de adivinhar.**
- Sem pipeline fixo: tudo é shader. Texturas lineares precisam de `D3DFMT_LIN_*`.
- XAudio2 mora nas threads de hardware 4 e 5: nada de I/O lá. Dados XMA em `XPhysicalAlloc` com
  alinhamento 0. No crash, `StopEngine`.
- Nunca bloquear a thread de desenho (a Guide congela o console). Buffers de UI do sistema fora da pilha.
- Dados little-endian se leem byte a byte; acesso não alinhado no PowerPC pode falhar.
- `game:\` é a pasta do `.xex`; outros volumes só existem depois de `ObCreateSymbolicLink`.
  FATX: nome até 42 caracteres, arquivo até 4 GB, poucas centenas de entradas por pasta.
- Sair para o dashboard: desmontar threads, áudio e texturas, depois `XLaunchNewImage(NULL, 0)` de
  outra thread (é `NORETURN`).
- Todo `.obj` depende de todos os headers e do Makefile (já saiu binário misto).

## Lições das ferramentas do port que custaram horas

- Diagnóstico do projeto: `environment.txt` configura o título, `output.txt` recebe stdout/stderr e
  `bt3xbx.log` mantém o diário. Modelos para copiar ao console usam `environment_*.txt`.
  Conteúdo e chaves continuam em português. O título só lê o nome atual da configuração.
- Ambientes de console (regra no `AGENTS.md`): ISO `game:\bt3-x360.iso` (nunca `bt3_convertida.iso`), roteiro na raiz
  (`game:\f5_duelo.txt`), `BT3_NOMOVIE=1` em roteiro que não mede a abertura e `BT3_DESBLOQUEIO=1` em roteiro que
  inclui o `boot.txt`. Conferir isso antes de subir ambiente feito pelo Codex. **Roteiro só quando a prova precisa
  dele** (medir, comparar aberturas, alcançar o que a mão não alcança); tela e aviso se conferem à mão.

- **Roteiros na PPC: `SEMMAPA=1`, nunca `PPC=1`.** A PPC com o mapa passa do menu principal e trava no Flash da tela
  seguinte, que o mapa por posição não inverte: uma hora por roteiro sem resultado (a etapa 5a da F4 perdeu quatro).
  A PPC sem mapa para na guarda em minutos. Detalhes no guia, "Roteiros na etapa 5a da F4".
- **Emulador no WSL só pela vez: `~/vez.sh COMANDO`, até 4 juntos** (3 adotado em 04/11; 4 testado em 05/11 e adotado
  em 06/11; o número vale de `/home/codex/vagas`, e `echo 3` nele volta a 3 se a memória do WSL passar de ~7 GB).
  Nada de `qemu` ou `roteiros.sh` solto fora da vez: dois juntos sem controle já travaram o WSL. Nada de
  `wsl.sh enviar` com um `roteiros.sh` rodando.
- **Rodada do tamanho da mudança** (regra no `AGENTS.md`, 07/11): roteiros repartidos entre as vagas, o lado
  provado igual pela comparação dos objetos não se refaz (`REUSA=x86`), correção localizada pede rodada localizada.
- **Disco do WSL: cada agente limpa as próprias rodadas julgadas sem pedir** (regra no `AGENTS.md`, 06/11);
  a compactação do `ext4.vhdx` (desliga o WSL) é de quem orquestra, num intervalo sem rodada. No Windows, nada se
  apaga sem listar e o mantenedor aprovar.
- **Todo verificador tem de ser visto falhando de propósito** (entrada estragada numa cópia) antes de valer: na F4
  o `roteiros.sh` dava "ok" com erro de conversor e nunca saía com 1.
