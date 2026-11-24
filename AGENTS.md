# bt3xbx: instruções para agentes que trabalham no WSL

Port do Dragon Ball Z Budokai Tenkaichi 3 (PS2) para o Xbox 360. Você roda no WSL do Windows, como o usuário
`codex` (sem sudo), no clone `/home/codex/bt3xbx`. Os dados do jogo (`gamedata`, `disc`, `asm`, `assets`) são links
para `/srv/bt3/dados`, só leitura: não tente escrever neles. As referências dos roteiros ficam em `~/referencias`. O mesmo repositório tem um `CLAUDE.md` com o contexto do projeto: **leia-o**, ele vale para você também,
menos o que fala de `wsl.sh` (isso é do lado Linux: aqui você roda os comandos direto) e da build do 360 (que não
existe no WSL; ela é feita e conferida no Linux, na revisão).

## Antes de começar

- O índice do plano é `docs/x360/plano.md`. Leia só ele e o arquivo da sua tarefa (em `docs/x360/plano/`), não o
  plano inteiro.
- O guia de port (`docs/x360/guia-de-port.md`) tem as ferramentas (seção 2), o processo (3) e as armadilhas que já
  custaram horas (5 e 6). Leia as seções que a tarefa citar, e procure (grep) no guia antes de investigar algo do zero.
- Veja como etapas parecidas foram feitas pelo histórico (`git log`, `git show`): a 9a e a 9b são o modelo.

## Regras obrigatórias

- Tudo em português. **Nunca use travessão** (o caractere U+2014) em texto, comentário ou mensagem de commit.
- **Nenhuma atribuição** em commit: nada de `Co-authored-by`, nada que cite Codex, ChatGPT, OpenAI, Cursor, Claude ou
  qualquer ferramenta. A identidade do commit é a do repositório.
- **Nenhum byte do jogo no repositório** (ISO, ELF, AFS, dados extraídos, imagens capturadas). Os dados ficam fora
  do git (`gamedata/`, `disc/`, `port/build/`, `~/`).
- O código vindo do upstream (`src/`, `include/`, `port/` fora de `port/x360/`) só muda **dentro de
  `#ifdef PORT_BIG_ENDIAN`** (ou `PORT_X360`), com a linha original no `#else`. Uma macro que mude o texto original
  fora do `#ifdef` não vale.
- A seção `.text` da build x86 sem janela só pode mudar por código de teste (`port/x360/headless/`), provado pelos
  objetos iguais sem a depuração (`objcopy --strip-debug` e `cmp` contra a base). A referência atual está no índice
  do plano ou no arquivo da última etapa.
- **Roteiros na PPC: `SEMMAPA=1`, nunca `PPC=1`.**
- **Emulador só pela vez: `~/vez.sh COMANDO`, até 4 juntos** (o número vale de `~/vagas`; não fixe outro). O `vez.sh`
  espera uma vaga livre (a vaga 1 é a antiga `~/wsl.lock`) e devolve o código do comando. Nada de `qemu-ppc` ou
  `roteiros.sh` solto fora dele: dois sem controle já travaram o WSL. Script de rodada não pode recusar outro `qemu`
  rodando nem recusar uma vaga que o `vez.sh` deu (nada de `BT3_VAGAS=3` ou guarda "só vagas 1 a 3").
- **Rodada do tamanho da mudança, repartida entre as vagas** (mantenedor, 07/11):
  - **reparta:** roteiros independentes vão em grupos, uma chamada do `~/vez.sh` por grupo, em paralelo (cada grupo
    com a sua pasta de saída). Nada de uma fila única de horas numa vaga com as outras livres;
  - **não refaça o lado provado igual:** se a comparação dos objetos sem depuração mostrar a x86 idêntica à da última
    rodada aprovada (do mesmo roteiro e da mesma referência), rode só a PPC (`REUSA=x86` sobre uma cópia das saídas
    aprovadas, numa pasta nova; veja no guia as armadilhas do `REUSA=x86`) e cite a rodada de onde veio a x86;
  - **correção localizada, rodada localizada:** mudança em um arquivo de produto pede os roteiros que passam por ele
    mais dois ou três de controle, não os 19. A regressão completa fica para quando o produto mudou em vários pontos
    desde a última completa aprovada, e mesmo assim repartida;
  - se a ferramenta não permitir algum desses cortes, diga no relatório o que faltou nela em vez de rodar tudo.
