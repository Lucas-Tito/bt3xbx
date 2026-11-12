# Imagem lógica em partes FATX

O transporte divide uma imagem já preparada, sem identificar nem converter
o jogo. O leitor reconstrói os offsets da imagem lógica; os validadores da
ISO e da marca continuam obrigatórios. Nesta implementação ainda só há
identificação USA no iso360.c. O transporte não libera uma imagem B14.

`python3 port/x360/tools/dividir_imagem.py IMAGEM BASE` gera
`BASE.000`, `BASE.001`, ... e `BASE.idx`. O padrão por parte é
4.294.965.248 bytes (4 GiB menos um setor), abaixo do limite FATX.
`--parte BYTES` permite outro múltiplo de 2048. Há no máximo dezesseis
partes. Cada nome final precisa caber em 42 caracteres. O índice só é
publicado depois de fechar e sincronizar todas as partes. Uma saída
existente é recusada e a origem nunca é escrita.

O `BT3_ISO` recebe o caminho do `.idx`. A busca automática procura, nesta ordem, os nomes públicos
`game:\bt4-x360.idx` (a imagem do BT4: `bt4-x360.000`, `bt4-x360.001` e o índice, decisão 40),
`game:\bt3-x360.iso` (a imagem inteira do BT3) e `game:\bt3-x360.iso.idx` (partes do BT3), e só depois as demais
`.iso`. O jogador do BT4 não precisa de arquivo com "bt3" no nome. Com mais de uma imagem pública **boa** na pasta e sem
`BT3_ISO`, vale a primeira da ordem: **o BT4** (decisão do mantenedor, 12/11/2026: quem instala o BT4 por cima de uma
pasta do BT3 cai no BT4; até 11/11 valia o BT3). Uma imagem recusada não esconde a boa que vem depois: BT4 ruim e BT3
bom abre o BT3. `BT3_ISO` é explícito e nunca procura outra. Entre recusas (nenhuma imagem boa), a de uma imagem que está
na pasta vale mais que a ausência de outra: com só o `bt4-x360.idx` adulterado a recusa é "ilegível", não "sem ISO"; e a
recusa mostrada **não depende da ordem das tentativas** (a mesma de antes da troca): vale a primeira que não é ausente
em BT3, partes do BT3, BT4, e o pedido de conversão da USA original das `.iso` passa na frente. Sem nenhum dos nomes e sem outra `.iso`, a recusa é a de ISO ausente (caixa
"ISO not found"), sem queda. Os nomes de partes derivam estritamente do caminho do
índice: tira-se `.idx` e acrescenta-se `.000`, `.001`, etc. O índice não
pode redirecionar leituras para outro caminho.

Todos os inteiros do índice estão em little-endian:

| Offset | Tipo | Significado |
|---|---|---|
| 0 | 16 bytes | `BT3X360-PARTES` e três zeros |
| 16 | u32 | versão 1 |
| 20 | u32 | quantidade N, de 1 a 16 |
| 24 | u64 | tamanho lógico total |
| 32 | u32 | tamanho nominal de parte, múltiplo de 2048, até 0xFFFFF800 (o `dividir_imagem.py` usa 0xF0000000: o console trunca acima de 0xFFF00000) |
| 36 | u32 | CRC32 do índice inteiro, com este campo zerado |
| 40 + 8 * i | u32 | tamanho exato da parte i |
| 44 + 8 * i | u32 | reserva obrigatoriamente zero |

O índice tem exatamente `40 + 8*N` bytes. Todas as partes, menos a última,
têm o tamanho nominal. A última tem o restante positivo. Todas são abertas
e seus tamanhos são conferidos antes da identificação do jogo. Índice
adulterado, parte ausente, truncada ou aumentada impedem a abertura.
O CRC detecta alteração do índice; não é autenticação criptográfica da
origem nem substitui a validação da imagem lógica.

As duas vias de leitura do título têm conjuntos separados de handles e
travas. Uma leitura que cruza a fronteira é repartida internamente e
conserva o resultado da API. Falha ao abrir a segunda via fecha todos os
handles parciais dela e mantém a via comum, como na imagem inteira.
Nenhum arquivo com conversor passa a ser convertido no console por isso.

`teste_iso_partes.py` usa o iso360.c real e imagens inventadas esparsas,
sem dados do jogo. Prova busca explícita/automática, leitura de AFS,
travessia da fronteira e limites pelas duas vias, mais de 4 GiB lógicos e
offsets físicos acima de 2 GiB, dezoito recusas e dois leitores mutantes
compilados com sucesso antes da recusa em execução. Os positivos são
restaurados. `--ppc` roda a mesma prova pelo qemu-ppc, dentro de `~/vez.sh`.
Não equivale ao banco de carga do BT4, à imagem final ou ao console.
