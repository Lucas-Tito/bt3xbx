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
BPE preparadas, que continuam nos bytes da imagem. Não substitui esse
conteúdo pelo original. O modo teste é determinado pelo rodapé.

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
| Cabeçalho, 64 bytes | magia de 16 bytes `BT4-REF-LE-V1` com três NUL, versão u32 1, quantidade u32 116678, SHA-256 do último setor da imagem, tamanho total u64 do mapa |
| Índice, 80 bytes por entrada | offset u64 dos trechos, tamanho u32 da entrada, quantidade u32 de trechos, SHA-256 BE e SHA-256 LE |
| Trecho, 12 bytes | início u32, quantidade u32 de números, largura u32 2/4/8 |

O índice segue volumes 0..3 e suas entradas em ordem. Trechos não se
sobrepõem e cabem na entrada. Bytes fora deles ficam iguais. O mapa e as
referências binárias ficam fora do git e não vão ao console. Hashes
detectam erro de vínculo e de projeção, mas não provam que as larguras da
receita são as que o jogo lê. Banco, rastreio e comparação funcional
independente continuam necessários.
