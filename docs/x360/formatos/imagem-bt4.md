# Imagem convertida do BT4 (B14 Rev2 inglês)

A imagem é a ISO do jogador com cada entrada dos quatro volumes
`DATA/PZS4US0..3.AFS` trocada pelos bytes convertidos (mesmo tamanho), seguida
de uma cauda com os metadados que o jogo lê. O transporte em partes FATX é o
de `iso-partes.md`: a imagem lógica é dividida por `dividir_imagem.py`.

`python3 port/x360/tools/imagem_bt4.py ISO SAIDA_BASE [--diagnostico]` gera
`SAIDA_BASE.000`, `.001` e `SAIDA_BASE.idx` (3 arquivos; FATX aguenta poucas
centenas por pasta e nomes de até 42 caracteres). Nada do jogo entra no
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

Se alguma entrada for `recusado` ou `sem_receita`, o modo normal recusa com
saída 1 e lista as entradas. Com `--diagnostico` essas entradas ficam cruas e
o bit 0 (`parcial`) das flags é ligado. **Imagem parcial nunca vai para o
console**: o leitor do 360 tem de recusar o bit 0.

## Layout lógico

1. A ISO original, byte a byte, menos as entradas dos volumes (convertidas).
   Diretórios, SLUS, DBZ4, DBZP e filmes ficam idênticos.
2. A cauda, depois do fim da ISO (múltiplo de 2048): quatro arquivos, cada um
   alinhado a 2048 com zeros, nesta ordem: `native-disc.json`,
   `native-roster.tsv`, `native-tables0.bin`, `native-tables1.bin`.
   O json é o do `extract_bt4.py` mais
   `"image": {"version": 1, "converted": true, "partial": <bool>}`. O roster
   sai da entrada `pzs4us1/00450.bin` original; as tabelas, de
   `native_tables.reconstruct` com a receita `bt4-en`.
3. O rodapé: um setor de 2048 bytes, o último da imagem lógica.

## Rodapé

Little-endian. Offsets em bytes dentro do setor.

| Offset | Tipo | Significado |
|---|---|---|
| 0 | 16 bytes | `BT4X360-IMAGEM` e dois zeros |
| 16 | u32 | versão 1 |
| 20 | u32 | flags: bit 0 = parcial (diagnóstico); os outros zero |
| 24 | u64 | tamanho da ISO original |
| 32 | u64 | tamanho lógico total (inclui o rodapé) |
| 40 | u32 | quantidade de arquivos N = 4 |
| 44 | u32 | entradas convertidas |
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

## O que o leitor do 360 terá de conferir

- o índice de partes (`iso-partes.md`) e que o tamanho lógico é múltiplo de 2048;
- o magic e o CRC do rodapé, a versão 1, as flags (bit 0 ligado = recusar, bits
  desconhecidos = recusar), o tamanho da ISO e o total iguais aos do índice;
- N = 4, nomes esperados, deslocamentos encadeados a partir do tamanho da ISO
  (cada arquivo alinhado a 2048) e terminando no rodapé;
- o SHA-256 de cada arquivo da cauda, e a coerência de `image` no json com as
  flags;
- a identificação do jogo (ainda a fazer, abaixo).

Estado: **a identificação B14 ainda não existe no `iso360.c`** (só a USA do
BT3), e este leitor do rodapé também não. O transporte e este formato não
liberam a imagem para o console; essa é a tarefa de outra etapa.

`teste_imagem_bt4.py` roda sobre a ISO real, fora do git: recusas, imagem de
diagnóstico conferida pelo índice (regiões fora dos volumes, cada entrada
contra `decidir_entrada`, pendentes cruas, rodapé e cauda) e mutantes do
verificador.
