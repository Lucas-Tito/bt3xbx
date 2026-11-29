# Ambientes do BT4 no console (etapas 3 e 4, parte A)

Preparados no Linux/WSL, sem XDK, sem envio e sem execução no console. Quatro `environment_<nome>.txt` para copiar,
um de cada vez, como `game:\environment.txt` (reiniciar o título entre um e outro; sem xbdm, abrir o `.xex` é manual).
Nenhum leva roteiro, e por isso nenhum leva `BT3_ROTEIRO`, `BT3_DESBLOQUEIO` nem `BT3_DEMO`: menu, tela e luta
jogados à mão se conferem sem roteiro, e os quatro casos abaixo são exatamente isso (a seção de cada ambiente diz o que
seria o roteiro e por que não é preciso). `confere_ambientes_bt4_etapa4.py --autoteste` confere as chaves e vê cada
estrago ser recusado.

## O que vai por FTP e quanto ocupa

| Arquivo (em `game:\`) | Bytes | Observação |
|---|---|---|
| `bt4-x360.000` | 4.026.531.840 | parte 1 da imagem de teste do BT4: 0xF0000000 bytes (o FTP do console truncou a de 4.294.965.248 em 0xFFF00000, 12/11/2026) |
| `bt4-x360.001` | 1.890.992.128 | parte 2 |
| `bt4-x360.idx` | 56 | índice: o leitor deriva os nomes das partes dele |
| `environment_*.txt` | 190 + 206 + 351 + 338 | os quatro ambientes (1.085 bytes) |
| `default.dat`, `default.swap` | 38.224 e 56.504 | da build PPC deste commit (`bt3_ppc.dat`, `bt3_ppc.swap`) |
| `default.xex` | não medido | só existe na build do XDK (revisão no Linux); o ELF PPC tem 16.810.628 bytes e o `.xex` sai comprimido, então até uns 17 MB |

- Nome novo (decisão 40, 11/11/2026): a imagem do BT4 se chama `bt4-x360.*`, sem "bt3" no nome. O conteúdo é o mesmo:
  o índice não guarda nome, e o leitor deriva as partes dele (tira `.idx`, acrescenta `.000`). Quem já enviou a imagem como
  `bt3-x360.iso.000`, `.001` e `.idx` pode renomear as três no console (as partes e o índice juntos) ou reenviar; o leitor ainda
  acha o nome antigo (`bt3-x360.iso.idx` é o nome das partes do BT3), mas os ambientes novos apontam o `bt4-x360.idx`.
- Imagem de teste: **5.917.524.024 bytes (5,511 GiB)** em 3 arquivos. Nenhuma parte passa de 4 GiB (a maior fica 2.048
  bytes abaixo). Pede 5,6 GiB livres no disco, fora a ISO do BT3 (`game:\bt3-x360.iso`), que já está lá e não se reenvia.
- Os dados do BT4 não ficam em `game:\gamedata`: a imagem tem tudo (perfil, elenco, arenas), e o leitor escolhe o perfil
  pelo `native-disc.json` dela. A ISO do BT3 e a imagem do BT4 convivem na mesma pasta porque o leitor procura os dois nomes (`bt4-x360.idx` e `bt3-x360.iso`) e,
  com os dois presentes e bons e nada mandando, fica com o do BT4 (decisão do mantenedor, 12/11/2026; antes ficava com o do
  BT3); os ambientes do BT4 mandam do mesmo jeito: `BT3_ISO=game:\bt4-x360.idx`. O `bt3controle` manda o BT3
  (`BT3_ISO=game:\bt3-x360.iso`), então segue abrindo o BT3 com as duas na pasta.
- Entradas em `game:\` depois de tudo: `default.xex`, `.dat`, `.swap`, `bt3-x360.iso`, três da imagem, o
  `environment.txt`, `output.txt`, `bt3xbx.log` e quatro pastas de save: 14 itens na pasta do jogo (FATX aguenta poucas
  centenas por pasta). Cada save do BT4 cria `bt4\card1\BASLUS-21678DBZT3` (3 arquivos) e `native-bt4-custom.bin` dentro da
  pasta do ambiente.
- Pelo FTP da FreeStyle valem as regras de sempre (CLAUDE.md): nome temporário, `DELE`, `RNFR`/`RNTO`, conferir md5; com
  quase 6 GB, se a transferência demorar, parar e perguntar.

Todos usam saves **inéditos**, um por ambiente (`game:\sv_b4e4<nome>`, 14 a 18 caracteres, longe dos 42 do FATX): o
primeiro `START`/`X` no título cai no New Game, e o "criar o save?" pede `ESQUERDA` e `X` (o diálogo começa no "não").
Não reutilizar a pasta de um ambiente em outro. Se a pasta já existir, é de uma rodada anterior: dar outro nome ao ambiente.

Chaves em comum: `BT3_LOG=1` (o `bt3xbx.log` é o diário; sem ele as chaves de diagnóstico não valem) e `BT3_NOMOVIE=1`
(sem os filmes do título). O resto vem dos padrões do console (`posix360.c`: GPU, VU1, som, 16:9).

Botões (PS2 do jogo para o controle do Xbox): X do jogo = A, círculo = B, quadrado = X, triângulo = Y, L2 = LT, R2 = RT,
Select = Back. As instruções abaixo usam os nomes do Xbox, com o do jogo entre parênteses quando ajuda.

## 1. `bt3controle`: o BT3 de hoje, o controle da rodada

- Mostra o BT3 USA como a build de hoje o roda, para separar o que é do BT4 do que já era. `BT3_ISO=game:\bt3-x360.iso`.
- Fazer: título, New Game (ou Continue se o save existir), menu principal, **Duelo simples** (um jogador contra COM, quaisquer
  lutadores e arena) até o fim da luta, resultado, voltar ao menu e sair do jogo pelo caminho de saída da build.
- Roteiro: **não**. Nada ali precisa de entrada exata nem de repetição; qualquer coisa que se veja numa luta jogada à mão
  vale. O roteiro serviria só para repetir a mesma luta quadro a quadro, e isso este controle não pede.
- Olhar: o mesmo que no `bt4menu`, para comparar lado a lado (menu, tempo de carga, luta, sair sem travar a Guide).

## 2. `bt4menu`: o BT4 até o menu e um duelo 1x1

- Imagem de teste, `BT3_IMAGEM_TESTE=1` (o leitor registra no diário que é imagem de teste; sem a chave ele recusa).
- Fazer: título, New Game, menu principal do BT4, **Duelo** (quarto item a partir do topo), dois lutadores à escolha (em cada
  lado: A escolhe, A de novo nas telas de conjunto de itens e de cor), arena à escolha, luta 1x1 até o fim, resultado, menu.
- Roteiro: **não**. O que se prova aqui é que o jogo chega, carrega e luta; isso se vê jogando. Os roteiros de menu já
  rodaram pela mesma imagem na x86 e na PPC (`ensaio_jogo_imagem_bt4.py menu` e `duelo`); o console confere o resto.
- Olhar: o menu desenha inteiro e responde; o duelo carrega sem tela preta longa, a luta anda sem engasgo, o resultado e a
  volta ao menu funcionam; `bt3xbx.log` sem linha de falha.

## 3. `bt4equipe`: luta em equipe com tela dividida de 2 vistas

- Imagem de teste, o mesmo trio de chaves do `bt4menu`.
- **Nenhuma chave `BT3_TAG_*`.** No console o Tag Team vem do menu (`PORT_X360`: `Port_TagAvailable` devolve 1). As chaves do
  `ensaio_jogo_imagem_bt4.py equipe` (`BT3_TAG_TEAM`, `BT3_TAG_PLAY=2`, `BT3_TAG_VIEWS=2`, `BT3_TAG_ROSTER=2,2`,
  `BT3_DEMO`) só montam a luta de demonstração do jogo sem janela (`headless.c`), onde não há menu. `BT3_TAG_TEAM`, além
  disso, ligaria no console a fila rápida de arquivos (`file.c`), um caminho que a prova não cobre, e
  `BT3_TAG_LEGACY_LOADING` e `BT3_DEMO` são só da prova sem janela (quadros iguais entre a x86 e o qemu). Por isso ficam de fora.
- Fazer, com **dois controles ligados**: no menu principal, apertar **Back** (Select no jogo; é o "Mod Menu Button" do Tag Team, e o menu
  escreve o nome do botão numa linha embaixo) abre a página "Luta em equipe"; escolher **Luta em equipe**, depois **Dois jogadores**, e na página de preparo
  ("Escolher lutadores") montar as equipes (a prova sem janela usa 2 contra 2) e começar. A tela divide em duas vistas.
- Roteiro: **não**. A divisão da tela, o HUD por metade e a troca de lutador se veem à mão; o roteiro `f9_equipe2.txt` já
  prova a mesma luta nas duas builds e a diferença de ler dois controles reais só aparece com dois controles reais.
- Olhar: duas vistas, cada uma com a câmera do seu lutador e o seu HUD; a troca de lutador da equipe; nenhuma vista cobre a
  outra; o Back volta ao menu. Não conferi no emulador a ordem exata dos botões da página de preparo (a leitura do código
  mostra as páginas 1 a 3 em `menu_a.c`); se algo divergir, anotar a página e o botão.

## 4. `bt4recusas`: as arenas 11 e 46 e a técnica 4 do Broly SSJ3

A imagem de teste aceita, sem prova de equivalência com o leitor do jogo, três receitas de teste (formato em
`docs/x360/formatos/imagem-bt4.md`): as duas do cenário (arenas 11 e 46) e a de câmera de efeito (a câmera da técnica 4 do
Broly SSJ3, personagem 209, `pzs4us2/02209`). Este ambiente é a prova no console de que essas receitas servem para jogar.
`BT3_LOG_ABRIR=1` a mais: o `bt3xbx.log` lista toda abertura que a imagem recusou, para achar a causa se algo falhar.

- Roteiro: **não**. Não é preciso desbloquear nada (conferi no emulador com o save novo, sem `desbloqueia`: as duas arenas e
  o Broly SSJ3 aparecem e abrem), e tudo se vê numa luta jogada.

**Onde ficam as arenas na grade** (a grade de arenas aparece depois que os dois lados escolhem; o cursor começa no canto
superior esquerdo, linha 1, coluna 1; as linhas e colunas abaixo contam a partir de 1):

| Arena | Nome na tela | Posição | Como chegar |
|---|---|---|---|
| 46 | Archipelago - Noon | linha 7, coluna 1 | BAIXO 6 vezes |
| 11 | Archipelago - Evening | linha 7, coluna 2 | BAIXO 6 vezes e DIREITA 1 vez (a vizinha da 46) |

Escolher com A. **Duelo normal**: arena carrega, a luta começa e segue. Conferido no emulador (x86): a 11 abre a luta em
Duelo normal; a 46 foi posicionada e fotografada (nome certo na tela).
**Equipe dividida (se o modo alcançar):** pelo menu do `bt4equipe` (Back, Luta em equipe, Dois jogadores), a grade de
arenas da equipe é a mesma lista na mesma ordem (o `TeamSel` usa a grade do catálogo, `plano/F9/05-arenas.md`), então as
posições são as da tabela. Isso eu li no código e **não rodei no emulador**: conferir no console e dizer se a posição ou o
carregamento diferem.

**Como chegar ao Broly Super Saiyan 3** (personagem 209): no Duelo, na seleção de lutador, o cursor do jogador 1 começa no
canto superior esquerdo (linha 1, coluna 1). (Num save novo; o cursor guarda a última escolha.) As linhas 14 a 16 da
grade não têm célula e o cursor as pula: apertar **BAIXO 13 vezes** leva à linha 17, onde a coluna 1 é o **Broly** (base,
personagem 188) e a coluna 2 é o **Broly Super Saiyan 3** (209): **DIREITA 1 vez**. Escolher com A; abre o quadro de conjuntos de
itens e depois a cor; escolher o oponente à vontade. (Conferi no emulador x86 pelo estado da seleção: lado 0 na linha 16,
coluna 1 contadas de 0, com `chara` 209.)

**Técnica 4 (Ultimate Blast) do Broly SSJ3:**
- Botão: **LT + baixo (direcional ou analógico esquerdo) + Y** (no jogo, L2 + BAIXO + triângulo; a entrada é o comando 110,
  `BTLC_CHARGE_BLAST_D`, que dispara o slot 4 em `BtlAct_CheckTechniqueInput`). Com LT + Y sem direção sai a técnica 2, e
  com LT + CIMA + Y a técnica 3 (slots 2 e 3).
- Para o slot 4 sair, o código (`BtlAct_CanUseTechnique`) exige: o modo de poder máximo ligado (a flag 6 do lutador, que
  `BtlMember_SubMaxPower` esvazia; no BT3 deve ser o Sparking!), ki para o custo, o lutador livre (fora de golpe) e, pelo que li, o
  alvo travado. Ligar o Sparking! antes pelo comando do jogo original e encher o ki; **não conferi** no console qual é o botão do
  Sparking! nem se o ki chega.
- Olhar: a técnica sai, a **câmera da técnica não trava nem corta** (a câmera de `pzs4us2/02209` é a que a receita de teste
  converte só em parte: chaves completas, contagem declarada mantida), o golpe acerta e a luta continua depois, sem tela
  preta nem volta ao menu.

**O que olhar nas arenas 11 e 46:**
1. a arena carrega e a luta segue (sem travar na carga, sem cair);
2. **colisão com o chão e com as bordas**: os dois lutadores pisam no chão (não afundam nem flutuam), andam até as bordas
   e não passam delas nem caem no vazio, e o salto e a queda terminam no chão;
3. o céu, a água e os objetos da arena aparecem inteiros (as receitas de teste só mudam a lista de partes do cenário);
4. repetir uma vez com a outra arena e com o Duelo e a equipe dividida; anotar o `bt3xbx.log` de cada uma.

## Como registrar

Para cada ambiente: o commit e o carimbo da build, o `environment.txt` usado, a pasta de save, o `bt3xbx.log` (renomeado
antes do ambiente seguinte) e a foto ou o relato do que se viu em cada item de "Olhar". Nada disto entra no git: nenhum
byte do jogo, e as imagens e os logs do console ficam fora do repositório.
