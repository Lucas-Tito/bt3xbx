# F9, etapa 4: conversão B14 Rev2 em preparação

A etapa continua sem aceite. A decisão 40 exige um executável comum a BT3 e
BT4, dados convertidos no PC e perfil próprio. As ferramentas desta nota
não publicam uma imagem incompleta nem habilitam conversão global para BT4.
A etapa 3 só começa depois do fechamento da 4.

## Receitas explícitas e censo

`bt4_censo_formatos.py DADOS SAIDA` confere os três programas por SHA256,
o perfil B14 Rev2 inglês e os nomes de todas as entradas dos quatro volumes.
Compila os conversores C89 para uma biblioteca temporária e aplica as receitas
por recurso, exigindo cobertura de todos os bytes. `recursos.tsv` registra
cada entrada; `recusados.tsv` lista tudo que ainda impede a conversão completa;
`resumo.json` conserva os denominadores. A saída deve estar vazia. Saída 1
indica pendências, sem publicar os convertidos.

Receitas novas, chamadas só por nome explícito no `conv_tool --formato`:

| Receita | Leitor e limite conservado |
|---|---|
| `bt4_personagem` | `BtlObj_BindTables`: 52 ou 252 posições; TexFile nas posições 26 e 52; quatro s8 de tipo em 0x355, lidos por `BtlParam_GetType` no MIPS 0x20E5F0 |
| `bt4_personagem_efeitos` | seis pacotes conhecidos e sétima posição obrigatoriamente vazia |
| `bt4_metadados` | rosto, parâmetros de 0x30D0 e três câmeras; trajes u8, parceiros s16; recusa variantes não reconhecidas |
| `bt4_labios` | cem falas; inícios alinhados e ordenados; delimitador final inválido não vira limite de leitura |
| `bt4_texto` | BOM UTF-16 obrigatório e conversão u16 |
| `bt4_adx` | cabeçalho ADX, assinatura CRI e tamanho de amostras validados; fluxo preservado como bytes |
| `bt4_vazio` | só bytes nulos |

As receitas de arquivo BT3 e o conversor global continuam com sua seleção
anterior. O console ainda não recebe estes recursos por um perfil de imagem
BT4. O censo também aplica receitas já existentes quando o consumidor e o
índice são conhecidos. Reconhecer um ADX não prova que um cenário que aponta
para aquele índice pode ser carregado.

Rodada de investigação de 08/11/2026, ainda antes de uma build final limpa:

| Prova | Resultado | Limite |
|---|---|---|
| Censo dos volumes | 116.678 entradas, 5.691.449.344 bytes; 1.465 sem receita e 180 recusadas | saída 1 esperada; nenhuma imagem publicada |
| Quatro modelos de 52 posições e quatro efeitos de sete | cobertura completa no piloto e negativos restaurados | sem equivalência PPC do banco |
| Quinze recursos de prova | convertidos, adulterados e restaurados | não cobre os 1.645 pendentes |
| Banco x86 externo, dados originais | 1.558 cargas de traje/variante e cenários 0..34, depois sinal 11 no cenário 35 | sonda sem dumps nem comparação PPC; 35 é excluído pelo seletor herdado |

O banco externo usado está fora do git, em
`port/build/bt4-etapas34/banco-externo`. Foi necessário gerar o `.dat` nas
duas arquiteturas e adaptar os IDs de membro, voz e cenário ao perfil.
A lista da sonda é `~/bt4-etapas34-banco-elenco.txt`; saída em
`~/bt4-etapas34-banco-elenco.log`. O banco oficial ainda precisa registrar
os quatro metadados lidos diretamente por `PortGame_Metadata`, produzir
marcas e comparar as regiões contra a PPC sobre a imagem completa.

## Correção preparatória do XDK

`664006e5` elimina `__typeof__` das expansões BE de equipamento, com os tipos
reais de cada menu, conservando as linhas originais no `#else`. O verificador
reforçado recusou os dez preparados antigos e aprovou os 359 novos.
Quatro extensões GNU foram recusadas em cópias de teste, com restauração.
Os 372 objetos x86 foram conferidos sem depuração; somente os 64 bytes do
carimbo de teste diferem. A `.text` mantém SHA1
`82c26f01a6a283ffa5496c665eeb38871f7b21eb`.
Isso não substitui a compilação no XDK pela revisão.

## Pendências antes do aceite da parte A

1. Resolver as receitas recusadas e as entradas sem receita, incluindo os
   menus e os nove metadados de posições indisponíveis. Não aceitar estes
   últimos como TexFile só porque seus parâmetros são vazios.
2. Conferir o catálogo real dos 99 índices de cenário: o 35 não é carregável,
   e 25 índices na faixa calculada de modelos contêm ADX de 2 KiB.
3. Completar as provas de largura e o banco com os metadados diretos.
4. Implementar partes FATX, índice e identificação da imagem BT4 no PC e
   no leitor comum, com os quatro negativos exigidos. Nesta base não foi
   encontrado um leitor de partes `.000/.001/.idx` já integrado ao `iso360.c`.
5. Rodar menu, combate e equipe com duas vistas pela imagem nas duas
   arquiteturas; cinco controles BT3 pelo leitor; save complementar BT4.
6. Preparar os ambientes com saves inéditos e tamanhos de envio, fechar o
   relatório, empurrar a parte A e só então iniciar a parte B.
