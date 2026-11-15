# Imagem convertida do BT4 (B14 Rev2 inglês)

A imagem é a ISO do jogador com cada entrada dos quatro volumes
`DATA/PZS4US0..3.AFS` trocada pelos bytes convertidos (mesmo tamanho), seguida
de uma cauda com os metadados que o jogo lê. O transporte em partes FATX é o
de `iso-partes.md`: a imagem lógica é dividida por `dividir_imagem.py`.

`python3 port/x360/tools/imagem_bt4.py ISO SAIDA_BASE [--diagnostico] [--teste]` gera
`SAIDA_BASE.000`, `.001` e `SAIDA_BASE.idx` (3 arquivos; FATX aguenta poucas
centenas por pasta e nomes de até 42 caracteres). **No console a imagem se chama `bt4-x360.*`** (decisão 40, 11/11/2026):
use `SAIDA_BASE` = `<pasta>/bt4-x360`, o que dá `bt4-x360.000`, `bt4-x360.001` e `bt4-x360.idx`, e o leitor
(`iso360.c`) acha a imagem sozinho por esse nome, ao lado do `default.xex` (ver `iso-partes.md`). Com outra base
o leitor só a acha pelo `BT3_ISO` (`game:\<base>.idx`); o construtor avisa no fim. Nada do jogo entra no
repositório: a ISO é a do jogador e a saída fica fora do git.

Os volumes não são AFS: são fluxos de setores. O tamanho de cada entrada, em
setores de 2048, está numa tabela u16 do `BIN/DBZ4.BIN` (a lógica de
`port/tools/extract_bt4.py`). A decisão de cada entrada é a do censo
(`bt4_censo_formatos.decidir_entrada`); a ISO é lida por um leitor ISO 9660
mínimo, sem `pycdlib`.

## Recusas

O construtor recusa, sem deixar arquivo: revisão diferente da B14 Rev2 inglesa
(SHA-256 de `SLUS_219.78`, `BIN/DBZ4.BIN` e `BIN/DBZP.BIN`; a espanhola ainda
não tem conversão), ISO truncada ou com volume menor que o das tabelas do
DBZ4, saída (`.idx`, `.000`..`.015` ou o temporário `.imagem.tmp`) já
existente. A ISO de origem nunca é escrita.

Se alguma entrada (fora as cinco liberadas, abaixo) for `recusado` ou `sem_receita`, o modo normal recusa com
saída 1 e lista as entradas. Com `--diagnostico` essas entradas ficam cruas e
o bit 0 (`parcial`) das flags é ligado. **Imagem parcial nunca vai para o
console**: o leitor do 360 tem de recusar o bit 0.

## As cinco entradas liberadas (1.2.0)

Pela decisão 40 (nota de 15/11/2026), cinco entradas que a receita base recusava passam, **também no modo normal**,
pela receita _teste e saem com estado `convertido`: `pzs4us1/01533`, `01568`, `01632`, `01667` (arenas 11 e 46,
normais e divididas) e `pzs4us2/02209` (a câmera da técnica 4 do Broly SSJ3). A lista é explícita pelo caminho
(`LIBERADAS_TESTE` em `bt4_censo_formatos.py`); como a imagem só sai para a B14 Rev2 inglesa, conferida pelo SHA-256
do SLUS e dos dois BIN, o caminho fixa o conteúdo (o código não guarda hash por entrada). Qualquer outra entrada
recusada pela base continua recusando a imagem, e uma entrada da lista cuja receita _teste não converta também.
A imagem normal fica sem a marca de teste (bit 1 desligado, sem `test_entries`) e o jogador não usa
`BT3_IMAGEM_TESTE`. Prova de host, sem ISO: `teste_liberadas_bt4.py` (três mutantes acusados).

## Modo de desenvolvimento `--teste` (bit 1)

`--teste` continua existindo, para o desenvolvimento: liga o bit 1 (valor 2, `FLAG_TESTE`) das flags e tenta, nas entradas que a receita base recusa, três
receitas de TESTE, sem prova de equivalencia com o leitor do jogo (as cinco liberadas acima são as que o mantenedor aceitou como normais):

- `bt4_cenario_teste` e `bt4_cenario_rebase_teste` (cenário `bt4_cenario`, depois `bt4_cenario_rebase`): aceitam a
  lista de partes de uma célula que cai sobre cabeçalhos de parte já convertidos, desde que cada entrada (4 bytes)
  já esteja convertida como dois u16 e as duas metades sejam iguais; não convertem de novo nem seguem as entradas;
- `bt4_personagem_efeitos_teste`: num canal de câmera cuja contagem declarada de chaves passa do fim do bloco,
  converte só as chaves completas que cabem, sem mudar a contagem declarada (e, como em toda câmera, cada palavra de
  chave uma vez, mesmo quando o array declarado de um canal invade o do vizinho: `camera_chaves`, pendência 33).

As entradas convertidas só pela receita de teste entram no rodapé como convertidas, e o json da cauda ganha, dentro
de `image`, `"test": true` e `"test_entries": [caminhos]`. As demais entradas ficam idênticas às do modo normal, e
pendência que sobrar continua recusando sem `--diagnostico`. **Imagem com a marca de teste nunca é release** (a release usa a normal, que já leva as cinco liberadas). O leitor do 360 tem
de recusar o bit 1, salvo com a chave de ambiente `BT3_IMAGEM_TESTE=1`, e nesse caso registrar no diário que a
imagem é de teste. O leitor implementa essa regra em `port/x360/src/iso_bt4.h`.

