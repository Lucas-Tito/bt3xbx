# Referência LE da imagem B14 nas provas sem janela

O console lê a imagem BE pronta. A x86 das provas usa o mesmo `iso360.c`,
os mesmos quatro volumes e o mesmo rodapé. Como o código original da x86
lê estruturas LE, o adaptador de teste pode desfazer a ordem dos números
antes de entregar uma entrada ao jogo. Esse adaptador só é compilado em
`port/x360/headless/iso_stdio.c`; não entra no XDK.

`referencia_imagem_bt4.py ISO IMAGEM.idx SAIDA` prepara as larguras no PC.
Exige imagem inteira v1, aplica a decisão do censo a cada entrada original,
compara todos os bytes com a imagem e grava as larguras da última receita
que produziu aqueles bytes. Preserva os reparos antecipados e as expansões
BPE preparadas, que continuam nos bytes da imagem. Fora do conjunto
`RECOMPRIME_BE` (adiante), nada é substituído pelo original. O modo teste é
determinado pelo rodapé.

`BT3_ISO_REFERENCIA=SAIDA` habilita a referência na x86. Cada abertura
confere tamanho do mapa, identidade do rodapé, tamanho e SHA-256 BE da
entrada, limites das larguras e SHA-256 LE do resultado. Sem a variável,
o adaptador entrega os bytes da imagem. A PPC entrega sempre os bytes BE.
A raiz `BT3_DATA` das provas deve estar ausente para excluir queda na pasta
extraída. Os quatro arquivos da cauda não têm projeção: já são o perfil,
o elenco em texto e as tabelas normalizadas lidas pelo port.

Formato auxiliar de teste, todos os números LE:

| Região | Campos |
|---|---|
| Cabeçalho, 64 bytes | magia de 16 bytes `BT4-REF-LE-V2` com três NUL, versão u32 2, quantidade u32 116678, SHA-256 do último setor da imagem, tamanho total u64 do mapa |
| Índice, 80 bytes por entrada | offset u64 dos trechos, tamanho u32 da entrada, quantidade u32 de trechos, SHA-256 BE e SHA-256 LE |
| Trecho, 12 bytes | início u32, quantidade u32, largura u32 1/2/4/8. Larguras 2/4/8: `quantidade` números cuja ordem é invertida. Largura 1: substituição, `quantidade` bytes originais vêm inline logo depois do trecho (fora dos 12 bytes) e são copiados sobre a entrada |

O índice segue volumes 0..3 e suas entradas em ordem. Como os trechos de
largura 1 trazem dados inline, o fim dos trechos de uma entrada não é
`offset + 12 * quantidade`: o leitor confere o tamanho do mapa a cada trecho
e a cada bloco inline. Um mapa V1 é recusado no cabeçalho; é preciso gerar o V2.
Trechos não se sobrepõem e cabem na entrada. Bytes fora deles ficam iguais. O mapa e as
referências binárias ficam fora do git e não vão ao console. Hashes
detectam erro de vínculo e de projeção, mas não provam que as larguras da
receita são as que o jogo lê. Banco, rastreio e comparação funcional
independente continuam necessários.

## Conjunto `RECOMPRIME_BE` e a substituição pelo original

A troca de bytes só desfaz a ordem de números marcados. Ela não alcança o
conteúdo BE que a receita de menu abre, converte e **recomprime** dentro do
contêiner BPE, nem o tamanho comprimido que a receita regrava (número
marcado). Sem tratar isso, a x86 descomprimia `pzs4us1/00473.bin` com
conteúdo BE e caía em `Dialog_Init` (`src/sys/dialog.c:248`), em menu e em duelo.

`RECOMPRIME_BE` é calculado na hora, das fontes: as funções de
`port/x360/conv/menus_iso.c` que chamam `menu_bt4(` ou `conteudo(` e que
estão na tabela `sFormatos` de `conv.c` (hoje 23 formatos `bt4_menu_*`, entre
eles o do desejo do Shenlong, `Conv_MenuDesejoArquivoBT4`). Se o conjunto
sair vazio ou sem `bt4_menu_boot`, o gerador falha.

Nas entradas desse conjunto (estado convertido ou teste), as corridas de
marca 0x01 e os trechos de número cuja projeção difere do original viram
trechos de largura 1 com os bytes originais da ISO. Lacunas iguais de até 12
bytes se juntam (um trecho custa 12), sempre dentro de uma corrida elegível.
O gerador **exige** que o resultado final seja idêntico ao original da ISO e
falha com o nome da entrada se não for. Fora do conjunto nada muda: reparos e
animações recomprimidas em LE continuam preservados de propósito.

O `ref.json` ao lado do mapa traz `entradas_com_substituicao`,
`trechos_substituicao`, `bytes_substituidos`,
`numeros_trocados_por_substituicao` e a lista `recomprime_be`.
O teste compara o `00473` ao original da ISO e acusa byte alterado no bloco
inline, largura 1 além do fim da entrada e mapa V1.
