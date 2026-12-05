# Decisões do port para Xbox 360

Numeradas e com o porquê; o que foi recusado também fica. Hipótese que se provou errada não se
apaga: ganha nota dizendo o que se viu.

## 1. Fork do Tenkaichi3Decomp, não submódulo (09/10/2026)

O `bt3xbx` nasce do histórico do [Tenkaichi3Decomp](https://github.com/z3xox/Tenkaichi3Decomp)
(remote `upstream`). O port de PC já roda o jogo inteiro e tem o teste de replay contra o PCSX2;
recomeçar da decomp pura jogaria isso fora.

Recusado: submódulo com patches. O código do jogo vai precisar de `#ifdef` para o 360
(endianness), e patch em cima de submódulo é o tipo de coisa esquisita que o projeto quer evitar.
Novidades do upstream entram por `git merge upstream/main`, feito de propósito.

Tudo nosso fica em `port/x360/` e `docs/x360/`, para o merge do upstream não conflitar.

## 2. Title ID 0xFFFF4254, nome e ícone num SPA gerado por script (09/10/2026)

O prefixo `0xFFFF` é o dos títulos de desenvolvimento, longe dos IDs de jogos de verdade (o port de
Virtua Fighter usa `0xFFFF5361`). `4254` é "BT" em ASCII.

O XDK monta o SPA (o arquivo XDBF com nome e ícone que o Aurora e a FreeStyle leem) com o
`spac.exe`, mas ele é .NET e não roda no wine da imagem. `port/x360/tools/make_spa.py` grava o
mínimo (XTHD, XSTC, nome em inglês e ícone 64x64) no layout conferido com o SPA do port de Virtua
Fighter, e o `imagexex -section:FFFF4254=spa.bin` o embute. O ícone é arte própria
(`make_icon.py`), sem nada do jogo.

## 3. O jogo compila em C (`-TC`), não em C++ (09/10/2026)

Levantamento com `port/x360/tools/survey.sh` (só sintaxe, os 276 fontes de `src/`):

| Modo | Sem ajuda | Com `msvc_compat.h` |
|---|---|---|
| `-TC` (C89 do `cl.exe` 16.00) | 89 de 276 | **256 de 276** |
| `-TP` (C++) | | 93 de 276 (`void *` implícito em todo lugar) |
| `-TC` com o `cl.exe` 16.10 do TechPreview | | 256 de 276 (igual: também é C89) |

O `msvc_compat.h` apaga `__attribute__` e `__asm__`, troca `inline` por `__inline` e declara o
`getenv` que falta na CRT do Xbox. Os 20 arquivos que sobram, classificados pelo **primeiro** erro de
cada um (um arquivo pode ter mais de uma extensão), usam extensões do GCC: intervalo em
`case a ... b` (3), literal composto `(T){...}` (7), declaração depois de comando (4),
expressão-comando `({ ... })` (2), `typeof` (1) e assembly do VU0 (3, que o port de PC já troca por
C: `port/tools/portsrc.py`).

Pendências que este levantamento não cobre e que entram na F1:
- **Ponto flutuante.** O port de PC compila o jogo com `-msoft-float` e faz cada operação em
  software, igual ao PS2 (`port/src/softfloat_ps2.c`). O MSVC não tem essa opção; a sonda da F0
  mede quanto custa e quanto a FPU do Xenon difere.
- **Constantes de float.** O `port/tools/eeconst.py` reescreve constantes como o compilador do PS2
  (truncando) e as grava em hexadecimal (`0x1.99999ap-4f`), que o MSVC 2010 não aceita. Dá para
  gravar em decimal com dígitos suficientes.
- **Alinhamento.** 120 `__attribute__((aligned(16)))` somem **em silêncio** com o `msvc_compat.h`
  de levantamento. É perigoso: no 360 o `lvx`/`lvx128` ignora os 4 bits baixos do endereço, então
  uma struct desalinhada lida pelo VMX dá dado errado sem crash. Na F1 o `msvc_compat.h` tem de
  transformar `aligned` em `__declspec(align(16))` na posição certa ou falhar o build, nunca apagar.
- **Nomes de assembly** (`extern ... __asm__("Outro")`, 9 casos): viram `/alternatename` do linker.
- **`s128`/`u128`** (`mode(TI)`): o MSVC não tem inteiro de 128 bits.

Recusado: C++. Converter `void *` implícito em ~1.100 lugares mexe no código do jogo inteiro.

## 4. Ponto flutuante do 360: sem `-fp:fast`, e o compilador não pode dobrar contas (09/10/2026)

`-fp:fast` deixa o compilador fundir multiplicação e soma em `fmadds`, que arredonda uma vez só e
muda o resultado em relação ao PS2. O port usa `-fp:precise`. Isso não basta:

- A doc do XDK diz que `fp_contract` vem **ligado** por padrão. Num teste o `-fp:precise` não fundiu
  `a*b+c`, mas nada garante para todo padrão: o código do jogo leva `#pragma fp_contract(off)`, e o
  build deve procurar `fmadds`/`fmsubs`/`fnmadds`/`fnmsubs` na desmontagem e falhar se achar.
- O compilador **dobra contas de constantes arredondando ao mais próximo**, mesmo com
  `-fp:precise`: `1.0f/30.0f` vira `3D088889` no binário, inclusive depois de inline. Com a FPU em
  truncamento isso diverge do PS2 (que dá `3D088888`). Saídas: `#pragma fenv_access(on)` nos fontes
  do jogo (impede a dobra; custo a medir) ou levar a dobra para o `eeconst.py`, que já reproduz a do
  compilador do PS2.
- O modelo do PS2 sob o PCSX2 (`softfloat_ps2.c`) é soma e multiplicação **truncadas**, divisão da
  FPU **ao mais próximo**. A FPU do 360 tem um modo só por vez: ou se troca o modo a cada divisão,
  ou a divisão sai de outro jeito. A sonda da F0 mede as duas coisas.

Revisão de 09/10/2026: a primeira versão da sonda comparava tudo em truncamento (a divisão ficaria
"errada" em metade dos casos por erro do teste) e dobrava `1.0f/3.0f` na compilação, de modo que o
teste do modo nunca passaria pela FPU. Corrigido antes de rodar no console.

## 5. Resultados da sonda da F0 no console (09/10/2026)

Log completo em `medicoes/f0-sonda-1.log` (console RGH com dashboard FreeStyle e DashLaunch).

**Memória em endereço fixo: funciona.** As regiões do PS2 abaixo de `0x40000000` reservam e
confirmam no endereço exato, antes do D3D: `0x00100000..0x02000000` (dados + heap), a pilha em
`0x02000000`, `0x10000000`, `0x12000000` e 192 MB só reservados em `0x13000000`. Livre: 478 MB no
início, 430 MB depois de reservar, 424 MB com o D3D.

**`0x70000000` (scratchpad) não dá:** é ali que moram as pilhas das threads (a da main estava em
`0x7004FC90`, a de medição em `0x700DFEE0`). O scratchpad do port vai para outro endereço, e o código
do jogo que usa `0x70000000` como constante precisa ser traduzido.

**Páginas de 4 KB custam caro:** leitura aleatória em 32 MB levou 345 ns com páginas de 4 KB contra
120 ns com 64 KB (2,9x, falta de TLB). A RAM do PS2 em identidade fica na faixa de 4 KB. Antes de
fixar o mapeamento é preciso ver quanto o jogo depende do endereço exato (tabelas do ELF com
ponteiros absolutos, comparação com o PCSX2) e se a heap pode ir para `0x40000000+` com páginas de
64 KB. (11/11/2026: a pergunta nunca foi respondida e o BT3 rodou sempre na faixa de 4 KB; virou a candidata G de
otimização em [F8/13, tela dividida](plano/F8/13-tela-dividida.md), com inventário e medida antes de implementar.)

**Leitura invertida é barata:** `lwbrx` 1,38 ns contra `lwz` 0,63 ns por palavra na cache. Trocar
bytes na leitura não é o problema. **int -> float é caro:** 12 ns (load-hit-store).

**Ponto flutuante: hardware, não software.**

| Operação | Hardware (truncado) | Software do PS2 |
|---|---|---|
| soma | 2,4 ns | 143 ns |
| multiplicação | 2,25 ns | 78 ns |
| divisão | 26,6 ns | 77 ns |

O software é 30 a 60 vezes mais lento: 1 milhão de somas por quadro já passaria de 140 ms. Fora de
questão no Xenon.

Exatidão do hardware contra o PS2 (sob o PCSX2), 1 milhão de pares por caso:
- **Multiplicação truncada: igual em 100%** na faixa comum e perto do estouro.
- **Divisão ao mais próximo: igual em 100%** na faixa comum. Perto do estouro dá infinito onde o PS2
  dá `7F7FFFFF`.
- **Soma truncada: difere em 30%** (sempre 1 ulp), por causa do bit de guarda do somador do PS2. Com
  a máscara inteira antes da soma fica igual em 100%, mas custa 44 ns (passa pelos bits:
  load-hit-store).
- **Denormais:** o `_controlfp(_DN_*)` não tem efeito nenhum no 360 (os quatro modos dão o mesmo
  resultado). Resultados perto do zero saem denormais onde o PS2 dá zero. Falta testar o bit NI do
  FPSCR direto.
- **Trocar o modo de arredondamento por divisão: 2.426 ns.** Inviável. A divisão ao mais próximo
  com a FPU em truncamento tem de sair de outro jeito (ex.: dividir em double e arredondar).

Conclusão para a F1: FPU de hardware em truncamento. Falta decidir quanto da exatidão vale o custo:
a soma com máscara (44 ns contra 2,4 ns), a divisão ao mais próximo, os denormais e o estouro. Sem
eles o jogo roda, mas o replay de validação deixa de bater bit a bit com o PCSX2.

## 6. A F1 roda num PC Windows, pelo WSL, comandada daqui por SSH (10/10/2026)

Este computador não pode receber o ISO nem rodar os testes com os dados do jogo. O PC Windows
(`<IP do PC>`) tem o OpenSSH Server (porta 22 liberada só para a rede local) e o Ubuntu 24.04
no WSL. Daqui: `ssh <host do WSL> "wsl -d Ubuntu-24.04 -u <usuário do WSL> -- bash -lc '...'"` (alias em
`~/.ssh/config`, chave só para isso). O ISO, os dados extraídos e os builds ficam lá; para cá só
voltam texto e logs.

- Preparo versionado: `port/x360/tools/preparar-wsl.sh` (roda como root, idempotente).
- O repositório lá é clonado com uma deploy key **só de leitura**; o código se edita aqui e se
  puxa lá.
- Sem `gcc-multilib`: conflita com o `gcc-powerpc-linux-gnu` no Ubuntu. A referência x86 é a build
  de 64 bits do upstream, que exige **clang/LLVM 22** (o do container de release dele); com o
  clang 18 do Ubuntu, 3 arquivos falham no `ptr32.py`.
- Resultado em 10/10/2026: o ISO confere com os hashes do lançamento americano, 68.611 arquivos
  extraídos, `port/build/bt3_64` compilado e a luta de demonstração rodou até o fim.

## 7. F1: build PowerPC sem janela + rastreio, e as três classes de problema de ordem de bytes (10/10/2026)

Ferramentas (todas em `port/x360/`, rodando no WSL, decisão 6):
- `tools/headless.py --alvo x86|ppc [--rastreio] [--chamadas]`: o jogo sem janela em x86 32 bits
  (referência) e em PowerPC 32 bits big-endian no qemu (o 360 em ordem de bytes). As duas com a
  aritmética do PS2 em software: diferença entre elas só pode vir da ordem dos bytes.
- `headless/rastreio.c` + `tools/rastreio.py`: na x86 instrumentada (ASan em modo chamada), cada byte
  vindo do disco carrega a origem (arquivo, deslocamento); o mapa diz, por arquivo, que posições o jogo
  lê como número de 2, 4 ou 8 bytes. `headless/inverter.c` aplica o mapa na PowerPC.
- `headless/chamadas.c` + `tools/chamadas.py`: sequência de funções do jogo (e do `rand`) nas duas
  builds; a primeira diferença é onde se separam. `BT3_VIGIAR=<endereço>` acha quem escreve num lugar.
- `tools/memdiff.py`: memória do jogo das duas builds num quadro, ignorando a ordem dos bytes.

Resultado: a PowerPC carrega tudo, entra na luta de demonstração e roda 2.940 quadros; vida, posições,
relógio e gerador batem com a x86 por ~350 quadros de luta.

As três classes de problema:
1. **Dados do disco lidos como estrutura.** Resolvido por inversão na carga. Mas o mapa por posição só
   cobre o que a luta rastreada usou (ex.: só as faixas de lábio das falas ditas; das outras, nada).
   Não generaliza: o produto precisa de conversão por FORMATO (decisão 8).
2. **Campos de bits.** O código conta com o primeiro campo no bit 0 (`task->bits = ~3`). No 360:
   `#pragma bitfield_order(lsb_to_msb)` do compilador do XDK (conferido na documentação). Na F1:
   `tools/bitfields.py` reescreve o C pré-processado para o GCC dar o mesmo layout.
3. **Union e pacotes montados como imagem de memória do PS2.** O jogo grava a etiqueta DMA como
   palavra e relê a metade `qwc` como u16 (`GfxPostSpritePkt`, `OtPrim`): corrigidos com
   `#ifdef PORT_BIG_ENDIAN` trocando a ordem das metades. Os pacotes da GPU têm mais disso (u64 gravado
   como dois u32, campos de 8/16 bits dentro de registradores de 64): é assunto do renderizador (F3).

## 8. A conversão dos dados do jogo será por formato, não por posição (10/10/2026)

O rastreio provou o método e achou os formatos que a luta usa (com as funções que os leem), mas a
cobertura por posição é parcial por natureza. O produto precisa de conversores por formato (modelo,
textura, animação comprimida, colisão do cenário, banco de som, fonte, faixa de lábio...), escritos a
partir das structs da decomp, aplicados na carga do arquivo (ou no instalador). O rastreio continua
servindo de catálogo (que arquivo é lido por que função, com que largura) e de teste: mapa e conversor
têm de concordar em cada posição que o rastreio viu.

## 9. Revisão da F1 e o que mudou na base de comparação (10/10/2026)

Uma revisão independente apontou que as ferramentas aceitavam como "igual" justamente os erros que a
conversão vai produzir. Corrigido antes de seguir:
- PowerPC com `-fsigned-char`; `.mem` gerado (globais no dump); `memdiff` com ponteiro do port pela faixa
  real de cada programa, larguras ambíguas contadas à parte, globais pareadas por símbolo.
- Rastreio sem junção de leituras de bytes (`-aggressive-instcombine-max-scan-instrs=0`; em `-O0` o jogo
  diverge por comportamento indefinido), tamanhos exatos, alinhamento pelo endereço, até 4 leitores por
  posição, conflitos em arquivo à parte.
- A referência x86 de 32 bits bate com a build oficial de 64 bits do upstream nos 4.242 quadros.
- `wsl.sh enviar` põe o clone no mesmo commit; cada build carimba a origem.

Achados novos:
- **Tabelas de dados do executável** (decisão 7 não listava): o `gen_data.py` repassa os tipos do splat
  (`.long` para tudo). O rastreio agora marca esses bytes (`ELF:<objeto>`) e `elfdados.py` reescreve cada
  diretiva com a largura lida. No produto elas chegam little-endian do SLUS do usuário e são mais um
  formato da conversão.
- **Ordem de avaliação de argumentos**: seis funções do golpe de ki liam `chr`/`kind` na mesma chamada que
  os preenche. Clang e GCC escolhem ordens diferentes; corrigido com `#ifdef PORT` (vale para o PC também).
- **Detector de visões** (`BT3_VISOES`, `visoes.py`): grava a largura de cada escrita na memória e acusa
  leitura com outra largura ou posição. Acha a classe 3 sistematicamente (231 combinações na luta de
  demonstração), em vez de um crash por vez.

Estado: a PowerPC roda a luta de demonstração inteira; vida, posições e relógio iguais nos 4.242 quadros;
o gerador aleatório diverge a partir do quadro 2.751 (efeitos visuais) e há um crash no quadro ~3.979
depois das últimas correções. A lista do detector é o que falta resolver da classe 3.

## 10. F1 concluída na luta de demonstração (10/10/2026)

A build PowerPC big-endian (o 360 em ordem de bytes) reproduz a luta de demonstração **idêntica à x86 em
todos os 4.242 quadros**: vida, posições, relógio e gerador aleatório. O que foi preciso, além das
ferramentas das decisões 7 e 9:
- mapa de inversão dos dados do disco (rastreio) e tabelas do executável retipadas (`elfdados.py`);
- campos de bits na ordem do PS2 (`bitfields.py`; no 360, `#pragma bitfield_order`);
- sete correções no código do jogo com `#ifdef PORT_BIG_ENDIAN` (etiquetas DMA lidas por metades, `objId`
  do emissor de quads, bit do chão, `u64` sobre flags de 32 bits, cores do desfoque) e uma com `#ifdef PORT`
  (ordem de avaliação de argumentos no golpe de ki, que vale para qualquer host).

O que a F1 NÃO prova: outras lutas, personagens, cenários e os menus (o mapa por posição só cobre o que
esta luta usou: decisão 8); o caminho do som e o da GPU (a build roda sem janela e sem áudio); e a FPU do
360 (as duas builds usam a aritmética do PS2 em software). Ainda falta: o detector de visões tem resíduos
na pilha a entender, e os pacotes da GPU ficam para a F3.

**Nota (revisão nº 3, decisão 11):** a afirmação valia para as 11 palavras comparadas, não para a memória.
A PPC tinha 10 structs com layout diferente da x86 (`bitfields.py` corrompia structs aninhadas) e o heap
deslocado a partir da HUD; as ferramentas que deviam mostrar isso aceitavam a diferença. Refeita na
decisão 11.

## 11. Revisão nº 3: ferramentas rigorosas e a F1 refeita (10/10/2026)

A terceira revisão independente mostrou que a decisão 10 era prematura (nota nela). Corrigido:

- **Campos de bits:** `bitfields.py` reescreve cada corpo de struct uma vez só (o de dentro vira marcador
  opaco para o de fora) e mantém as linhas do arquivo. `layout.py` compara pelo DWARF o layout de toda
  struct do jogo entre x86 e PPC (offset, tamanho, posição do campo de bits no valor da unidade), e a build
  PPC falha se divergir. O clang só gravava as structs usadas por variáveis: `-fno-eliminate-unused-debug-types`.
  As três structs permutadas de propósito por `#ifdef PORT_BIG_ENDIAN` estão em `layout.PERMUTADAS`, com o
  motivo, e delas se exige permutação (mesmo tamanho, mesmos campos).
- **`memdiff.py`:** heap pareado pelos blocos do alocador do jogo (`HeapBlock`, 'TBHS'), não pelo endereço;
  globais pelo nome com tamanho até o símbolo vizinho (as tabelas em assembly entravam sem tamanho);
  ponteiro do port a partir da base de ligação (os símbolos TLS valem 0); classes "igual sem inverter" e
  "u64 com zero" à parte.
- **Detector de visões:** sombra do valor gravado no lugar da "pilha neutra" (que dependia do endereço da
  pilha e se desligava em ~1 de cada 10 execuções por ASLR); simetria pelo trecho certo; quem gravou vai junto
  nas cópias; leitura mais estreita que a gravação e depois copiada é o erro (`objId`); cópia mais larga só
  leva a forma; sem vetorização na build instrumentada; pares tratados em `visoes_resolvidas.tsv`.
- **Mapa:** conflito nunca inverte, e leitura que começa dentro de um número é conflito. Um conflito de byte se
  resolve quando todas as leituras como byte são campos de structs já permutadas: o rastreio guarda quem leu
  como byte e `tipos.py` diz o campo. Assim se resolveram as 246 posições de flags de polígono do cenário
  (s32 no disco, lidas como byte numa cópia dentro de `BtlCapiBPose`).
- **Código do jogo:** varredura estática de casts achou mais 7 visões (u64 sobre flags e botões, u16 de um
  u32, u8 de um u16). Correção com as macros `PS2_LOW(T, x)` e `PS2_LD64(x)` (`include/types.h`; na build
  de matching expandem para a expressão original, não compilado aqui porque o WSL não tem a toolchain de
  matching; o port as redefine em `port_compat.h`).
- **Ciclo versionado:** `f1.sh` e `compara.py`; carimbo com os arquivos novos e o hash do rastreio usado;
  rastreio com `setarch -R`.
- **Erro no caminho:** casar cópia por pedaço de vetor só pelo valor espalhou origens erradas (zeros
  coincidem): conflitos de 266 para 3.585, e a PPC caiu. Levando só a forma do detector, os falsos foram de
  18 para 326 combinações. Removido.

Estado com tudo no mesmo carimbo: luta PPC idêntica à x86 nos 4.242 quadros; 1.964 structs com o mesmo
layout; os 180 blocos do heap no mesmo lugar e tamanho; mapa com 20 conflitos, nenhum invertido.

Memória no último quadro (cerca de 89 mil palavras "diferentes", todas em blocos do heap):
- pacotes da GPU (blocos de 1 MB em dobro, `gOt`, um de 256 KB com etiquetas GIF em u64 gravado por
  metades): F3;
- dados de modelo e textura que a luta não leu, com u16 sem inverter: é o que a conversão por formato
  cobre;
- um bloco (o 91, 0x12054 bytes) com `ffffffff` na x86 onde a PPC tem um ponteiro: a investigar.

Detector: 18 combinações, todas do mesmo caso real. As operações de vetor do port (`Vec4_Add` em 16 bytes)
gravam a componente w como float sobre campos u16 que vêm depois de um Vec3 no registro dos golpes de ki, e
o jogo os relê como u16. No PS2 o float desnormal vira zero, e se é desnormal depende de qual metade fica em
cima: depende da ordem dos bytes. A luta não esbarra nisso; fica como risco conhecido.

Aberto:
- `tipos.py` (decisão 8) liga 99% das leituras de um modelo de personagem a struct e campo; é a base dos
  conversores por formato.

## 12. Conversores por formato em C, no instalador e na ferramenta de PC (10/10/2026)

- **Onde:** `port/x360/conv/`, em C89 (o mesmo código compila no `cl -TC` do 360 e no PC). O instalador do
  `.xex` (pesquisa 02, seção 8.5) converte os arquivos do usuário uma vez; a ferramenta de PC `conv_tool` faz o
  mesmo e é o teste: converte, mede a cobertura e confere contra o mapa do rastreio.
- **Como:** troca in-place (nada muda de tamanho nem de lugar), todo acesso com limite conferido, cada byte
  marcado (trocar duas vezes é erro), enchimento tem de ser zero (exceto trechos que o jogo comprovadamente
  não lê, nomeados no código). Formato que não bate é erro com mensagem, não chute.
- **Especificação antes do código:** cada formato ganha um documento em `docs/x360/formatos/`, escrito do
  código da decomp e conferido contra o rastreio (`personagem.md`: file[0], file[1] e file[2] do slot do
  lutador).
- **Animações comprimidas (BPE):** os números só existem depois de descomprimir, então a conversão é em
  tempo de jogo, no caminho das animações (`BtlObjAnim_Load` chama `Port_ConvertAnim` logo depois de
  `Bpe_Decode`, em `#ifdef PORT_BIG_ENDIAN`). Recusados: recomprimir no instalador (muda tamanhos e a tabela)
  e guardar descomprimido (muda tamanhos e o caminho de carga). Cada descompressão é um buffer novo: não há
  conversão dupla. O gancho não é em `Bpe_Decode` em geral porque o mesmo decodificador serve a outros
  formatos (`Sprite_Unpack`).
- **Pacotes da GPU (DMA/VIF/GIF):** toda palavra como u32; um valor de 64 bits fica como duas palavras, a
  baixa primeiro. É como o código C lê o fluxo VIF do modelo (`MdlTex_RebaseChain`), e vale também para o
  cabeçalho e o fim dos pacotes de textura, que nenhum código C lê: uma convenção só para a F3 decodificar.
  Campo de struct declarado u64 (TEX0 de `TexEntry`, da costura) se converte como u64.
- **`flagsTop`:** o byte alto das flags do cabeçalho do modelo, lido como `char` por uma struct de visão.
  `BObjModelBytes` ganhou a ordem big-endian em `#ifdef PORT_BIG_ENDIAN` e entrou em `layout.PERMUTADAS`.

Resultado nos quatro arquivos de personagem da luta de demonstração (01473, 01481, 01793, 01801): cobertura
de 100% dos bytes, e as 223.200 posições que o rastreio viu batem com a largura do conversor.

## 13. Tabelas do executável: tipagem estática gerada no build, aplicada na carga (10/10/2026)

As tabelas de dados do executável chegam little-endian do SLUS do usuário (`Port_LoadGameData` as copia para o
esqueleto `port/data` na partida). O tipo de cada posição sai das declarações C da decomp (AST do clang de todos os
`.i`, layout pelo DWARF de uma sonda compilada com as flags da build): `port/x360/tools/elftipos.py`,
projeto e resultados em `docs/x360/formatos/elf.md`.

- **Gerado no build, sem bytes do jogo:** o mapa sai idêntico rodado sobre o esqueleto versionado do upstream e
  sobre as tabelas do usuário (49.629 posições): depende só de rótulos, ponteiros e código.
- **Aplicado na carga:** em `Port_LoadGameData`, depois da cópia e da conferência do hash (que segue sobre os bytes
  originais), cada posição troca de ordem pela largura. Recusado: converter no instalador (seria um segundo formato
  em disco e o hash teria de mudar).
- **Só o vivo:** rótulos que o C do port não alcança (tabelas da Sony, do CRI e da libc usadas só pelo assembly não
  compilado) ficam como vieram; o build deve falhar se um rótulo vivo ficar sem tipo.
- **Contra o rastreio:** 1.490 diretivas concordam, nenhuma discorda, e 494 diretivas vivas que a luta não leu
  sairiam erradas no 360 sem isso.

Validado na F1 (elf.md 6.8): a PPC segue esse caminho (esqueleto, cópia do SLUS, troca pelo mapa estático) e a luta
fica idêntica; nenhum byte copiado fora do mapa difere da x86. `elfdados.py` (retipagem pelo rastreio) saiu da PPC.

Em aberto: o esqueleto no `cl`/`link` do XDK (F2), o microcódigo da VU1 como u32 e o u64 de `TexBltPacket` (F3), o
layout contra o compilador do 360, e declarar no C os poucos rótulos que só o splat tipou.

## 14. A luta de demonstração em big-endian sem o mapa do rastreio (10/10/2026)

A build PowerPC da F1 roda a luta de demonstração **sem nenhuma informação tirada do rastreio**: os 20 arquivos do
disco que ela lê vêm dos conversores por formato (personagem, comuns, cenário, som, tela de carregamento, rostos;
decisão 12), as animações e a folha da tela de carregamento se convertem depois da descompressão, as tabelas do
executável vêm do esqueleto com o mapa estático aplicado na carga (decisão 13), e as visões de outra largura estão
corrigidas no código. Resultado: idêntica à x86 nos 4.242 quadros, 1.964 structs com o mesmo layout, os 180 blocos
do heap no lugar. `conv_tool --disco`: 2.380 arquivos do disco convertidos sem erro, com 100% de cobertura.

O rastreio e o mapa por posição ficam como ferramenta de teste (`F1_COM_MAPA=1` aplica o mapa aos arquivos sem
conversor) e de catálogo para os formatos que faltam.

Falta para o produto: os formatos que a demo não usa (menus, cenas, modos de jogo), os pacotes da GPU (F3), o
áudio (F6), e levar tudo isso ao 360 (F2: o mesmo jogo sem janela no console, com o float do 360).

## 15. Alvo de vídeo: 720p a 30 fps (12/10/2026)

O alvo é **1280x720 a 30 quadros por segundo** nas lutas, o ritmo do jogo original (a lógica anda em passo fixo de
30 por segundo; os menus seguem a 60, como no PS2). 60 fps fica fora por enquanto, nos dois caminhos possíveis:

- **Interpolação** (o renderizador desenha um quadro intermediário, como o protótipo `BT3_INTERP` do port de PC):
  não muda a luta, mas custa um quadro de atraso e o dobro de desenho, e o protótipo só suaviza o que passa pelos
  programas de vértice.
- **Lógica a 60 de verdade:** exigiria reescalar tudo o que o jogo conta em passos (velocidades, timers, animação,
  janelas de golpe, IA); mexe no jogo inteiro e muda a sensação da luta.

Consequência para a F3: o renderizador desenha só a área visível do GS na resolução de saída (cabe na EDRAM de
10 MB), não a memória inteira do GS como o port de PC. Reabrir esta decisão só depois de medir a folga de CPU (F2)
e de GPU (F3).

## 16. Mod Tag Team: depois do jogo base, só a tela dividida de 4 (12/10/2026)

O [Tag Team Mod](https://github.com/tehmufti/Budokai-Tenkaichi-3-Tag-Team-Mod-PCSX2-) (GPL-3.0) põe vários
lutadores por lado ao mesmo tempo, com tela dividida para até 4 jogadores e um online experimental. Ele não roda no
port como está: é um programa em Python ao lado do PCSX2 que lê e escreve a RAM do PS2 pela PINE e engancha o código
MIPS original, que o port não tem.

Decisão do mantenedor: portar depois que o BT3 estiver rodando bem no Xbox, reimplementando em C dentro do port, e só a
parte da tela dividida para 4 jogadores locais. O online fica de fora.

Para quando chegar a hora: usar o mod como referência de comportamento e escrever a partir da decomp (traduzir o
código dele faria do port obra derivada sob GPL-3.0); medir o custo de desenhar a cena até 4 vezes contra a meta de
720p a 30 (decisão 15). Até lá, não fechar portas: a camada de entrada do 360 aceita 4 controles.

## 17. F2: a luta de demonstração roda no 360 em 45% do tempo real (12/10/2026)

O jogo sem janela (`port/x360/tools/build_f2.sh`: o código do jogo rebaixado para C89 pelo `c89.py`, compilado pelo
`cl` do XDK, tabelas do executável pelo `coff.py` e pelo `dat360.py`) roda a luta de demonstração inteira no console
e termina bem. Os dados vão do WSL direto ao console: SLUS, DBZP.BIN e os 20 arquivos da luta já convertidos.

Medido no console, sem desenho nem som, com o jogo sozinho numa thread de hardware:

- a luta inteira gasta **0,45 do tempo real**: cerca de 15 ms dos 33,3 ms de um quadro a 30 fps (decisão 15);
- **nenhum quadro da luta** passa de 33,3 ms (pior par de vblanks: cerca de 20 ms). Os 3 que passam são da
  carga, antes da luta (238 ms);
- 103 funções ainda em assembly viraram stubs, e nenhuma foi chamada.

Comparada com a x86, a luta se separa no primeiro quadro de luta, por 1 bit numa posição. É a diferença de float
que a decisão 5 já previa: soma e multiplicação em truncamento na FPU contra o float por software do PS2, e a
divisão. Daí em diante a luta segue outro caminho e termina em 3.182 quadros de luta, contra 4.242, sem valor
absurdo.

Consequências:

- **Desempenho:** o risco 1 do plano (CPU do Xenon) cai muito. Sobra mais da metade do quadro para o desenho e o
  áudio, antes de qualquer otimização (o código ainda é `-Ox` genérico, sem VMX).
- **Comparação exata:** o `hash.txt` do console não serve para pegar erro de ordem de bytes, que já está coberto
  pela F1. Para conferir o 360 quadro a quadro seria preciso um gêmeo no qemu com o mesmo float. Fica para quando
  houver suspeita.
- **Próximo passo:** F3 (instalador e boot até a tela de título).

## 18. Os dados vêm direto da ISO, convertidos na carga, sem instalador (12/10/2026)

O usuário copia a própria ISO (SLUS-21678, 3,02 GB, abaixo do limite de 4 GB do FATX) para a pasta do jogo, e o
jogo lê tudo de dentro dela: o SLUS e o DBZP.BIN para as tabelas do executável (decisão 13), os arquivos soltos de
`DATA/` e as entradas dos três AFS. Cada entrada que tem conversor (`Conv_Arquivo`, decisão 12) é lida inteira e
convertida na hora em que o jogo a abre; as outras (fluxos de som e filmes) passam direto da ISO.

- **Por quê:** os conversores trocam no lugar, sem mudar tamanho nem posição, então converter na carga custa uma
  passada sobre os bytes de cada arquivo aberto. Sem instalador não há etapa de minutos no primeiro uso, nem 3 GB a
  mais no HD, nem as pastas de milhares de entradas que o FATX não aguenta. Decisão do mantenedor, entre as duas opções.
- **Onde:** `port/x360/src/iso360.c` (ISO 9660 e AFS) atrás do `fopen` do shim: o código do jogo e do port não
  muda. Arquivo em `mods/` continua valendo, como no PC, no formato do PS2: o que tem conversor se converte ao
  abrir, como a entrada da ISO (e também os dados soltos, sem ISO).
- **Versão:** o hash das tabelas copiadas do SLUS e do DBZP.BIN (`Port_LoadGameData`) já recusa outra versão.
- **Substitui** o instalador do plano (seção 3, passo 2, em `plano/base.md`) e a conversão "no instalador" da decisão 12. A
  `conv_tool` de PC fica como teste dos conversores.

Medido no console (12/10/2026): a luta lida da ISO sai idêntica à da F2 quadro a quadro. A carga dos 20 arquivos
gasta cerca de 210 ms lendo da ISO e 500 ms convertendo; só o cenário (`pzs3us1/00369`, 6,7 MB) leva 70 ms de
leitura e 264 ms de conversão. Se a pausa da carga incomodar com imagem, o primeiro passo é um caminho rápido do
conversor na carga (a conferência byte a byte fica na `conv_tool`), antes de pensar num cache em disco.

## 19. Valores de 64 bits para a GPU: a imagem do PS2 em palavras de 32 bits (12/10/2026)

Os pacotes da GPU (etiquetas GIF, registradores do GS em A+D) têm campos de 64 bits e vêm de dois lugares: montados
pelo código do jogo, que grava `u64` nativo (no 360 a metade alta fica primeiro), e prontos nos arquivos do disco,
convertidos palavra a palavra pela decisão 12 (a metade baixa primeiro, como no PS2). O leitor de pacotes
(`port/src/gs/gs_core.c`, `gs_vu1.c`) não sabe de onde cada um veio.

Decisão do mantenedor, entre as duas saídas: **tudo o que vai para a GPU fica como a imagem do PS2 em palavras de 32 bits
nativas, a metade baixa primeiro**, na memória principal e na da VU.

- **No código do jogo:** toda gravação de 64 bits num pacote passa por uma macro que, em `PORT_BIG_ENDIAN`, troca as
  metades (a maior parte vem de `GIF_TAG_EX` e das macros de registrador; o resto, por auditoria).
- **No leitor:** um valor de 64 bits se lê como duas palavras, a baixa primeiro (uma regra só, igual para a memória
  principal e a da VU).
- **No disco:** nada muda; a decisão 12 fica como está.
- **Conferência:** na comparação de memória x86 contra PPC (`memdiff.py`), os buffers de pacotes têm de ficar sem
  nenhuma palavra da classe `u64`; cada uma que sobrar é uma gravação esquecida. Depois, as imagens do rasterizador de
  software das duas builds têm de sair idênticas (etapa 4 da F3).
- **Recusado:** trocar os campos da GPU como `u64` nos conversores do disco. Reabriria conversores já validados,
  exigiria que cada um separasse campo de 64 bits de pixel de textura, e deixaria o leitor com duas regras.

**Implementação e conferência (12/10/2026, etapa 4 da F3).** A convenção está em `formatos/gpu.md`.

- **A troca fica na gravação.** A auditoria pelo AST (`port/x360/tools/pacotes64.py`) achou cerca de 2.000 gravações
  de 64 bits em pacotes, a maioria com literal ou número de registrador gravado direto, sem passar por `GIF_TAG_EX`
  nem pelas `GS_SET_*`. Por isso uma macro só, `PS2_PKT64(x)` (`include/types.h`, a do port em
  `port/include/port_compat.h`), no lado direito de cada gravação (1.998 sítios em 50 arquivos, quase todos por
  reescrita automática conferida linha a linha) e das cópias de número para pacote; as macros de valor seguem dando o
  número. `PS2_PKT64_FIELDS` declara os campos de bits das 26 structs XYZF2 com a metade alta primeiro no host
  big-endian. `GfxPostSpritePkt`, `EftSprPkt`, `EftTriVtx` e `EftNVtx` tiveram os bytes e metades de cor e UV
  permutados; o NLOOP do `Font_CloseSpriteTag` virou `PS2_LOW(u16, *(u32 *)tag)`; o `gTexBltPacket` das tabelas do
  executável se troca como dois `u32` (`elftipos.PACOTES_GPU`).
- **No leitor:** `PS2_PKT64` também em `port/src/gs/gs_internal.h` (`Gs_Gif`, `kick` e as versões em shader da VU1,
  `gs_sony.c`), o UNPACK de 8 e 16 bits por palavra, e a memória do GS como os bytes do PS2 (`GS_LE32` em `vram_rw`;
  os uploads já copiavam bytes).
- **Conferência no WSL:** no quadro 3000 dos menus, os buffers de pacotes (heap#24 e #25) e o `gTexBltPacket` sem
  nenhuma palavra `u64`, `u64-com-zero`, `2xu16`, `igual-sem-inverter` ou `diferente` (antes: 8.682 `u64` e 5.584
  `u64-com-zero` em cada buffer); no `gGfx` sobram as quatro palavras de `disp[0..1].dispfb`, número que a biblioteca
  da Sony grava no registrador privilegiado do GS, não pacote. As lutas das demos seguem iguais (19.802 quadros, até
  o vblank 47.604) e a x86 não mudou (mesma seção `.text`, luta da demo igual nos 4.242 quadros).
- **Imagens do rasterizador de software,** do boot até a demo, um quadro a cada 20 (217): cartão, logos, título e
  tela de carregamento da demo idênticos byte a byte entre x86 e PPC. A primeira rodada teve 1 a 9 pixels diferentes
  em 4 quadros do título: era o `fmadd` do GCC na PPC (a x86 não tem FMA), não ordem de bytes; o GS da PPC passou a
  compilar com `-ffp-contract=off`, como o resto do port.
- **Fica para a F5:** os vetores `u8 rgba[4]` dos vértices dos efeitos da luta e os pacotes da VU1 das tabelas do
  executável (`vu1_micro.data`), tipados como `u8[]` (`gpu.md` seção 6). Nota (14/10/2026, F4 etapa 6): os pacotes da
  VU1 saíram antes, como palavras u32 (`FLUXOS_VIF` do `elftipos.py`), porque a comparação das imagens da luta os
  acusou; os `rgba[4]` continuam na F5.

## 20. O GsBackend D3D9 do 360: um alvo na EDRAM, os outros em texturas (13/10/2026)

Etapa 7 da F3. A gravação do quadro é a do port de PC (`port/src/gs/gs_draw.c`, compilada no 360 sem mudança além da
escolha do backend em `#ifdef PORT_X360`); o backend novo é `port/x360/src/gs/gs_d3d.cpp`, com os shaders em
`gs_d3d.hlsl` (tradução de `gs.vert` e `gs.frag`) compilados pelo `fxc` do XDK no `build_f2.sh`. A mesma build roda
sem janela (padrão) ou desenhando (`BT3_GS=gpu` no `environment.txt`).

Padrões que o mantenedor deixou e que podem ser revertidos:

- **SCALE = 1.** Um alvo do GS de 1024 x 1024 com profundidade ocupa 832 + 832 dos 2.048 tiles da EDRAM. Escala maior
  exige tiling predicado.
  **Revisto em 21/10/2026:** o mantenedor decidiu trazer a resolução interna maior (720p em 4:3: escala 2, 1280 x 896 reduzida a
  960 x 720, ou uma escala perto de 1,6) para dentro da F5, etapa 8, no fim dela, depois de a luta chegar aos 30 fps. Sem
  tiling predicado, cabe na EDRAM se cada alvo tiver o tamanho da área usada (1280 x 896 com profundidade: 1.792 dos 2.048
  tiles), não os 1024 x 1024 fixos de hoje. A GPU da luta estava em 11 a 13 ms; a estimativa a 720p é de 25 a 35 ms (escala 2)
  ou 18 a 25 (perto de 1,6): medir antes de decidir a escala.
  **Decidido em 23/10/2026:** a escala padrão é **1,33** (área de 648 x 456, 864 x 608 na EDRAM), uniforme, com o afiado
  da arte 2D (`BT3_AFIADO=1`) e os alvos residentes na EDRAM (`BT3_EDRAM_RESIDENTE=1`), todos ligados por padrão. Medida no
  console pelo roteiro `f5_duelo` em 16:9: a GPU da pausa em 26,6 ms sem as marcas, a luta com 0,30% das imagens em 3
  vblanks e nenhuma em 4. A 1,5 e a 1,6 não cabem (35,6 e 40,5 ms com as otimizações) e o mantenedor desistiu delas: o próximo
  passo de imagem é o FXAA com a interface protegida ([F5/08-720p](plano/F5/08-720p.md), seções 9 a 11).
- **Saída 1280 x 720**, a imagem 4:3 (512 x 448 do GS) em 960 x 720 no meio da tela, filtro linear.
- **O desenho na thread do jogo,** com present a cada quadro do GS. A main cria o dispositivo e o solta
  (`ReleaseThreadOwnership`); o backend o pega no init; `GsD3d_Soltar` o devolve no fim do jogo ou numa queda, e a main
  volta a mostrar a cor do fim. Numa carga longa ninguém apresenta (a Guide demora a abrir nesse intervalo).

Escolhas de implementação, dentro desses padrões:

- **Um par de superfícies na EDRAM para todos os alvos.** Cor A8R8G8B8 na base 0, profundidade D24S8 logo depois;
  cada alvo do GS tem uma textura tiled com o conteúdo dele. Trocar de alvo resolve o anterior (só o retângulo sujo,
  múltiplo de 8) e põe o novo de volta com um retângulo desenhado sobre a EDRAM limpa. A profundidade de um alvo que
  sai da EDRAM se perde: basta para o 2D; a luta (F5) vai precisar resolvê-la também, ou medir se as trocas de alvo
  acontecem com profundidade viva.
- **Sem o segundo alvo com o byte de alfa** (`outAux` do `gs.frag`): não cabe junto na EDRAM a 1024 x 1024. O teste
  de alfa do destino (DATE) lê o alfa da própria cor, que guarda `min(A / 0x80, 1)` e chega a 1 exatamente com o bit 7
  ligado; o FBA grava alfa 1 (o GS liga o bit 7). Os efeitos nativos que precisam do byte (contorno, tabela de
  profundidade, cópia dos ids) ficam para a F5, os programas de vértice (VU1) também, e as imagens copiadas direto para
  o quadro (filmes) para a F6: são contados no log e não desenhados.
- **Vértices por `DrawPrimitiveUP`**, sem buffer próprio: o 2D dos menus tem poucos.
- **Texturas decodificadas** em `D3DFMT_LIN_A8B8G8R8` (o u32 do `gs_draw.c` sem troca, etapa 6), soltas só quando a
  GPU terminou com elas (`IsBusy` depois do `InsertFence`). Sem pacote de texturas no 360.
- **Ordem de bytes das texturas:** o `gs_draw.c` decodifica pela `Gs_VramRead`, que já lê a `sVram` (os bytes do PS2)
  como little-endian em qualquer host (`GS_LE32`, decisão 19). O backend de GPU do PC não lê a `sVram` direto; só o
  leitor de pacote de texturas usa `Gs_BlockPtr`, e para um hash de bytes.

- **Vértices por `DrawPrimitiveUP`** em blocos de até 16.380 (448 KB), um quarto do ring buffer secundário. A
  primeira versão usava até 65.532 e travou o console no começo da luta (primeira rodada, 13/10).

Conferência: o backend grava as imagens mostradas (`BT3_SHOT`, `game:\shots\gpu_NNNNN.ppm`, no formato e na numeração
do rasterizador de software) e `port/x360/tools/compara_quadros.py` as mede contra as da etapa 4 no WSL. O teste no
console está pendente (o console estava desligado quando o código ficou pronto).

**Primeira rodada no console (13/10/2026).** Logos, cartão e título na tela; comparados com o rasterizador da etapa 4
(`compara_quadros.py`, pixels com diferença de até 8): cartão 96,7% (PSNR 22), logos 97,5%, título 83,1% (PSNR 25),
carga da demo 98,9%. Três problemas, corrigidos na segunda versão:

- **O texto do cartão não aparecia:** os glifos vêm com z `0x0FFFFFF0` num buffer Z24, z / zmax perto de 16, e o D3D9
  do 360 corta a primitiva (o PC liga `GL_DEPTH_CLAMP`). O shader prende z em 0..1.
- **O título saía macio:** a arte 2D era lida com o filtro linear no canto do pixel do GS, a borda do texel. Desenhada
  texel por pixel, ela agora é lida no ponto, como o rasterizador. Ampliada ou reduzida, segue o filtro do jogo (o GS
  de verdade filtraria; o rasterizador não).
- **O console congelou no começo da luta** (vblank 4433), sem erro e sem a Guide. Causa provável, ainda não
  confirmada no console: os blocos do `DrawPrimitiveUP` passavam do limite do ring buffer (acima). Para o caso de outro travamento, a main vigia a thread do jogo e registra
  onde ela está parada (a etapa do fim do quadro, o quadro do GS, o vblank, o progresso da VU1), e os primeiros quadros
  da luta saem passo a passo no log.
- **Os programas da VU1 ficam desligados no 360** (`BT3_VU1=1` liga): o backend ainda não desenha o que eles produzem,
  e em big-endian o microcódigo das tabelas ainda vem na ordem errada (`formatos/gpu.md` seção 6). No qemu, com o
  rasterizador ligado a partir do quadro 4400, a PPC teve um programa que rodou 4 milhões de instruções sem terminar
  logo no começo da luta (a x86, nenhum): no console isso parece o jogo congelado. Segundo suspeito do travamento.
- **1,8 vez o tempo real nos menus:** as capturas (`BT3_SHOT=20`) custavam cerca de 260 ms cada, três a cada 60
  quadros; descontadas pela conta, o quadro inteiro fica perto dos 16,7 ms (a confirmar na segunda rodada). A captura passou a sair do tiling de uma vez e a ser
  gravada num `WriteFile` só, e o log mede os quadros com captura à parte.

**Segunda rodada no console (13/10/2026): a etapa 7 fecha.** Comparação com o rasterizador (até 8): cartão 99,0%
(PSNR 34,6), logos 97,5%, título 95,9% (PSNR 28,1), carga 99,9% (PSNR 46,2). O texto do cartão aparece. O pior quadro
do título (2200, arte ampliada) é filtrado no console e pixelado na referência: a diferença é da referência, que nunca
filtra. Os menus ficaram em 16,2 ms por quadro sem as capturas (a lentidão era delas). A luta não trava mais logo no
começo, mas esgota a memória: 128 MB de texturas, 24 alvos e 3 MB livres; alvos e texturas recusados, a thread do
jogo parada de 8 a 80 s e, sem memória livre, a Guide sem abrir até o console travar. Escolha do mantenedor: fechar a
etapa aqui, parar os testes antes da luta (`BT3_ATE=4400`) e começar a F5 por um teto de memória no backend
(`plano/F3.md`, riscos anotados para a F5).


## 21. Controles do 360: o jogador 1 é o primeiro controle ligado (13/10/2026)

Etapa 8 da F3. O XInput (`port/x360/src/f2/pad360.c`) responde aos dois controles do PS2 que o jogo lê
(`scePad2GetState` e `scePad2Read`, `port/src/plat_stub.c`; `scePad2GetState` só consulta o controle em
`PORT_X360`). Escolha do mantenedor:

- **O jogador 1 é o primeiro controle ligado, em qualquer quadrante do anel; o jogador 2 é o seguinte.** O índice do
  XInput é o quadrante, que o título não escolhe, e o jogo espera o controle 1 no boot (`FirstRun_WaitPad`, laço
  enquanto `gPad[0]` não existe): preso ao quadrante 1, um controle único que ligou no 2 travaria o boot. Um jogador
  só troca de controle quando o dele some e há outro livre; o do outro jogador fica reservado mesmo desligado. Sem
  controle, o jogo mostra o próprio aviso de desconexão. É o princípio da build de PC ("o n-ésimo controle
  conectado") e não fecha a porta aos quatro controles (decisão 16).
- **Recusado:** quadrante fixo (quadrante 1 = jogador 1). Mais simples, mas trava o boot no caso acima.

Detalhes que a revisão crítica trouxe:

- **O estado é zerado antes de cada `XInputGetState`.** Com a Guide aberta, o hiddriver devolve sucesso sem preencher
  o estado dos controles que ele emula; zerado, o controle fica parado (os eixos 0 viram 0x80). A CollectionUI faz o
  mesmo.
- **Uma leitura por controle por quadro:** `scePad2GetState` lê e guarda; `scePad2Read`, chamado logo depois pelo
  `Pad_Update`, converte o que foi guardado.
- **Gatilhos:** L2/R2 a partir de 93 de 255, uns 37% do curso, como o PC (12000 de 32767). O limiar do XInput (30)
  transformaria um dedo apoiado em aperto.
- **Sem zona morta própria:** a do jogo (`PAD_STICK_DEADZONE`, 50 de 127) já cobre o ruído do analógico do 360. Os
  bytes de pressão vão zerados, como no PC; nenhum código do jogo os lê.

**Para depois:**

- **Vibração:** o `vibData` do `Pad_SendActuator` para o `XInputSetState`, parando os motores na Guide, na pausa e na
  queda.
- **Guide pausando a luta:** `XNotifyCreateListener` com `XN_SYS_UI`, controle parado com a Guide aberta, e os botões
  segurados mascarados até soltar.
- **Teste sem ninguém no console:** o boot pelos menus agora exige um controle ligado, e o `BT3_PAD_PLAY` não toca sem
  controle. Uma chave do `environment.txt` pode dar o controle como sempre ligado.

## 22. F4: todos os menus, o essencial antes; save nativo em `game:\saves` (13/10/2026)

Escolhas do mantenedor para a F4 (`plano/F4/00-escopo.md`):

- **Escopo: todos os pacotes de menu, o caminho essencial antes.** O essencial é o menu principal, o submenu dos
  modos, o Duelo, o Treino até a luta começar, as Opções e o save. Os outros modos vêm na etapa 9, pela mesma linha
  de produção: as peças se repetem, e o disco valida em lote. Se a F4 crescer demais, a etapa 9 se corta sem afetar
  o resto. Referência de personagens e Shenlong desenham 3D (VU1) e só aparecem por inteiro depois da F5.
- **Save no formato nativo do 360** (números na ordem do host, soma de `McCard_Checksum` sobre esses bytes). Serve
  entre builds big-endian (360 e PPC do qemu); o save do PC ou do PCSX2 cai no fluxo de "dados danificados" do
  próprio jogo. Importar e exportar vira um item da F8.
  - **Recusado:** little-endian canônico agora. Exigiria tipar os 0x4000 bytes de `SaveData`, cheios de campos
    desconhecidos.
- **Save na pasta `game:\saves`,** como hoje (`BT3_SAVES`, `posix360.c`) e como a CollectionUI e o MKart360. A F4
  só o torna robusto a queda de energia: gravar em temporário e trocar o nome, conferir o `fclose`.
  - **Recusado:** XContent (pacote no Armazenamento do console, seletor de dispositivo). Seria mais trabalho e
    teria comportamento sem perfil a medir.
  - **Como ficou (etapa 3, 13/10/2026):** a camada do cartão (`port/src/plat_mc.c`, só nas builds big-endian:
    `PORT_MC_ATOMIC`) guarda em memória o arquivo aberto para gravação e, no `sceMcClose`, grava o arquivo inteiro em
    `NOME.tmp` (cada `fwrite`, o `fflush` até o disco e o `fclose` conferidos), troca o nome para `NOME.new`, apaga
    `NOME` e troca `NOME.new` para `NOME`. O `.new` é o ponto de compromisso: só existe completo. Ao usar um caminho
    do cartão, um `.new` que sobrou toma o lugar do arquivo e um `.tmp` é apagado. Falha vira o erro -5 da libmc, que
    o jogo mostra no fluxo do cartão ("não foi possível salvar"). Apagar antes de trocar o nome porque o `rename` da
    CRT do XDK é o `MoveFile`, que não substitui arquivo existente.
    - **Recusado:** gravar direto no arquivo (como o PC) ou só no `.tmp` com troca de nome sem o `.new`: sem um nome
      que só exista completo, a leitura não sabe se um `.tmp` órfão de uma primeira gravação está inteiro.
  - **Como ficou (etapa 8, 14/10/2026):** o "save do PC cai no fluxo de dados danificados" não vinha de graça. A soma
    do jogo é sobre bytes e o teste aceita o bloco quando uma das duas palavras confere; um save de little-endian com
    um byte zero na soma (um em 128) carregava no big-endian com os números trocados. Nas builds big-endian o
    `McCard_Checksum` recusa como danificado o bloco com uma palavra da soma acima de 0xFF (de outra ordem), sem mudar
    o formato. Sobra o save de PC de soma exatamente 0 (1 em 65.536); as alternativas estão nas perguntas da etapa 8
    do plano.
- **Ajuste depois do inventário (etapa 1, 13/10/2026):** o "submenu dos modos" do essencial é o `DuelMenu` (modo 38),
  e o save essencial é o das Opções, pelo `McFlow`. O `ModeMenu` (lista de episódios da História) e o DcSave (Data
  Center e Evolution Z) vão para a etapa 9 (`formatos/menus-modos.md` 5).
- **A F4 inteira antes do teto de memória** (o primeiro item da F5). Se um passeio pelos menus esgotar a memória no
  console, o teto entra quando acontecer.
- **Decisões menores, como a proposta recomendou:**
  - roteiros de controle em texto versionado, ancorados na troca de tela;
  - Dragon Net Battle escondido no 360, com o mesmo valor em x86, PPC e console, para os roteiros não se
    desalinharem no menu.

## 23. ISO convertida antes do jogo (14/10/2026; revista em 29/10/2026)

A escolha de 14/10 tirou a conversão da carga e criou uma ISO preparada no PC. O mantenedor reviu **somente onde a
conversão roda**: ao encontrar a USA original na raiz, o próprio console oferece prepará-la, com progresso e
preservação da original. O PC continua disponível com `convert_iso.py`. Implementação e provas locais em
[plano/F8/03-conversao-console.md](plano/F8/03-conversao-console.md); XDK e console aguardam revisão.

- **Como:** os dois caminhos usam os conversores C comuns e produzem uma ISO do mesmo tamanho, sem mudar posições
  ou tabelas ISO/AFS. Tamanho e identidade da USA SLUS-21678 são conferidos integralmente antes da publicação.
  No console, após o pedido de otimização de 29/10, o SHA256 é calculado na passagem da cópia/conversão;
  a reabertura confere índices, entradas convertidas, marca e amostras. Os limites estão na nota da F8.
- **O jogo exige a ISO convertida:** o console converte uma vez, antes do jogo, e reinicia o título após publicar a
  saída conferida. A carga continua sem `Conv_Arquivo` para as entradas da ISO; não há conversão de reserva por carga.
- **Por quê:** a carga deixa de pagar a conversão (500 ms na luta medida na decisão 18, 264 ms só no cenário), e o
  jogo continua com um caminho só, um arquivo no FATX e nenhum byte do jogo no repositório ou no release.
- **Conteúdos comprimidos (BPE):** continuam convertidos depois de descomprimidos (`Sprite_Unpack`, F4).
  Não há recompressão nem mudança deste requisito.
- **Marca e mods:** marca embutida na folga AFS comprovadamente livre, versão 3; `mods/` continuam convertidos na
  abertura. Os ícones do Kenney entram na instalação comum, conforme a decisão 30.
- Substitui a conversão na carga da decisão 18. Permanecem a ISO única e a ausência de pastas extraídas no console;
  a instalação inicial no console é a única parte revista em relação ao texto de 14/10.


## 24. F5: a luta de teste e as escolhas de arquitetura (16/10/2026)

As nove perguntas do plano da F5 ([plano/F5/00-escopo.md](plano/F5/00-escopo.md), seção 5), respondidas pelo mantenedor
com as recomendações do estudo:

1. **A luta:** um Duelo fixo jogável, mais uma janela de 90 s no Treino; escala 1 e 4:3 atuais. Goku (Early) contra
   Kuririn, os dois no traje padrão (0). O Raditz e o Nappa ficaram de fora: os dados dão a eles o Great Ape com lua
   no cenário ([F5/inventario.md](plano/F5/inventario.md), seção 2). A etapa 3 confirma pelos dados, como lá, que
   o Kuririn não tem transformação nem fusão.
2. **Memória:** contabilidade total e descarte por uso, com o mínimo de mudança no frontend em `PORT_X360`;
   redimensionar buffers e alvos só depois dos máximos medidos.
3. **ISO convertida (decisão 23):** a marca embutida na ISO, só depois de provar que a região é livre; os `mods/`
   recusados com diagnóstico no primeiro caminho do 360.
4. **VU1:** as três famílias de shaders do PC portadas para HLSL; o interpretador fica como referência e fallback
   medido.
5. **Guide e cargas:** a thread do jogo continua dona do D3D, com as cargas divididas e apresentação entre os blocos;
   a Guide pausa a luta. A thread de desenho separada só se isso não bastar, reestimada antes.
6. **Profundidade e alfa na EDRAM:** medir cedo a persistência por alvo com passagens extras; reorganizar a EDRAM só
   se não couber.
7. **Se não couber em 33,37 ms:** otimizar mantendo imagem e lógica; reduzir efeitos só com aprovação dele.
8. **Rigor:** os percentis, máximos, três janelas, 32 MiB livres e as tolerâncias de imagem da seção 3 do plano,
   fixados antes da rodada.
9. **Pendências 3D dos menus:** o mínimo, uma abertura real do `ChrView` e o dragão 1 com lista e recompensa.

## 25. F6: as escolhas de áudio e filmes (17/10/2026)

As nove perguntas do plano da F6 ([plano/F6/00-escopo.md](plano/F6/00-escopo.md), seção 5), respondidas pelo mantenedor:

1. **O estado do som que o jogo vê:** contado em vblanks pela duração do arquivo (a), como nos roteiros, com a
   deriva entre o fim contado e o fim ouvido medida no console; o estado lido do mixer real, mais fiel ao PS2, ficou
   de fora porque tira o som da prova automática no WSL.
2. **Formato:** ADX decodificado por software e PCM no XAudio2 (a); sem XMA (o codificador é do XDK, que não se
   distribui, e seria perda sobre perda).
3. **Quem mistura:** um mixer do port numa voz só de 48 kHz estéreo (b), para a mistura ser provada no WSL.
4. **Fluxos:** lidos em blocos de 64 KiB numa thread de carga, fora da thread do jogo (b); as vozes carregadas antes
   da luta (c) só se a medição pedir; sem tabela de durações na ISO (d).
5. **Filmes:** decodificados na thread do jogo (a); outra opção só se aparecer problema. **Confirmada no console em
   22/10/2026** ([F6/06](plano/F6/06.md), seção 5.8): com a leitura em blocos e a imagem direto à textura, a decodificação
   fica em p50 16,7 ms e p99 18,8 ms, o período entre imagens em p50 32,9 e p99 34,9 ms; a thread própria não é precisa.
6. **A imagem do filme:** pela cadeia do jogo, medida (a). **Revista para (b) na etapa 6** (aprovada pelo mantenedor, 22/10/2026):
   a imagem decodificada vai direto a uma textura do backend (`BT3_FILME`, ligada por padrão desde a rodada do console de
   22/10/2026); a cadeia do jogo custava quatro cópias por imagem.
7. **Sincronismo do filme:** livre como no PS2 (a), com a deriva medida.
8. **Guide:** pausa os efeitos e as vozes, a música segue (a).
9. **A prova do som:** as redes automáticas do WSL e a sessão de escuta (b); sem o ajuste fino de volume contra o
   PCSX2.
10. **A volta do laço do ADX (22/10/2026, revista no mesmo dia):** restaurar o estado do filtro do começo do laço (b),
    como o vgmstream. A primeira escolha, (a), manter o histórico do fim do laço como no port de PC, foi feita com uma medida
    de um arquivo só (10 LSB); medindo os 72 ADX com laço, a diferença depois da volta chega a 3.951 LSB (`65120.bin` e
    `65143.bin`, uns 12% da escala), audível como estalo. O codificador grava o começo do laço contando com o estado de
    lá, então continuar o do fim só serve se fim e começo forem quase iguais. Ainda sem prova contra a CRI; a escuta da
    etapa 8 confere. A mudança está no `snd_adx.c`, e o `som.py` passou a exigir a volta igual à referência
    (`plano/F6/02.md`, seção 7).

## 26. 16:9 ligado já, na etapa de desempenho da F5 (22/10/2026)

O mantenedor decidiu ligar a imagem 16:9 (o `BT3_WIDE` do port de PC, estudo em `plano/F8/16x9.md`) agora, durante a etapa 8 da
F5, em vez de deixá-la para a F8: as otimizações de desempenho passam a ser medidas com a carga do 16:9 (a câmera mais aberta
mostra mais objetos), e a resolução maior (o 720p adiado) vem depois. Escolhas:

1. **Filmes:** esticados para 16:9, sem barras (preferência do mantenedor).
2. **Menus:** esticados, como no PC.
3. **HUD:** estreitado como no PC; na escala 1 ele perde definição (uma coluna em quatro ou borrado), aceito por enquanto;
   a cura (uma escala horizontal de 1,5) vem com a resolução maior.
4. **A escolha** vem do `environment.txt` (`BT3_WIDE=1`) por enquanto; o ajuste de vídeo do painel do console como padrão fica
   para depois.
5. **As medições** de desempenho (os roteiros no console e no WSL) passam a usar `BT3_WIDE=1` dos dois lados.

## 27. F5: zero imagens longas na luta como aceite da apresentação (27/10/2026)

O critério antigo de trabalho por passo (p99 até 30 ms) media o intervalo entre leituras do controle, que fica perto de
33,37 ms por construção, e passava mesmo com engasgo na tela. A preparação da rodada final (`plano/F5/10.md`, seção 2)
propôs medir pela tela e aceitar até 1% de imagens com três vblanks. O mantenedor escolheu:

1. **Apresentação:** zero imagens com três vblanks ou mais no combate, em cada uma das três janelas longas (fria e duas
   aquecidas), sem vblank de folga nem atraso de entrada somado. O 1% aceitaria até 28 engasgos por janela de 1,5 min,
   catorze vezes o que a rodada o1 de 23/10 mostrou (2 de 2.334).
2. **Trabalho por passo:** só informativo, publicado em percentis.
3. **Se o zero se mostrar inviável** (os picos da GPU na troca de cena sem corte possível), o plano muda com o mantenedor,
   sem afrouxar o critério sozinho.

## 28. F7: as escolhas do escopo (28/10/2026)

O escopo da F7 (`plano/F7/00-escopo.md`, seção 5) pediu quatro escolhas. O mantenedor ficou com as recomendações:

1. **Tela dividida:** o mesmo aceite da decisão 27, 30 fps e zero imagens com três vblanks ou mais nas três janelas, sem
   perda de imagem nem atraso de entrada. A medida vem cedo (etapa 3 e a sonda da 7); se não couber, os números voltam ao
   o mantenedor antes de qualquer limite próprio ou corte de escala e efeitos só no dividido.
2. **Modos:** todo o jogo base nesta fase, com campanhas completas, as 100 missões, os cursos, a loja, os replays e o
   Torneio entre dois humanos. Só os gaps já adiados (Namek, deserto escuro) seguem para o fechamento no fim do plano.
3. **Desbloqueios:** a progressão original. Cartões avançados só para teste, gerados fora do repositório, e casos de
   ganho real partindo do New Game. Nenhuma opção de liberar tudo no produto.
4. **Console:** o lote completo de arquivos, ações e fluxos no WSL e no Deck; no console, a inspeção por família, os
   casos problemáticos, os piores cenários de desempenho e a sessão livre.

## 29. F5: reprojetar a cadeia de desenho antes de aceitar exceção (28/10/2026)

O perfil fino de 28/10 (`plano/F5/08-gravacao.md`, seção 31) mostrou que nenhum corte pequeno fecha os 10,9 ms que o
zero da decisão 27 pede nas trocas de cena (quadros 6929 e 6959): a soma otimista dos candidatos dá 5,9 ms. Das cinco
opções da seção 31, o mantenedor escolheu:

1. **Reprojetar a cadeia** (gravação no Xenon, `frame_end` e a cauda da GPU) mantendo o zero, a imagem e a entrada:
   sem vblank de folga, sem atraso de entrada, sem baixar resolução nem cortar efeitos.
2. **Nenhuma regressão no port:** cada mudança desligada por padrão até provada, com as provas da seção 28 (x86 e PPC
   sem mapa, listas, `divergencias.py`, objetos e `.text`, roteiros e save) e, no console, imagem igual e prazo
   medido. Mudança que não prove igualdade não entra.
3. **De olho na resolução maior:** entre caminhos equivalentes, preferir o que também abre folga para o 720p adiado
   (decisão 26), sem que isso vire requisito desta etapa.
4. **Se o reprojeto não fechar** sem regressão, aceitar a exceção (opção E da seção 31): imagens de três vblanks só
   nas trocas de cena dentro da luta, nenhuma de quatro ou mais, conferidas nas três janelas longas. Os termos exatos
   voltam ao mantenedor com os números antes de valer, e a mesma regra se aplica à tela dividida da F7 (decisão 28).

## 30. Os ícones dos botões do 360 entram na conversão da ISO (28/10/2026)

O estudo `pesquisa/04-icones-botoes.md` achou os 28 ícones numa folha só do arquivo de boot (`00004.bin`, entrada 8),
que serve o texto, o HUD, as lições e a lista de golpes. O mantenedor escolheu:

1. **A troca é um passo da conversão da ISO** (opção a do estudo), no código de conversão comum, para valer na conversão
   pelo PC (`convert_iso.py`) e na conversão pelo próprio console quando ela vier (F8, pendência 2: o console detecta
   a ISO não convertida e faz a conversão). Reconverter não pesa: o repositório é privado, e a conversão que for
   publicada já sai com os ícones. A marca da ISO convertida muda de versão, e uma convertida sem os ícones é recusada com a mesma caixa
   da original, sem caixa própria de versão (o mantenedor não quer: só a conversão publicada vai existir).
2. **Só os ícones do 360 no console.** Os do PS2 continuam nas builds de teste do WSL, que leem os dados originais.
3. **O "voltar" dos menus continua no Y**, fiel ao físico (o jogo volta com o triângulo): só a arte muda, nenhuma
   mudança de entrada.
4. **A arte é a do Kenney** ([Input Prompts](https://opengameart.org/node/159839), versão 1.5A, de Kenney,
   www.kenney.nl, domínio público CC0), escolhida numa comparação com uma arte gerada pelo projeto e com
   a do Xelu, todas reduzidas a 32x32 e 16 cores. A licença não exige crédito, mas o mantenedor quer o crédito ao autor
   no repositório. Nunca a arte da Microsoft, nenhum byte do jogo no repositório. O passo da conversão recebe a arte
   como entrada, para trocar de fonte sem mexer no resto.
5. **SELECT fica como está:** o 360 também tem o botão de selecionar, então nem o ícone 8 nem o texto "SELECT button"
   da lição mudam.

## 31. F6: a igualdade x86 = PPC basta como referência do decodificador de filme (28/10/2026)

A rodada final da F6 (etapa 9) exigia comparar o decodificador de filme do port com o programa de referência do
libmpeg2 (`mpeg2test`), que não existe no clone do upstream. O mantenedor escolheu aceitar a prova que já existe: os 7.010
quadros dos filmes com hash RGBA idêntico entre x86 e PPC, mais os filmes vistos certos no console (22/10 e 28/10).
O caso `filme-referencia-upstream` deixa de reprovar a rodada e passa a constar como dispensado por esta decisão;
não se busca nem se compila o `mpeg2test`.

## 32. F5: o alfa exato vira padrão quando provado, e os prefixos vão para o D3D (28/10/2026)

Com o reprojeto da decisão 29 em andamento, o mantenedor respondeu às duas perguntas da seção 36 do `08-gravacao.md`:

1. **O alfa exato vira o padrão da build** (a chave de compilação `BT3_ALFA_ORIGEM` passa a ser a da build normal)
   quando o console confirmar o ganho nas repetições da rodada ap35a2810 e as provas da seção 28 mostrarem a mesma
   imagem e o mesmo jogo. Na primeira abertura com o corte (alfa1, 28/10), a imagem longa do 6929 sumiu.
2. **Os prefixos vão para o D3D** (`BT3_GS_LOTES`, desligado por padrão), começando pela medida do relógio da
   gravação por faixa no Xenon. As duas consultas que mudam de lugar (o plano do quadro anterior e o limite do DATE)
   exigem a prova de imagem igual antes de qualquer ganho valer. O teto do modelo no 6960 é de 13,0 a 15,9 ms contra
   os 10,6 que faltam; se a medida no console mostrar que não fecha, os números voltam ao mantenedor para a exceção E.

## 33. F8: as escolhas do escopo da primeira release (29/10/2026)

O escopo da F8 (`plano/F8/00-escopo.md`, seção 6) pediu onze escolhas. O mantenedor respondeu:

1. **Sem prévia antes da F7 completa:** uma release só, a `1.0.0`.
2. **Sem opções do port nem remapeamento** na primeira release: padrões fixos e a configuração de controle do próprio jogo.
3. **16:9 seguindo o ajuste de tela do painel:** aprovado, mas fica para depois da primeira release (até lá, 16:9 fixo).
4. **Vibração:** entra na primeira release.
5. **Importar e exportar saves:** fora da primeira release.
6. **Conversão da ISO:** o README dá as duas opções, a conversão no próprio console e o `convert_iso.py` no PC.
7. **Nome e versão:** `1.0.0`, e o pacote sem o "xbx" do nome do repositório (`bt3-x360-1.0.0.zip`).
8. **O `release.yml` do upstream:** desligado no GitHub em 29/10. No futuro, pensar num workflow de release do 360,
   se o upstream ainda não tiver um.
9. **README do usuário:** os oito pontos do escopo.
10. **Gaps de imagem:** só o deserto à noite escuro entra na primeira release; o preto de Namek no Shenlong não importa
    para ela e fica para depois.
11. **Publicação:** o repositório vira público e a release sai junto com a abertura dele. Os relatórios de queda vão
    para as issues do GitHub, com regras contra spam (modelo de issue com campos obrigatórios, o `crash.txt` e a versão,
    rótulos e o que não é aceito).

## 34. F8: o brilho somado do 360 igual ao do port de PC, a 60% (29/10/2026)

Na pendência 5 da F8 (o deserto à noite escuro demais no console), a H9 da F5 (`plano/F5/09.md`) apontava o brilho
somado do 360 mais fraco e deslocado que o do rasterizador x86. O port de PC soma o brilho e o clarão a 60% do que as
passadas do jogo dão (`GLOW_DEFAULT 60`, `port/src/gs/gs_draw.h`, escolha do upstream de 06/10). O mantenedor decidiu:

1. **O brilho do 360 fica igual ao do port de PC com 60%**: forma, posição e força do halo como as do caminho de GPU do
   PC. **Não sobe para os 100% do PS2** (a preferência é não ficar muito brilhoso).
2. A referência das medidas é a do PC, não a do PS2: o rasterizador x86 só serve com o filtro bilinear do GS, o alfa
   preso do PC e o `BT3_GLOW` (o diagnóstico `port/x360/tools/diag_bilinear.patch`, só no WSL); sem eles ele lê a cadeia
   do brilho no ponto e desloca o halo (`plano/F8/05-brilho.md`).

## 35. F7: os lotes de conteúdo ficam para depois da primeira release, e a PPC roda por amostra (29/10/2026)

A etapa 4 da F7 (elenco, trajes, transformações, fusões, estágios) foi estimada em 256 a 316 h de máquina no ritmo do
Deck (`plano/F7/04.md`, seção 2), e as etapas 4, 5 e 6 juntas em 360 a 500 h: de uma a três semanas com o WSL e o Deck
ligados. Quase todo esse custo é a PPC no qemu, que só prova que o código big-endian se comporta como o x86, coisa já
provada nas F4 e F6 e nos pilotos da F7 (e aceita como referência na decisão 31). O mantenedor decidiu:

1. **As etapas 4, 5 e 6 da F7 não rodam para a primeira release.** O lote do elenco, pronto e provado na x86 em
   laboratório, foi desarmado antes de rodar. A primeira release não espera a F7 inteira; o critério de conteúdo da F8
   passa a ser a F7 sem essas três etapas.
2. **Quando os lotes voltarem, a x86 roda todos os casos** (memória e imagens) e **a PPC roda uma amostra**: um ou dois
   casos por família, os mais diferentes entre si (forma gigante, fusão, estágio que muda), e todo caso em que a x86
   mostrar algo fora do esperado. O console segue com a inspeção por família.


## 36. A conversão continua antecipada, e os pacotes de menu entram nela (29/10/2026)

As quedas do Final Flash no Broly e do Dragon Fist do Goku SSJ3 e a trava do Father-Son vieram de arquivos que o
conversor não cobre (a transição de destruição do cenário, o modelo extra do golpe), não de a conversão ser feita antes
da carga: com a conversão na carga, o mesmo conversor deixaria os mesmos arquivos crus. Medido no console: converter os
3.325 arquivos leva 71,5 s de CPU (uns 21 ms por arquivo), e na F4 a conversão na carga somava 772 ms em 28 arquivos do
boot; na luta, as cargas de transformação, troca de membro, modelo de golpe e cenário pagariam de 1 a 9 quadros longos
cada (estimado), contra o zero da decisão 27. O mantenedor decidiu:

1. **A conversão segue antecipada** (na ISO, pelo console ou pelo PC). A cobertura do conversor é que se fecha, pelo
   banco de carga estendido a tudo que o jogo carrega (`plano/F7/05-banco-de-carga.md`).
2. **Os pacotes de menu que ainda se convertem na carga** (`Port_ConvertMenuPack`, chamado pelos menus do jogo; o
   amostrador os viu nos carregamentos dos menus) passam para a conversão da ISO, na mesma versão nova da marca que as
   correções do banco trouxerem. O que for montado só na memória em tempo de execução, sem arquivo na ISO, continua
   convertido na carga e fica listado.

## 37. F8: a imagem da primeira release é a 1,4 com o MSAA 2x, sem o FXAA (30/10/2026)

O mantenedor não ficou satisfeito com a nitidez da 1,33 com o FXAA nem da 1,5; o protótipo do MSAA resolveu o incômodo dele, e
o FXAA por cima não acrescentou (`plano/F8/10-msaa.md`, seção 8). A rodada do MSAA completo (seção 9.9) mediu na luta da
1,4 uma folga da GPU com mediana de 8,9 ms e 1% piores em 3,1 ms. O mantenedor decidiu:

1. **A escala padrão passa a 1,4** (área de 640 x 480, alvo de 896 x 672), no lugar da 1,33 de 23/10. A 1,5 fica de fora:
   com o MSAA ela encosta no prazo (pausa com mínimo de 0,0 ms).
2. **O MSAA 2x fica ligado por padrão** (`BT3_MSAA=2`), com as vagas e o contorno por amostra; a volta exata fica
   desligada (custa uns 0,5 ms e as capturas com e sem ela deram iguais); a arte 2D também passa pelo MSAA.
3. **O FXAA sai do padrão** (`BT3_FXAA=0`) e a `BT3_OTIM_SEMTEX` entra (uns 2,6 ms, sem mudar um pixel).
4. **Os 60 quadros por segundo ficam para depois** (a interpolação do port de PC dobraria o trabalho da GPU), e não há
   meta numérica para o MSAA agora.

## 38. F5: a primeira release sai com a exceção E (31/10/2026)

O reprojeto da decisão 29 não fechou o zero: os prefixos (`BT3_GS_LOTES`) pioraram o ritmo até desligados e saíram da
primeira release (`plano/F5/08-gravacao.md`, seção 41), e o alfa exato entrou como padrão (decisão 32). No duelo do
`f5_duelo.txt` a build normal ficou com 3 imagens de três vblanks em 2.334 no combate e nenhuma de quatro ou mais
(`nor1`, rodada `le40a2910` de 30/10). O mantenedor aceitou a exceção E do item 4 da decisão 29 para a primeira release:
imagens de três vblanks só nas trocas de cena dentro da luta, nenhuma de quatro ou mais, conferidas na sessão final com
a build da release; a mesma regra vale para a tela dividida da F7 (decisão 28). O zero continua como meta depois da
release.

## 39. F8: a tela dividida da primeira release sai com o recorte do estágio e o desenho no núcleo do áudio (31/10/2026)

O mantenedor achou lenta a luta dividida e quis a melhora nesta release (`plano/F8/13-tela-dividida.md`). No roteiro
`f7_perfil_dividido.txt` (só defesa, três janelas de 600 passos), o trabalho por passo e as imagens de três vblanks ou
mais ficaram assim:

| Rodada | Variante | p50 | p95 | 3 ou mais | Velocidade do jogo |
|---|---|---:|---:|---:|---:|
| `dvb` | base da release | 34,5 | 39,2 | 16,9% | 92,5% |
| `dvc` | recorte do estágio (C1) | 33,3 | 36,4 | 7,9% | 96,5% |
| `dvd` | C1 e a cópia do XDK (D2) | 35,8 | | 21,3% | pior |
| `dvh4` | C1 e o desenho na hw4 | 30,2 | 30,4 | 0,4% | 100% |
| `dvh5` | C1 e o desenho na hw5 | 30,2 | 30,4 | 0,8% na janela fria, 0 nas outras | 100% |

O som não perdeu nada nas duas do núcleo do áudio (faltas 0, BuffersQueued mínimo 3, pior bloco 0). O duelo de um
jogador (`f5_duelo.txt`, `dh5duelo` contra a `i1` do mesmo dia) ficou igual: combate com trabalho p50 25,81 contra
25,72 ms e p95 30,69 contra 30,61, razão 0,9972 nos dois, as mesmas 3 imagens de três vblanks em 2.334, som sem falta.

1. **`BT3_DIVIDIDA_RECORTE` passa a ligada por padrão no 360** (desligável com 0; no port de PC continua desligada).
   A imagem é a mesma: dez capturas iguais na x86 com e sem, e a sabotagem do recorte mudou nove delas.
2. **`BT3_GS_DESENHO_HW` passa a 5 por padrão** (a irmã do misturador do áudio), no lugar da 3. A 5 ficou à frente da 4
   no pior caso da janela fria (p99 34,6 contra 48,1 ms).
3. **A cópia do XDK (D2, `BT3_COPIA_XMEM`) fica de fora**: a gravação piorou de 33,2 para 35,9 ms.
4. A luta dividida jogada à mão se confere na sessão final da release; a regra da decisão 38 vale para ela.

## 40. F9: BT4 e tela dividida pela base do Tag Team, com licença AGPL-3.0 (04/11/2026)

O mantenedor aprovou incorporar deliberadamente a v0.1.37 do Tenkaichi3Decomp e aceitar
sua licença AGPL-3.0. O LICENSE passa a ser o do upstream, conservando LICENSE-MIT.
As menções públicas de licença do fork e do pacote ficam para a auditoria do mantenedor;
a lista de propostas acompanha a entrega da etapa 1.

A frente passa a abranger o Budokai Tenkaichi 4 B14 Rev2 e a tela dividida local
para dois a quatro jogadores. A fonte principal será o Tag Team nativo,
`troca/ref/tagteam-nativo`, base v0.1.37, AGPL-3.0, que já tem BT3 e BT4 no mesmo
executável por perfil (`PortGame_IsBT4()`). As lacunas do BT4 e a leitura dos
quatro pacotes virão do BT4decomp, `troca/ref/bt4decomp`, base v0.1.39.5,
AGPL-3.0. Isso substitui a orientação da decisão 16 de reescrever a tela dividida.
(Conferido no `troca` em 11/11/2026: `ref/tagteam-nativo` é `tehmufti/Budokai-Tenkaichi-3-Tag-Team-Mod-PC_Recomp-`
na tag `v0.1.0-beta.4`, `9b02e8c3`; `ref/bt4decomp` é `NauTaro/DBZ-BT4-Tag-Team-Decomp` na tag `v0.1.39.5-R2`,
`f1031069`. O que as duas andaram depois está na [pesquisa 08](pesquisa/08-upstream-tag-team.md).)
Online e voz de rede ficam fora do 360. A etapa 1 incorpora só a v0.1.37,
sem código dessas duas referências.

Haverá um único `default.xex`, que escolhe BT3 ou BT4 pelos dados da pasta,
com saves e tabelas do executável separados por jogo. O conversor de PC entrega
os dados BT4 em partes de até 4 GiB. A implementação fica nas etapas seguintes.

O desempenho será medido no console com uma, duas, três e quatro vistas. Para
três e quatro, a prioridade dos cortes é: reusar ossos e matrizes calculados uma
vez por quadro; limitar efeitos por número de vistas; simplificar cenário;
simplificar lutadores distantes; por último alternar a atualização das vistas.
Nenhum corte pode mudar a luta. Efeitos que usam `rand()` têm de consumir os
mesmos sorteios sem desenhar ou usar gerador próprio, com a luta comparada pelos
roteiros. As cinco etapas e os limites desta integração estão em
[plano/F9/01-base.md](plano/F9/01-base.md).


**Decisões do mantenedor em 11/11/2026, para a primeira release com BT4 e Tag Team:**
- As cinco recusas (arenas 11 e 46, normais e divididas, `pzs4us1/01533`, `01568`, `01632`, `01667`, e a câmera da técnica 4,
  `pzs4us2/02209`): as receitas de teste que hoje as aceitam (o reparo do cenário antecipado na conversão) passam a
  receitas normais **depois do teste do mantenedor no console** com a imagem de teste. Até esse teste, a imagem de
  release continua recusando.
- As mudanças do Tag Team nativo e do BT4decomp levantadas na [pesquisa 08](pesquisa/08-upstream-tag-team.md) entram
  **antes** da primeira release com BT4: o `ef016d6` inteiro (Solar Flare com vários lutadores, reviver aliado, pausas
  cinemáticas, clash do BT4 com Círculo), a guarda do `stageFx` (`eft_k.c`), o recorte de itens e da habilidade 0x7B
  do `battle_load.c`, o `CS_CELL.id` do seletor e a pista dos blocos coloridos (`275275a`), conferida contra o nosso
  caminho de desenho. As esteiras de água não (já temos). A troca de corpo do Ginyu fica fora salvo pedido.
- (11/11, à noite) Complemento de equipamentos do BT4 (`native-bt4-custom.bin`) corrompido no 360: no lugar do
  `exit(2)` do upstream, a caixa de erro do sistema e a volta ao dashboard, como na recusa dos mods. A gravação do
  complemento na PPC e no 360, que não acontecia, foi corrigida na `bt4-etapas34` (`3e986921`).
- (11/11, à noite) A imagem do BT4 no console se chama `bt4-x360.000`, `bt4-x360.001` e `bt4-x360.idx`, e o leitor procura
  os dois nomes (o do BT3 e o do BT4), sem o jogador do BT4 ter arquivo com "bt3" no nome.
- (12/11) O texto da caixa do complemento corrompido fica como o Cursor propôs ("Equipment save damaged" / "The file
  native-bt4-custom.bin in your saves folder is damaged. Restore a good copy or delete it, then start the game again.").
  Com as duas imagens boas na pasta e sem `BT3_ISO`, **abre o BT4** (quem instala o BT4 por cima de uma pasta do BT3 cai
  no BT4); a primeira boa na nova ordem vence e o `BT3_ISO` explícito vale sempre. O "ISO not found" não muda.
- (12/11, à noite) Das cinco recusas, **três aprovadas no console** com a imagem de teste: as arenas 11 e 46 normais
  (`pzs4us1/01533`, `01568`, no Duelo e na luta em equipe do Tag Team) e a câmera da técnica 4 do Broly SSJ3
  (`pzs4us2/02209`, depois do conserto do `Conv_Camera`, pendência 33). As receitas de teste dessas três passam a receitas
  normais. As variantes divididas (`01632`, `01667`) continuam recusadas até o teste: o jogo só as carrega com a regra da
  luta em tela dividida (`Battle_IsSplitScreen`, `screenMode == 1`, `battle_load.c:210`), que o Tag Team não usa.
- (15/11) **As cinco receitas de teste viram normais na 1.2.0, inclusive as duas variantes divididas** (`01632`,
  `01667`), sem teste no console: são as mesmas receitas das três aprovadas e nenhum modo visto as carrega. Sem isso a
  imagem de release não sai (o `imagem_bt4.py` sem `--teste` recusa a imagem inteira se sobrar uma entrada sem receita
  aprovada). A imagem do BT4 da release passa a ser normal, e o jogador não precisa mais do `BT3_IMAGEM_TESTE=1`.
  Alternativas recusadas: manter a imagem de teste na release, ou deixar as duas fora da imagem com recusa no leitor.
- (15/11) **A 1.2.0 é a primeira release com BT4 e Tag Team**, e leva o conversor de Windows (`converter.bat`, branch
  `conv-windows`) no pacote. As notas são o que mudou desde a 1.1.0.

**11/11/2026, objetos de estágio sem definição (decisão do mantenedor, opção 1 de três):** o estágio 58 do B14 tem 19
objetos e 11 definições; o `StgObj_LoadDef` lia além da tabela e o 360 tirava dali outros valores que o PS2 e o PC
(o banco pela imagem recusou). No perfil BT4, objeto sem definição recebe vida 0, tipo 0 e nenhum pai (-1), nas duas
builds. Deixa de copiar o lixo do PS2 nesses objetos; o BT3 não muda. Alternativas recusadas: reproduzir os bytes do
PS2 na receita, ou recusar o estágio.

## 41. F8: modificadas pelo executável USA, partes fora dos AFS e recusa de formatos incompatíveis (4/11/2026)

Aplicação da tarefa `conversor-mods`, com a opção conservadora nela autorizada:

1. A identidade de uma modificada depende de `SLUS_216.78`, `BIN/DBZP.BIN` e da estrutura dos três AFS, com limites
   conferidos. O hash da ISO inteira classifica a USA exata, sem ser uma lista de mods permitidos. Entradas com
   conversor têm tamanho e SHA256 da USA numa tabela numérica; diferentes passam pelo conversor do formato, e
   arquivos sem conversor continuam copiados crus. Cobertura incompleta ou formato desconhecido é recusa fatal.
2. A USA exata conserva todos os bytes da receita v4 anterior, incluindo o selo histórico. Modificadas usam v5
   no offset 80 do arquivo, após conferir que o setor de sistema está livre, com tamanho de 64 bits, SHA256 da
   origem efetiva e procedência `modificada`. Uma leitura integral prévia permite distinguir mods do mesmo tamanho;
   a passagem precisa reproduzir seu hash antes da publicação.
3. O arquivo lógico usa partes de até 4 GiB menos 1 MiB e manifesto separado, com nomes curtos para FATX. O índice
   de conversão fica fora do cabeçalho AFS. O programa C de PC e o console usam o mesmo núcleo; a biblioteca de E/S
   permite posições maiores que 4 GiB. Isso prepara a E/S do BT4, sem declarar seus formatos ou executável aceitos.
4. Na PT-BR fornecida, só as três caudas zeradas ganharam tolerância. O pacote de Opções com 27 seções e os sete
   file[0] com duas entradas não atendem aos leitores da USA e recebem recusa explícita, sem publicação. Não se
   inventa uma conversão nem se embutem dados originais para repará-los. A prova positiva com essa PT-BR fica
   pendente. Um controle privado com oito entradas restauradas da ISO do usuário não conta como essa prova.
5. Por decisão do mantenedor em 4/11, a sonda e o leitor exFAT saem do escopo. Os commits da sonda são revertidos
   com `git revert`. Não há transferência da ISO pela rede. Origens acima de 4 GiB são convertidas somente
   no PC e levadas ao 360 em partes; o BT3 que cabe no armazenamento continua convertendo no console.
6. Haverá um `default.xex` único para BT3 e BT4, escolhido pelos dados. As assinaturas `BT3X360-ISO` e
   `BT3X360-PARTES` identificam BT3, inclusive numa modificada. O BT4 futuro terá identidade própria nos dados.
   A E/S com 64 bits e o inventário separado do cabeçalho AFS permitem ampliar pacotes e formatos nessa outra tarefa.

Detalhes e critérios em [F8/03](plano/F8/03-conversao-console.md). Os novos textos ingleses em `iso_avisos.h` são
propostas em uso, a revisar pelo mantenedor; não bloqueiam o desenvolvimento. A rodada WSL foi aprovada e a compilação
cruzada Windows passou; execução Windows, XDK e console continuam provas separadas da simulação Linux.

Atualização pela tarefa `conversor-ptbr` (4/11/2026): o mantenedor pediu superar as oito recusas mediante prova da PT-BR
intacta, substituindo o encerramento conservador da tarefa anterior. A investigação encontrou queda na x86 crua
antes da conversão, durante `Option_Init`, e corrigiu a identificação dos sete arquivos finais: são modelos extras,
não vagas do elenco. O leitor real devolve um ponteiro ao fim de cada um ao pedir o modelo. Isso ainda não explica
o comportamento do PS2 nem cumpre o pedido de aceitação. A recusa continua no código enquanto essa divergência
estiver sem solução; não constitui aprovação de novo escopo pelo mantenedor. Evidências e limites em
[F8/03, investigação da PT-BR intacta](plano/F8/03-conversao-console.md#investigação-da-pt-br-intacta-tarefa-conversor-ptbr-4112026).

Julgamento da rodada final: Opções reprovada na x86 crua; instaladores host e PPC recusam 00453 com saída 4.
O Duelo passa, com nove imagens iguais, sem ler as oito entradas em questão. Isso fecha a investigação registrada,
mas mantém pendente o aceite pedido; o resultado global do serviço não aprova a PT-BR.


### Proposta para confirmação no console: mods por pacote ou pasta

A tarefa `mods-caminho` implementa as decisões do mantenedor de 7/11/2026:
[formato e fluxo](mods.md), pacote recomendado e pasta solta preservada com
aviso vermelho, identidade cumulativa separada dos saves, marca estável nos
relatórios e rótulo manual `modded-setup`. Na coexistência, por caminho,
a opção conservadora é pacote antes do solto, e ambos antes da ISO. Pacote
inválido ou de outra base bloqueia o jogo, sem fallback silencioso. Não muda
BT4 nem amplia as famílias cruas aprovadas pelo piloto. A implementação WSL
não constitui aprovação de imagem, texto novo de recusa ou custo no Xenon;
a revisão do console continua pendente.

**Revisão no console, 9/11/2026 (branch `mods-telas`).** O aviso desenhado à mão esperava um A sem dizer nada e
parecia travado. Fica decidido: o aviso "Unsupported" do pacote usa a mesma pergunta da conversão da ISO (OK e Cancel
selecionáveis, Cancel ao abrir, B cancela); Cancel volta ao dashboard sem registrar o aviso como visto. As recusas do
pacote (outra base, falha de verificação) são erros e usam a janela do sistema, como as recusas da ISO no boot, com os
textos aprovados sem a frase "Press A to exit.". A tela vermelha dos arquivos soltos fica como estava. Títulos
"Load mods" e "Cannot load mods" aprovados em 11/11/2026. A frase "Press A to continue or B to exit." foi
recusada. Fica para o lançamento das próximas versões: o Bad Avatar sem DashLaunch fecha a janela do sistema sozinho
(motivo da pergunta própria da conversão), o que afeta todas as recusas e a caixa de queda.

## 42. F8: a imagem da luta com os tratamentos de desfoque do PC, a distância a 25% e mipmap gerado (05/11/2026)

(Os números 40 e 41 são o BT4 com o Tag Team, do `bt4-base`, e as modificadas do `conversor-dublagens`, que entram por merge.)

O mantenedor achou a imagem do cenário macia demais e, jogando, apontou dois incômodos: o desfoque da distância (`StgFog_Draw`,
confirmado em 04/11 com o corte) e um cintilado no cenário. Sessão de console de 05/11, à mão, com o estágio que ele usa:

1. **Os cinco tratamentos de desfoque do port de PC ficam ligados por padrão no 360** (`BT3_SHARP_BLUR`,
   `BT3_DISTANCIA_NATIVA`, `BT3_DISTANCIA_MEDIA`, `BT3_GLOW_BLOCK`, `BT3_GLOW_NATIVE`; `=0` desliga cada um). Ficaram
   melhores que a base, e a GPU não piorou: folga mediana 9,6 ms contra 8,8 e nenhuma imagem fora do prazo, contra 2 na
   base (partidas diferentes, sem medida exata).
2. **A força do desfoque da distância passa a 25%** (`BT3_DISTANCIA_FORCA`, nova, de 0 a 100): a tabela de alfas por
   profundidade do `StgFog_BuildClut` multiplicada pela força. O passe é desenhado igual, sem custo na GPU. Com 100% o
   desfoque ainda parecia agressivo; ele testou 55% e escolheu 25%.
3. **As texturas do jogo de 32 x 32 ou mais ganham mipmap gerado** (`BT3_MIPMAP`, nova, ligada por padrão): a cadeia
   inteira de níveis pela média de 2 x 2, tiled e sem cauda compartilhada, e o filtro linear entre níveis; nas regiões
   presas (`CLAMP` 2) só o nível 0. O cintilado era o do cenário com a câmera em movimento, nunca nos lutadores nem só
   nas bordas; com o mipmap "praticamente sumiu", sobrando um pouco nas árvores (folhagem com teste de alfa). O jogo nunca
   pede mipmap (sonda na luta do `f5_duelo`: MXL 0 em 97 milhões de primitivas com textura, nenhuma escrita em MIPTBP), então
   é melhoria sobre o PS2, que escondia o serrilhado na saída entrelaçada e analógica.
   Na mesma sessão: a cadeia para em 32 x 32 (na forma não compactada os níveis menores custavam um bloco de 4 KB cada e a
   memória das texturas tinha subido 51%) e, nos desenhos com teste de alfa, o alfa vem do nível 0 (com a média a folhagem
   sumia de perto; uma conservação da cobertura com limite chutado desmatou o cenário e ficou desligada, `BT3_MIPMAP_REF`).
   O mantenedor aprovou: plantas "ótimas" e o cintilado resolvido. No roteiro do Duelo (mesma luta): texturas 107,2 MB contra
   81,9 sem mipmap (teto 128, 111 MB livres), folga da GPU no combate mediana 8,4 ms contra 8,6 e p1 2,6 contra 2,8, e 7
   imagens atrasadas no começo da luta contra nenhuma (a geração dos níveis na carga; a tirar do caminho crítico).
4. Ficam opcionais e desligados: o alfa para cobertura (`BT3_MSAA_A2C`, não ajudou as árvores o bastante) e o filtro
   antitremulação do PS2 na cópia para a tela (`BT3_FILTRO_PS2`, nova; o PS2 mistura os dois circuitos de leitura meio a
   meio, `Gfx_SetDisplayRegs`; não mudou o cintilado).

5. **Sessão de 06/11 (build 3c2dd577 e seguinte).** A média de 2 x 2 dos níveis passou para o VMX128, e o log ganhou o
   custo do mipmap por trecho. No roteiro do Duelo o combate voltou ao de sem mipmap (p50 25,67 ms e 196 passos acima
   de 30 ms, contra 25,97 e 334 com a média escalar); no começo da luta, 54 passos acima de 30 ms (103 antes, 47 sem
   mipmap) e 2 imagens de três vblanks, essas pela GPU acabando ~5 ms depois do prazo, não pela geração. O mipmap custou
   390 ms na partida inteira (608 texturas), 86 ms no pior trecho (a carga da luta), 7,4 ms na pior textura.
   **O alfa da folhagem passa a 50%** (`BT3_MIPMAP_ALFA`, nova, de 0 a 100): nos desenhos com teste de alfa, o alfa usa
   metade dos gradientes da cor, um nível mais nítido que ela. Com 0 (só o nível 0) as plantas ficavam nítidas em
   qualquer distância; com 50 "mais naturais"; 25 não teve diferença visível de 50.
   Efeito conhecido do mipmap, aceito por enquanto: **listras na sombra dos lutadores** em alguns ângulos (somem com
   `BT3_MIPMAP=0`; provavelmente a textura em degraus do sombreado lida num nível reduzido). O mantenedor confere no jogo
   original se algo parecido existe; se for preciso, tira-se o mipmap só dessas texturas.
6. **Sessão de 06/11 à tarde (build 3782f8fd): lutadores e folhagem.** No jogo livre o mantenedor achou o lutador estranho.
   A causa: a segunda passada do lutador (programa 0 da VU1) lê a rampa do sombreado como tabela, em (0,5 + 0,5 N.L, 0),
   e a subtrai da cor; o jogo a declara com 256 x 256 (PSMT8, bloco 0x3D40) para 2 linhas reais, e os níveis gerados
   misturavam faixas e o que vinha depois na memória do GS. **Padrão novo `BT3_MIPMAP_LUTADOR=1`:** a rampa e o fade
   (0x3D40..0x3E80) só com o nível 0; os materiais do lutador (0x3480 com paleta em 0x3C00) com níveis, porque de longe
   guardam o detalhe que o mantenedor viu sumir sem eles (0 tira de tudo do lutador; 2 é o antigo). Listras e o aspecto
   estranho sumiram. No roteiro do Duelo o combate ficou igual com e sem níveis nos materiais (p50 25,61 e 25,60 ms,
   0,13% de imagens de três vblanks); no começo da luta, 2 imagens de três vblanks com eles e 0 sem, pelas ~160 texturas
   a mais na carga. **O alfa da folhagem volta a 0** (`BT3_MIPMAP_ALFA`): no cenário do Duelo o 50 deixava as árvores
   ralas ("desmatadas"); o 25 melhorou e o 0 foi o escolhido. Combate igual nos três (p50 25,61 a 25,62 ms).

Descartados no console como causa do cintilado: o desfoque da distância, o panorâmico, o filtro de nitidez, o filtro
antitremulação, a profundidade da VU1 (`BT3_CORTE=0`) e o 16:9. 

## 43. A tela vermelha de falha é só dos testes; o público não a vê (06/11/2026)

As decisões 40 e 41 registram os ramos próprios, cujas implementações ficam fora da 1.1.0.

A tela vermelha do `main360.cpp` (laço com a cor da fase depois de uma falha, o motivo só no `bt3xbx.log` e no
`output.txt`) serve às nossas rodadas: diz que falhou e onde procurar. Em 06/11 ela apareceu no console por um
caminho de roteiro errado no `environment.txt`, e o mantenedor reafirmou o que já valia desde a preparação da 1.0.x,
junto com o log e os diagnósticos desligados na versão pública:

1. **Na versão pública o usuário final não vê a tela vermelha.** Ela continua nas builds de teste.
2. Fechamento na preparação da 1.1.0: caixa do sistema com motivo em inglês, apresentações vivas até o OK e
   volta ao dashboard. Textos novos são propostas para auditoria do mantenedor em [release-1.1.0](release-1.1.0.md).
   A cor exige compilação BT3_TESTE_FALHAS=1; log ligado não habilita cor na build pública.
3. Falha no início do renderer conserva o dispositivo da main para o aviso e sai pelo caminho comum. Sem
   dispositivo, não há Present para a caixa ou Guide: volta diretamente ao dashboard. Também sai diretamente se
   a UI recusar o aviso ou se produtores pendentes impedirem a recuperação segura do dispositivo.

## 44. Cortes que mudam a imagem só no modo Tag Team (14/11/2026)

O mantenedor decidiu que toda otimização que muda a imagem vale só no modo Tag Team, com qualquer número de telas, e
nunca fora dele. As otimizações de imagem idêntica (provadas por capturas iguais e conferência) seguem valendo em todo
o jogo.

1. **Cortes de hoje:** o turno das vistas (`BT3_VISTAS_TURNO`, ligado por padrão desde 13/11, metade das vistas com o
   quadro anterior) e a aura a cada 2 quadros (`BT3_AURA_METADE`, em desenvolvimento). Correção (15/11): o turno já olha
   o modo desde o primeiro commit (`vistas_turno360.c` conta as vistas só com `TagTeam_Active()`, e o `vt_decide` só
   reveza com 3 ou 4 vistas visíveis); nunca agiu no 1x1 dividido. A frase anterior, que dizia o contrário, estava errada.
2. **A condição é o modo de jogo, não o número de vistas.** Um 1x1 dividido não é Tag Team. E o contrário também vale:
   o Tag Team de uma tela e o de duas telas são Tag Team e devem receber os cortes.
3. **Descartados ou fora por mudar a imagem sem ganho que pague:** o turno no Ready/Go (`BT3_VISTAS_PRONTO`): a luta
   inteira sai visualmente diferente da referência (a lógica não diverge), mesmo com o quadro cheio de realinhamento.
4. **Não vale agora:** o pulo de quadro (troca 2 a 3% de lentidão por 12 a 20% de imagens a menos, porque o jogo e a
   gravação estão no limite juntos).
5. **Pedido do mantenedor, adiado (15/11): os cortes do Tag Team também com uma e com duas telas.** Hoje o único corte
   ligado, o turno das vistas, só age com 3 ou 4 vistas, então o Tag Team de uma tela e o de duas não ganham nada. O
   pedido é que todo corte exclusivo do Tag Team valha nele com qualquer número de telas, inclusive uma só. O turno, como
   está, não serve para uma tela (não há outra vista para revezar); com uma ou duas telas o corte tem de ser outro (a aura
   a cada 2 quadros, que lá fica a 15 por segundo, ou outro que se escolher), ou o turno estendido a 2 vistas. Limite do
   mantenedor para qualquer um deles: nada a menos de 15 por segundo em cada vista (a aura a 7,5 com o turno foi
   recusada). Antes de fazer: medir se o Tag Team de uma e de duas telas passa dos 33 ms (falta roteiro de cada um).
6. **Nota de 15/11: nenhum corte novo.** Depois da medida de desligar cada elemento no Tag Team de quatro vistas
   (nenhum elemento sozinho passa de 0,2 quadro por segundo de ganho, porque a gravação continua em ~34 ms nos quadros
   lentos com qualquer um deles desligado), o mantenedor decidiu não cortar mais nada. A aura a cada 2 quadros
   (`BT3_AURA_METADE`, branches `bt4-aura-metade` e `bt4-aura3`) não entra, e o pedido do item 5 fica cancelado. O único
   corte que muda a imagem continua o turno das vistas do item 1.

## 45. Conversor global: a junção das frentes A a D e o que vai na release 1.2.0 (19/11/2026)

Respostas do mantenedor às entregas das frentes A (conversão tolerante), B (nada de mod específico), C (verificadores)
e D (BT4 que muda de tamanho). O `dev` já tem a 44; o conv-global para na 43, e esta entra só para registrar.

1. **Junção.** Aprovado juntar conv-verificador, conv-generico, conv-tolerante e conv-bt4tam no conv-global, refazer as
   provas da junção e gerar o `.xex` para a sessão de console convglobal1. Conflito previsto no `roteiros.sh`: a
   frente A pôs `--tolerante` e a C trocou `LARGURA_CONHECIDA` por `CLASSES_LARGURA`; valem as duas.
2. **Frente B, nada de específico de mod.** Entrada extra no AFS2: aceitar, crua, com teto de 70000. Em
   `conv/hibrido.c:86` generalizar (`id >= 3398` no AFS1, qualquer id no AFS0), como a regra do inventário. As regras R2
   a R7 passam a critério estrutural. Testes e ferramentas com ISO de mod (R10 a R13) recebem a ISO por argumento. O
   gerador genérico de roteiro de duelo, missão e História fica para depois. Os documentos históricos com ids da Latino
   e da BR ficam como registro.
3. **Frente C, verificadores.** O 448 s2 (`Flash_ClipSetUv`, u32 onde a receita marca byte, valor sempre 0xFFFFFFFF,
   que existe também na USA) entra como classe aceita, mas só vale se o valor lido for igual nas duas larguras. O
   memdiff aceita resto curto pelo deslocamento de um fragmento ancorado do mesmo bloco. Consertar a testemunha do gdb
   (`EftBubble_Init`) e o validador (`EftPropShotMgr`, `BtlTaskList_Create` heap#412, `BtlMgrChr+0x28f4`).
4. **Frente A, conversão tolerante.** Os 10 casos que ainda param levam AVISO com lutador e traje (a tela vermelha é só
   dos testes, como na decisão 43). Antes de implementar, responder por que quebra, se dá para não quebrar e se quebra
   também no PC: no PC e no PS2 os bytes são lidos crus; a parada é só do 360, porque o pedaço ruim pega bytes de um
   vizinho já convertido com outra largura ou não tem fim pela estrutura (VIF). Pedido seguinte: lutar na x86 com os
   dados crus em cada caso (Latino 52/3, 81/1, 70; BR 79/0, 70, 122, 133), converter o pedaço emprestado a partir de
   uma cópia crua do vizinho e, no VIF sem fim, tomar o END adiante, provando x86 crua e PPC iguais; o aviso fica só
   para o que sobrar. A cauda do lábio crua só vale se for nula. As duas regras sem pedaço cru (textos fora de ordem,
   sentinela compartilhado) entram também na receita estrita, e provar que a USA e o BT4 normal não mudam é muito
   importante. O 02183 da BR (u16 lido onde a receita marca byte) se investiga junto da C3.
5. **Frente D, BT4 que muda de tamanho.** Corrigir a guarda em `btl_obj.c:1193` (passa o tamanho do arquivo em vez da
   capacidade). Texto aceito: "Copy the {N} files in {pasta} ({lista}) into the game folder on the console (next to
   default.xex). Nothing else is needed." O mantenedor não tem mod real de BT4.
6. **Release 1.2.0.** Vai sem o conversor global; a correção do `confere voz` vai numa release seguinte, com o
   conversor. O trabalho anterior ao conversor global (rel-1.2.0) vai para a main e vira release; a configuração da
   máquina recusa push na main pelo orquestrador, e os textos públicos passam pela leitura dele antes.
7. **Otimizações de roteiros do dwnhl.** Trazer para cá as que foram feitas em `~/Documentos/dwnhl`, investigando antes o
   que são, sem propor às cegas.

Pendentes das frentes (B2, B3, B4, C1 a C3, A1 a A4, D1) são outra tarefa, que espera o aceite do mantenedor.

## 46. Conversor global: como sai nas releases (23/11/2026)

O conversor global sai como **1.3.0-alpha**, marcada como pre-release no GitHub (nunca como "Latest"), e é publicada
antes da 1.2.0: assim quem procura a versão mais nova não pega a alpha por engano, já que a 1.2.0 fica segurada até a
alpha ficar pronta e as duas saem juntas.

## 47. Conversor global depois da junção 2 (23/11 e 24/11/2026)

1. **Gancho big-endian aceito** em `BtlScene_GetPackEntry` (o alias da conversão, `gBtlPackAlias`), sempre dentro de
   `PORT_BIG_ENDIAN` com a linha original no `#else`.
2. **Arquivos de textura de personagem com pacote de imagem incoerente passam a carregar.** No modelo, o registro passa
   ao pacote de outro registro do mesmo tamanho que fecha (o quadro de olho que a luta natural não pede vira cópia do
   quadro 1); no pacote de efeitos, o registro fica com tamanho 0 e não é enviado. Escolhido em vez do aviso porque no
   PS2 os dois casos já eram só imagem estragada, e a escrita de alfa cai em registros de golpe que o jogo não lê (o
   índice só vai de 0 a `BTL_ATK_COUNT` - 1).
3. **A técnica que lê o pedaço ruim passa por prova longa na PPC** (x86 crua contra PPC, pela imagem híbrida, com
   `BT3_HASH` e imagens), antes de se dar o caso por fechado.
4. **Os scripts de prova de luta** (`luta.sh` e `compara.py`) entram em `port/x360/tools`.
5. **Os testes de dublagem guardam ids e resultados esperados por ISO num JSON fora do repositório**, como a sonda,
   e não no código; sem o JSON o teste avisa que pulou e por quê.

## 48. Rodadas de roteiro mais rápidas (23/11/2026)

Motivo: a luta em time custava 2h26 por roteiro e 81% disso era a PPC no emulador, com o resto em série sem
necessidade. Cortes adotados: o rastreio grava em `.tmp` e renomeia no fim (um processo cortado não deixa arquivo
truncado); teto de compilações simultâneas (`BT3_JOBS`, padrão 8); o hash da memória inteira desligado na PPC, onde
nenhum comparador lê essa coluna (`HASH_MEM=1` devolve); o GS cortado depois da última imagem da lista, no mesmo quadro
do roteiro nos dois lados e dito no resumo (`GS_CORTE=0` desliga); e a x86 em paralelo com a PPC (`PIPE=1`). A prova de
equivalência é a comparação rodada a rodada (veredito, rastro, leituras, saves, imagens, quadros da luta) entre a
árvore antes e depois, que deu igual; o resumo tem de conferir que os dois lados cortaram no mesmo ponto.

## 49. Conversor global depois da junção 3 (25/11/2026)

1. **O instalador híbrido usa 8 MiB a mais de memória** (uma janela de leitura e um acumulador de escrita de 4 MiB cada)
   para ler e gravar só em múltiplos de 2048 bytes, com buffer alinhado a 128, como o DMA do console exige (a falha de
   29/10). O ganho de velocidade da conversão com buffers maiores ou leitura e escrita sobrepostas no híbrido fica de
   fora: não se propõe.
2. **O C3 fica como pendência conhecida na 1.3.0-alpha, sem entrar no verificador.** A diferença do anel de pontos do
   rastro da lâmina (`EftBlade`, a PPC uma amostra à frente da x86) já existia na 1.2.0, não muda vida, posições,
   relógio nem sorteios da luta, e só mexe no desenho do rastro. Como a causa não está provada (hipótese: o limiar
   `Vec3_Length(d) <= 1.0f` do `EftBlade_AddPoint` arredondando diferente), o verificador não a aceita como conhecida.
   Depois da alpha, uma investigação curta prova a causa; aí se escolhe entre a classe conhecida e fazer a PPC arredondar
   igual naquela função.

## 50. Sessão de console do conversor global (28/11/2026)

1. A sessão `convglobal2` passou no console: a build nova igual à 1.2.0 dentro do ruído na USA e no BT4; a Latino em
   partes por roteiro e à mão; o console converteu sozinho uma ISO modificada crua de 4,19 GB (18 minutos, saída
   byte a byte igual à do conversor de PC) e o jogo abriu com ela.
2. Mod que redesenha os ícones dos botões (o `pzs3us1/00004.bin` fora do catálogo da USA vai cru e a carga não troca a
   arte) fica com os botões do PS2. Não se corrige; as notas da release explicam.
3. A tela de progresso da conversão passa a contar a checagem da origem na porcentagem, que nunca volta, e o indicador
   gira pelo relógio (no caminho híbrido ele ficava parado e a checagem ficava em 0% por minutos). O texto "até 15
   minutos" fica, e a barra continua dividida pelos bytes. A 1.2.0 não tem o defeito (só converte a USA) e não recebe a
   correção. As notas da 1.3 avisam que a conversão de ISO modificada é mais lenta.
4. O aviso por lutador e traje para os arquivos que ainda param (proposta da junção 2) não entra: fica a caixa
   genérica de falha.
5. O aviso "Unsupported ISO detected..." continua na alpha como está: depois da conversão, com o título "Convert ISO"
   e um botão só, "Convert". Trabalho futuro, aceito como direção: o aviso antes da cópia, depois da checagem da
   origem, com OK e Cancel (Cancel volta à dashboard sem converter); ou, no mínimo, título próprio e botão OK depois
   da conversão. Texto novo espera o mantenedor.
6. O teste do caminho real do usuário sem `environment.txt` (o título achando a ISO crua sozinho) foi dispensado.

## 51. Textos da 1.3.0-alpha (29/11/2026)

1. Nenhum nome de mod, lutador, id ou autor nos textos públicos: "two modified ISOs (translation and dubbing mods)".
2. A triagem das issues não muda nesta versão: relato de ISO modificada segue fechado com `modded-setup`.
3. As mensagens da conversão no console ficam como estão. O aviso de ISO de origem acima de 4 GB fica, embora o
   FATX não deixe um arquivo desse tamanho chegar à pasta do jogo.
4. A parte da pasta `mods` do README encurtou para uma frase: os soltos não são verificados e os desconhecidos não
   são convertidos. Segue sem decisão a divergência entre `mods.md` (a pasta solta conserva a conversão na abertura) e a
   decisão 45 (mods soltos sem conversão na carga).
5. A issue #6 do GitHub (Goku criança contra Nam no modo História: na cena, o Goku derrubado desliza para a direita e
   some ao levantar, relatada na 1.1.0) não se resolve nesta versão; a investigação fica para depois das releases.
6. A decisão 46 vale como está: a alpha sai antes, como pre-release, e a 1.2.0 logo depois, como Latest.
7. Ficam fora dos problemas conhecidos o rastro da lâmina (C3, decisão 49 item 2) e os 8 MiB do instalador híbrido.
   O README abre com "THIS VERSION IS AN ALPHA" em caixa alta. A frase sobre a abertura mais lenta de uma ISO
   modificada sai, por não ter sido medida.

## 52. Ultimate do Goku Ultra Instinct e divisão por zero (01/12/2026)

A animação 0x14B do Goku 220 tem duração zero nos dados. Na transição, 0/0 retorna `0x7F7FFFFF` no PS2 e no modelo da x86 e PPC, mas produz NaN no FPU do 360; a inclinação contamina a pose e a câmera trava no laço angular. O mantenedor escolheu preservar a divisão do PS2 em `BtlAnim_GetProgress` quando a duração for zero, em vez de zerar a inclinação só no golpe, pela fidelidade ao PS2 e ao port de PC. Uma guarda independente retorna zero para ângulo não finito no 360 e registra a primeira ocorrência no diário. Validação (02/12): no Xenia, os dois trajes do save do mantenedor chegam ao fim do roteiro sem travar, com e sem o diagnóstico, e a regressão curta (duelo da USA e do BT4) passa; no console, o mantenedor soltou o ultimate contra o Gohan com a build da correção e o golpe saiu inteiro, sem nenhuma linha da guarda no diário.

## 53. As outras divisões por zero que o 360 faz diferente do PS2 (03/12/2026)

Depois da 52, a família toda foi medida e lida. Uma build x86 de teste (`headless.py --divisao`) anotou, nos 104
roteiros, cada divisão de float com divisor zero ou estouro. Os roteiros alcançaram 1057 das 1504 chamadas e deram 38
casos em 28 linhas; essas linhas e as 447 chamadas não alcançadas foram lidas. Quatro mudam o jogo no 360:
- o raio com pulso de cor de duração 0 (`EftRays_Step`), que perde a cor (visto em 4 roteiros);
- o lutador com o centro do corpo exatamente no ponto de contato com o cenário (`StgCol_PushSphere`), que fica com a
  posição NaN;
- a rajada de um tiro só nos espalhamentos 5 e 6 (`EftVolleyAim_Spread`);
- o tiro em anel de 3 (`EftRingShot_Fire`).

O mantenedor escolheu corrigir só esses quatro, com o padrão da 52. Só no 360 e só com o divisor zero, a divisão
passa pelo modelo do PS2 (`RefVu0_Div`), e também a conta seguinte quando ela estouraria no FPU do 360 (`RefVu0_Mul`,
`RefVu0_Add`). Os outros casos medidos acabam no mesmo resultado nos dois consoles. Corrigi-los custaria tempo nas
divisões mais chamadas do jogo e mais conflito com o upstream, sem ganho.

Ficaram em aberto:
- o `EftQuad_InitQuad` do BT4;
- o `EftZap_StepKeys`, se algum efeito tiver duração de chave 0;
- os divisores que vêm de dados não lidos;
- a raiz de número negativo, outra família.

Validação (03/12), no Xenia:
- Uma build de diagnóstico (fora do commit) mostrou o raio do `f7_elenco_05` caindo no caso: a divisão nativa dá NaN
  (`7fc00000`) e a cor nativa também; a corrigida dá o maior finito (`7f7fffff`) e a cor 1,0, como no PS2.
- Com a build da correção, o `f7_elenco_05` e o `f5_duelo` chegam ao fim, sem exceção no diário.
- Os outros três casos nenhum roteiro alcança: a prova deles é a leitura.
- No console (03/12), a build do `dev` (1.3.1-alpha com as quatro correções) foi jogada à mão pelo mantenedor, em luta
  em time com derrotas e especiais, sem travar e com os efeitos normais.

Os abertos, revistos no mesmo dia:
- **`EftQuad_InitQuad`: igual.** O passo de tamanho que sai da divisão só se lê enquanto `t < speedSplit`, e o
  `speedSplit` é o mesmo campo do `sizeMid` (0x220): com `sizeMid` 0 ele nunca é lido. O outro passo nunca teve
  divisor zero na medida.
- **`EftZap_StepKeys`: não acontece.** Nenhum efeito dos dados do BT3 nem do BT4 usa o EftZap. A varredura seguiu a
  estrutura do `EftEmit_LoadSet` (cabeçalho, grupos, tabela do pacote) e achou os grupos dos tipos 0 a 6, 8 a 10,
  14 a 18 e 22, nenhum do tipo 12. Ela acha um conjunto real capturado pelo gdb e um EftZap com `keyTime` 0 plantado
  numa cópia. Todo conjunto vem dos dados: nenhum chamador passa o cabeçalho pronto.
- **A raiz de número negativo: igual na tela.** É o respingo de quem entra na água (`EftWater_AddSplashFor`), 9 vezes no
  `f7_elenco_09`. No PS2 a raiz da newlib dá o maior finito, e o respingo sai com escala saturada. A x86 com o
  rasterizador mostra só o borrifo que não depende da escala; a mesma rodada com a raiz trocada por 3,0 pelo gdb mostra
  a coluna de água. No 360 a escala é NaN, e o vértice passa pelo recorte e pela projeção da VU0 emulada, que tratam o
  expoente 255 como o PS2, e pelo `EftWater_IsClipped`. A vida das partículas não depende da escala, então nada fica
  preso no estoque.
- **A libm, relida sabendo que o 360 compila a mesma newlib:** o `powf` do jogo só leva expoente 3 ou `index / 4`, o
  `tanf` não chega ao polo, os dois `acosf` sem recorte já cortam o argumento em 1. Sobram nove `asinf` de componente de
  vetor normalizado sem recorte (entre eles a inclinação do lutador, `btl_char_ctl_c.c`). Só mudam se o componente
  passar de 1, e a entrada é a mesma nos dois consoles. Em 104 roteiros, com 5,3 milhões de chamadas, isso não aconteceu.

Continuam em aberto só os divisores que vêm de dados não lidos (`Rigid_EulerAccel`, `BtlSkill_GetGuardPush` e outros).

## 54. As opções do Tag Team ficam salvas no 360 (05/12/2026)

Até aqui o 360 rodava com `BT3_SETTINGS` vazio (escolha 2 da decisão 33): o que o jogador mudava nas opções do Tag
Team valia só até fechar o jogo. O mantenedor pediu que elas fiquem salvas e que os padrões do 360 possam ser outros
que os do PC, sem mexer no catálogo do upstream (`include/battle/tag_options.h`).

- O arquivo é o de opções do port (`port/src/plat_settings.c`), em `game:\saves\bt3_settings.txt`: ao lado dos saves,
  fora do cartão, e copiado junto quando o jogador leva a pasta dos saves para outra versão. No 360 só o menu do Tag
  Team grava nele. Só entram as opções que o jogador mudou, então um padrão novo numa versão seguinte chega a quem
  nunca mexeu naquela opção.
- A gravação sai quando o menu troca de página (`TagMenu_SetPage`), não a cada toque: uma escrita no FATX por passo,
  na thread do jogo, engasgaria o menu. Desligar o console com a página de opções aberta perde o que mudou nela.
- A pasta `game:\saves` nasce na primeira gravação das opções, se o jogo ainda não tiver salvo nada; o boot não cria
  arquivo nem pasta.
- Roteiro (`BT3_ROTEIRO`) sem `BT3_SETTINGS` no ambiente roda sem arquivo, como antes: a prova não lê as opções do
  jogador nem muda as dele.

## 55. A pausa dos especiais segue a câmera no Tag Team do 360 (05/12/2026)

Com o Special Move Pause em "pausar os outros" (o padrão do mod), um especial comum para a luta de todos enquanto
carrega, mas só quem o usa vê a cena: os outros ficam com a tela parada sem saber por quê. Em "só o alvo", um golpe
final com câmera compartilhada tira a tela de todos e deixa os lutadores deles andando sem que ninguém veja. O
upstream não tem opção para isso (conferido em 05/12 no último commit dele, `2f09590`, de 16/11); o `ef016d6` (09/11)
corrigiu só o caso da transformação.

O mantenedor escolheu:
- trazer do `ef016d6` a função da pausa (`cinematic_pause`, `src/battle/tag_team.c`): transformação compartilhada
  sempre para todos, quem está se transformando nunca congela, e "ninguém" não pausa nem lance compartilhado. O resto
  desse commit (Solar Flare, controles de choque) fica para o merge do upstream;
- um quarto valor no Special Move Pause, só no 360 e padrão lá, "Follow the camera": lance que todos veem (câmera
  compartilhada) para todos; lance que não é compartilhado congela só o alvo, e a tela do alvo mostra a cena enquanto
  o golpe pede a tela inteira (flag `0xD3`), como a tela dividida do jogo original faz com os dois jogadores. As três
  escolhas de antes continuam no menu.

As câmeras continuam nos padrões do mod: golpe final e transformação compartilhados; rush, especial comum, choques e
agarrão só para quem participa. Agarrão, rush e choques já mostravam a cena aos dois envolvidos.

## 56. Tag Team do 360: luta sem limite de tempo e a seleção legível (05/12/2026)

Depois de testar a 54 e a 55 no console, o mantenedor pediu:
- **Lutas sem limite de tempo por padrão.** O tempo da Team Setup vinha da regra do jogo base (`gSaveData->rule[0]`,
  180 s). No 360 ele começa em "No limit" e a duração escolhida fica salva com as outras opções do Tag Team
  (`tag_duel_time`, decisão 54), gravada ao confirmar a página. O treino continua sem limite, sem gravar. A mudança
  mora em `port/x360/src/tag/sessao_local.c`: o 360 compila essa cópia sem rede no lugar de `src/menu/tag_session.c`
  (a primeira build mexeu no arquivo do upstream e o console seguiu com os 240 s do save do mantenedor).
- **Seleção legível.** A placa selecionada da Team Setup e do "CPU DIFFICULTY" era dourada clara, e os textos sobre
  ela, dourados ou brancos, mal se liam. No 360 a placa selecionada passa a violeta escura sob a borda dourada
  (`PS_LIT_TOP` e `PS_LIT_BOTTOM`, `include/menu/port_screen.h`); as placas não selecionadas não mudam.

Validação das decisões 54, 55 e 56 (05/12), no console, à mão pelo mantenedor, com a build de `9b9e7a66`: opções do
Tag Team salvas entre aberturas, a pausa que segue a câmera, a luta abrindo em "No limit" e mantendo a duração
escolhida, e a placa selecionada legível. Aprovadas.