## Layout lógico

1. A ISO original, byte a byte, menos as entradas dos volumes (convertidas).
   Diretórios, SLUS, DBZ4, DBZP e filmes ficam idênticos.
2. A cauda, depois do fim da ISO (múltiplo de 2048): quatro arquivos, cada um
   alinhado a 2048 com zeros, nesta ordem: `native-disc.json`,
   `native-roster.tsv`, `native-tables0.bin`, `native-tables1.bin`.
   O json é o do `extract_bt4.py` mais
   `"image": {"version": 1, "converted": true, "partial": <bool>}` (com `--teste`, também `"test": true` e
   `"test_entries"`). O roster
   sai da entrada `pzs4us1/00450.bin` original; as tabelas, de
   `native_tables.reconstruct` com a receita `bt4-en`.
3. O rodapé: um setor de 2048 bytes, o último da imagem lógica.

## Rodapé

Little-endian. Offsets em bytes dentro do setor.

| Offset | Tipo | Significado |
|---|---|---|
| 0 | 16 bytes | `BT4X360-IMAGEM` e dois zeros |
| 16 | u32 | versão 1 |
| 20 | u32 | flags: bit 0 = parcial (diagnóstico), bit 1 = teste; os outros zero |
| 24 | u64 | tamanho da ISO original |
| 32 | u64 | tamanho lógico total (inclui o rodapé) |
| 40 | u32 | quantidade de arquivos N = 4 |
| 44 | u32 | entradas convertidas (inclui as de teste) |
| 48 | u32 | entradas cruas (copiadas sem leitor provado) |
| 52 | u32 | entradas vazias |
| 56 | u32 | pendentes (recusadas + sem receita) |
| 60 | u32 | CRC32 (zlib) do setor inteiro com este campo zerado |
| 64 + 80 * i | 32 bytes | nome ASCII, completado com zeros |
| 96 + 80 * i | u64 | deslocamento lógico do arquivo |
| 104 + 80 * i | u32 | tamanho exato (sem o alinhamento) |
| 108 + 80 * i | u32 | zero |
| 112 + 80 * i | 32 bytes | SHA-256 do conteúdo |

O resto do setor é zero.

## Conferência do leitor do 360

- o índice de partes (`iso-partes.md`) e que o tamanho lógico é múltiplo de 2048;
- o magic e o CRC do rodapé, a versão 1, as flags (bit 0 ligado = recusar, bit 1 ligado = recusar
  salvo com `BT3_IMAGEM_TESTE=1`, com registro no diário; bits desconhecidos = recusar), o tamanho da ISO e o total iguais aos do índice;
- N = 4, nomes esperados, deslocamentos encadeados a partir do tamanho da ISO
  (cada arquivo alinhado a 2048) e terminando no rodapé;
- o SHA-256 de cada arquivo da cauda, e a coerência de `image` no json com as
  flags;
- a identificação do jogo (ainda a fazer, abaixo).

O leitor `iso360.c`, com `iso_bt4.h`, confere esses campos e os hashes
reais de SLUS/DBZ4/DBZP. O perfil v1 aceita a ordem de chaves produzida por
`cauda_arquivos`, ignorando espaço JSON fora das strings; chaves extras,
repetidas ou fora dessa ordem são recusadas. Limites: json até 8191 bytes,
elenco até 256 KiB e cada tabela até 16 MiB. O rodapé exige 116.678 entradas
e nenhuma pendência. Os quatro índices são reconstruídos do DBZ4 original
LE, antes das threads. `Iso_Abrir` entrega os quatro nomes da cauda e
`pzs4us0..3` ao mesmo stdio usado pelo perfil. BT4 não abre `mods/`.

`teste_leitor_bt4.py ISO SAIDA [--ppc]` cria volumes esparsos com programas
e diretórios reais do jogador, sempre fora do git. Percorre os 116.678
índices, confere cauda, fronteira entre partes, stdio do perfil, recusas,
mutantes e restaurações. Essa prova não é um banco de carga nem combate;
seu conteúdo esparso nunca vai ao console. Na referência x86, o adaptador
`headless/iso_stdio.c` entrega bytes sem inversão: um jogo x86 não pode
consumir diretamente os números BE dos recursos convertidos. A prova de
jogo pela imagem nas duas arquiteturas continua pendente.

Ícones do Xbox: depois de converter `pzs4us1/00004.bin`, na imagem normal e na de teste, o `imagem_bt4.py`
(`trocar_icones`) troca pixels e CLUT das texturas 10 a 27 da folha da entrada 8, com a mesma `Conv_Icones360` e a
mesma arte (`icones360_arte.h`) do BT3, pela biblioteca do censo (`Conv_Icones360Padrao`, em `iso_conv.c`). A folha
(0x19a40, 0x8640 bytes, 28 texturas) é idêntica byte a byte à do BT3, e o tamanho da entrada não muda. Folha
inesperada recusa a imagem sem deixar arquivo. Prova isolada: `teste_icones360_bt4.py`.

`teste_imagem_bt4.py` roda sobre a ISO real, fora do git: recusas, imagem de
diagnóstico conferida pelo índice (regiões fora dos volumes, cada entrada
contra `decidir_entrada`, pendentes cruas, rodapé e cauda) e mutantes do
verificador.