- **O que o `roteiros.sh` já corta sozinho** (mantenedor, 23/11; chaves no cabeçalho dele): a PPC não calcula o hash da
  memória inteira por vblank (`BT3_HASH_MEMORIA=0`; `HASH_MEM=1` devolve); com `IMG` o GS roda só até a última imagem da
  lista (`BT3_GS_ATE=imagens`; `GS_CORTE=0` desliga), e o resumo diz onde foi o corte e que depois dele a memória e os
  quadros não incluem o estado do GS; e a x86 que não depende da PPC (a, b, gdb, x86r) corre junto, com a PPC e a x86 da
  memória começando já no rastro da x86 (a) quando há `ISO=` (`PIPE=0` volta a uma de cada vez, `PARALELO=N` limita).
  Tudo dentro da mesma vaga do `vez.sh`: não peça vaga a mais por causa disso.
- **Todo verificador novo tem de ser visto falhando de propósito** (entrada estragada numa cópia) antes de valer.
- Todo aprendizado que custou uma rodada entra no guia, no mesmo commit da correção.
- Processo longo: rode com `tee` para um log em `~/` (o `/tmp` do WSL some quando a distribuição para).
- **Disco: limpe as suas rodadas sem esperar ninguém** (mantenedor, 06/11). O disco do WSL mora no C: do Windows; as filas
  param abaixo de 40 GB livres no C:. Ao armar uma rodada nova, e sempre que o C: passar abaixo de 60 GB:
  - **pode apagar** as saídas das **suas** rodadas já julgadas e superadas por uma posterior, guardando antes os
    pequenos (logs, tabelas, resumos, carimbos) e apagando os pesados (ISOs, imagens, bancos, dumps, builds);
  - **mantém sempre** a última rodada, as referências aprovadas e toda rodada citada como pendência aberta no
    relatório ou numa decisão;
  - **nunca toca** em `/srv/bt3/dados`, nas saídas e worktrees de outra frente, nem no Windows;
  - mede o C: antes e depois e lista no relatório o que apagou e quanto liberou.
  Compactar o `ext4.vhdx` exige desligar o WSL: não é com você.
- **Esperar é com o shell, não com você** (para esperas curtas; as longas, veja o item seguinte). Para esperar a trava, um serviço ou um processo, rode **um único
  comando bloqueante** em primeiro plano, com o maior tempo limite que a ferramenta aceitar, que só devolve quando
  acabar e imprime só o fim: o próprio `flock ~/wsl.lock <comando>`, ou um laço como
  `while pgrep -f bt3-xxx >/dev/null; do sleep 300; done; tail -5 ~/log`. Se o tempo limite cortar, rode o mesmo
  comando de novo, sem ler logs no meio. Nada de conferir de tempo em tempo (cada olhada gasta a cota sem avançar)
  nem de lançar vários `flock` em segundo plano: a ordem em que pegam a trava não é garantida. Junte os passos
  dependentes num script só, dentro de um `flock`.
- **Espera longa não é com você: arme, marque e termine.** Se o próximo passo depender de algo que leva mais de uns
  20 minutos (a trava do emulador, um serviço seu, uma rodada no Deck), arme o trabalho como serviço que espera sozinho
  e grave em `~/espera/<tarefa>` (o nome da tarefa da fila) **uma linha** com um comando de shell que sai com 0
  enquanto for para continuar esperando, por exemplo `systemctl --user is-active --quiet bt3-xxx.service` ou
  `ssh deck pgrep -f f7_pilotos.sh`. Deixe no relatório o estado e o que fazer com o resultado, e **termine a sessão**.
  A fila espera de graça e chama você de novo, com o pedido de julgar e entregar, quando o comando sair diferente de 0.
  Ficar em laço esperando (mesmo com um comando bloqueante repetido) relê todo o contexto a cada volta e gastou a
  cota de um dia inteiro em 29/10.
- Não mexa no console (FTP) sem a tarefa pedir.
- Arquivos de diagnóstico do projeto: `environment.txt` (entrada), `output.txt` (saída) e `bt3xbx.log`.
  Modelos para copiar ao console usam `environment_*.txt`; não há leitura alternativa dos nomes anteriores.
- **Modelos de ambiente para o console** (erros que já custaram rodadas no console, o último em 06/11):
  - **Roteiro só quando a prova precisa dele** (mantenedor, 11/11): medir, comparar aberturas entre si ou chegar a um
    ponto que a mão não alcança. Tela, aviso, recusa ou caixa do sistema se confere à mão, sem `BT3_ROTEIRO`: o
    roteiro só alonga a abertura e ainda exige cartão vazio (o `opcoes.txt` dos ambientes de mods não servia para as
    telas e travou a 2ª abertura do pacote no título, com o save da 1ª no cartão). Diga no LEIA-ME por que cada
    ambiente leva roteiro.
  - A ISO convertida no console é `game:\bt3-x360.iso`. O nome `bt3_convertida.iso` dos modelos antigos (F5, F6, F8)
    não existe mais: não copie a linha `BT3_ISO` deles (sem ela, o título acha a ISO sozinho).
  - Os roteiros ficam na raiz da pasta do jogo: `BT3_ROTEIRO=game:\f5_duelo.txt`, não `game:\roteiros\...` (essa
    pasta não existe no console). Os incluídos (`boot.txt`, `f7_dois_inicio.txt`...) vão junto, na raiz; liste-os.
  - **Roteiro que não mede a abertura não espera por ela**: `BT3_NOMOVIE=1` em todo ambiente de roteiro (nunca
    `-BT3_NOMOVIE`), salvo quando a pergunta é o próprio vídeo de abertura.
  - **Roteiro que inclui o `boot.txt` passa pelo `desbloqueia`**: o ambiente leva `BT3_DESBLOQUEIO=1` e uma pasta de
    saves vazia. Sem a variável, o roteiro para na tela vermelha de falha (`boot.txt:19`; custou a rodada do pacote de
    mods em 09/11).

## Como entregar

- O remoto é `troca` (`/srv/bt3/bt3xbx.git`, um repositório local; não há acesso ao GitHub). Comece com
  `git fetch troca` e trabalhe no branch que a tarefa der (por exemplo `codex/9c-evo`), a partir de `troca/main` ou do
  branch existente com esse nome.
- Commits atômicos, mensagem em português explicando o porquê, como os do histórico.
- Ao terminar, `git push troca <branch>`. **Nunca** empurre para `main`: a revisão traz o branch, confere e envia ao
  GitHub.
- **A conferência oficial é sua:** rode os comandos do critério da tarefa (`roteiros.sh` com `SEMMAPA=1`, `save_mc.sh`
  e os outros), com as builds do commit final, até saírem "tudo certo". Não entregue como pronto o que não passou;
  se não passar, diga o que falta.
- Ao terminar, escreva o relatório em `~/entrega-<tarefa>.md`: os commits, o que ficou provado e como (a tabela da
  rodada final), o que não ficou provado, as perguntas com a opção conservadora aplicada, os verificadores vistos
  falhando e o sha1 da `.text` da x86. Deixe o git limpo e nenhum processo rodando.
- Se travar além do dobro do tempo previsto, registre o estado e as hipóteses no relatório, commite o que estiver
  provado e pare.
