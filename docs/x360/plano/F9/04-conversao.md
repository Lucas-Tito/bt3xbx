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

## Coleta dirigida julgada em 08/11/2026

Evolution Z passou oficialmente nas builds limpas 2b89c716, com os dumps
preservados: memória conforme e 17/17 imagens iguais. O serviço seguinte
terminou com rc=1 porque uma das 159 cargas x86r foi recusada. Três grupos
passaram; no segundo, 39 de 40 casos passaram. Ao todo, 158 casos íntegros
registraram leituras numéricas em 159 recursos. O piloto anterior acrescenta
um cenário. Esses rastros orientam receitas; não provam conversão nem PPC.

A carga recusada foi `estagio 38`, que caiu em `SndHd_GetVagInfo` ao tratar
`pzs4us1/01461.bin`, um ADX, como banco. Não é falha de conversão do modelo
01560: a sonda estava na x86 com originais. O 38 não consta na grade do
Duelo e o seletor MIPS o recusa.

| Evidência do catálogo | Resultado e limite |
|---|---|
| `00448`, seção BPE 2, seção interna 39 | 66 posições, 65 arenas e sorteio 35; não é união de todos os modos |
| SLUS 0x127340..0x127384 | modelo normal `1523 + id`, dividido `1622 + id`, banco `1424 + id` |
| SLUS 0x25F38C e DBZP 0x3BEC3C..0x3BEC58 | seletor aceita IDs abaixo de 36 ou a partir de 39; recusa 36..38 |
| DBZP 0x3489E0..0x348A38 e 0x3BEDF8..0x3BEE18 | 35 é sorteio resolvido pela grade, não uma carga de arena |
| Banco externo atual | pede o modelo normal mesmo no caso dividido BT4; falta provar o caminho dividido real |

O denominador 99 da tarefa permanece pendente de conciliação com o catálogo
real. Não declarar arenas extras disponíveis só porque há um arquivo na faixa.
Os diagnósticos, ELF temporário do DBZP e tabela completa estão fora do git,
em `~/bt4-etapas34-*` e `port/build/bt4-etapas34/catalogo-cenarios-retomada/`.

Duas folhas antes recusadas pela cauda agora têm receita `bt4_folha_bpe`:
valida a descompressão e o TexFile, preserva fluxo e cauda e troca somente
o cabeçalho, como a receita USA. Ainda não é conteúdo pré-convertido de uma
imagem final. O banco de voz 50398 agora passa pelo início 0x30, comprovado
pelo leitor `Snd_LoadBank`; a receita USA continua recusando esse início.
Os quatro recursos passaram com marcas por byte e por bit iguais e 32
estragos recusados, sempre restaurando o positivo.

O censo foi repetido nos quatro volumes: 116.678 entradas, os mesmos
5.691.449.344 bytes e **1.642 pendentes** (1.465 sem receita, 177 recusadas).
Saída 1 preservada em `censo-fluxos-retomada`, sem publicar imagem parcial.
As builds finais 77e5fd2b e o controle BT3 localizado foram julgados:
o serviço `fluxos-77e5fd2b` terminou com rc=0. C89, quatro pares das
ferramentas PC/PPC e os negativos passaram. Evolution Z terminou com
`== tudo certo`, memória conforme e 17/17 imagens iguais. Os 372 objetos
x86 e 373 x86r, sem depuração, coincidiram com a base arquivada, salvo os
64 bytes validados do carimbo; a `.text` x86 conservou o SHA1 acima.

## Malhas, costura e lábios, retomada seguinte de 08/11/2026

A receita B14 agora usa o deslocamento da costura sem exigir contiguidade
com a última malha e admite registros desativados maiores que 0x40.
Os limites da seção, o avanço por `next` e as tabelas da costura continuam
obrigatórios. A receita USA conserva a exigência anterior. A leitura foi
conferida no MIPS do SLUS B14 em 0x1101F4..0x11020C,
0x1134A0..0x1134EC e 0x1149A0..0x114A18, sem código dos forks.

Os lábios B14 agora validam LIPS e as `count` chaves u16, preservando os
bytes que o leitor não alcança entre falas e após o último delimitador.
`BObjFace_SetMouth`, 0x24F738..0x24F780, confirma os limites usados.
As 49.198 falas presentes nos arquivos com tabela de cem posições têm
assinatura LIPS e contagem maior que zero. Nenhuma seleção USA mudou.

| Prova localizada | Resultado e limite |
|---|---|
| Trinta modelos antes recusados | larguras do cabeçalho e da costura conformes; vão e registros desativados preservados; bytes e bits iguais |
| Seis arquivos de lábios antes recusados | contagem e chaves convertidas; cauda não lida preservada; bytes e bits iguais |
| Trinta mapas x86r preservados | 3.475.685 posições conformes ao conversor; sem repetir as cargas do jogo |
| Ferramentas C89 PC/PPC | 36 recursos exatos contra a biblioteca, limite adulterado recusado e restauração nas duas |
| Verificadores | byte, marca e largura do mapa adulterados recusados; limites inválidos recusados; receita USA ainda recusa os casos B14 |
| Censo completo | 116.678 entradas, 5.691.449.344 bytes; 1.606 pendentes, rc=1; nenhuma imagem parcial |

Restam 1.465 entradas sem receita e 141 recusadas: 83 modelos, 27 efeitos,
21 cenários e dez metadados. Oito modelos inicialmente atingidos pela
correção de costura revelaram outra recusa; ela foi mantida. Não confundir
esses números com o catálogo de arenas selecionáveis, ainda pendente.
O teste é `teste_malhas_labios_b14.py`; os mapas e as saídas das ferramentas
ficam fora do git em `port/build/bt4-etapas34/malhas-piloto-pc-ppc/`.
As builds limpas 473b9e18 foram julgadas na retomada seguinte: serviço com
rc=0, 36 pares das ferramentas PC/PPC exatos, trinta mapas conformes e
negativos restaurados. C89 aprovou os 359 fontes; a PPC conferiu 1.980
estruturas sem diferenças. Os 372 objetos x86 e 373 x86r ficaram iguais à
coleta 523b540b, salvo o carimbo validado, e a `.text` manteve o SHA1 acima.
Evolution Z terminou com `== tudo certo`, memória conforme, saves iguais
e 17/17 imagens idênticas. A etapa 4 inteira, a imagem e a etapa 3 continuam
sem aceite.

## Espaços entre as tabelas da costura, retomada de 08/11/2026

Vinte e oito modelos tinham bytes não nulos entre os vértices e os
triângulos da costura ou depois deles. O MIPS do SLUS B14 em
0x11022C..0x11027C percorre `nv` vértices de 0x70; em
0x110450..0x1105B4 percorre `nt` triângulos de 0x20 e busca os vértices
pelos índices. A receita B14 preserva só o complemento dessas tabelas,
depois de conferir limites, alinhamento, ausência de sobreposição e os
três índices de cada triângulo menores que `nv`. A receita USA permanece
exigindo o enchimento anterior. Implementação a partir desses leitores,
sem código dos forks.

| Prova localizada | Resultado e limite |
|---|---|
| Recursos inteiros antes recusados | 24 conformes, números vivos de 4/8 bytes e espaços preservados |
| Outros quatro modelos | costura conforme em cópias isoladas; os recursos inteiros continuam recusados na animação |
| Verificadores de costura | 19 recusas de entrada/receita, 1.336 provas adulteradas recusadas e positivos restaurados; bytes e bits iguais |
| Mapas x86r preservados | 24 mapas, 2.692.959 posições conformes, sem repetir o jogo |
| Ferramenta C89 PC | 24 saídas exatas contra a biblioteca; índice inválido, saída e mapa adulterados recusados; restauração |
| Censo completo | 116.678 entradas, 5.691.449.344 bytes; 1.582 pendentes, rc=1 esperado |
| Builds finais e ferramenta PPC | próxima conferência, sem antecipar aceite |

O censo conserva 1.465 entradas sem receita e 117 recusadas: 59 modelos,
27 efeitos, 21 cenários e dez metadados. O teste
`teste_costura_b14.py` confere bytes e bits, contagens, limites, índices,
sobreposição e a recusa das variantes pela receita USA; também vê a
própria prova de larguras falhar com bytes e marcas adulterados.
Os diagnósticos ficam fora do git em
`port/build/bt4-etapas34/costura-investigacao/` e
`costura-piloto-pc/`. O censo é `censo-costura/`. Nenhuma imagem parcial
publicada. Banco completo, imagem, ambientes e parte B seguem pendentes.


## Roteiros e bocas de evento B14, continuação de 08/11/2026

As receitas explícitas agora cobrem os 67 roteiros GSCF e as 134 bocas de
evento presentes. Os outros recursos dessas faixas continuam classificados
como vazio ou ADX pelo censo. O interpretador Gsc_* B14 é igual ao BT3
em 0x257870..0x258D20 (5.296 bytes). Inteiro e float partilham largura
u32; valores sem operando ficam preservados. Cadeias continuam exclusivas,
limitadas pelo NUL e sem outra referência dentro delas.

O GSDT de 00525 tem quatro palavras além do tamanho declarado, ainda dentro
do GSCF; ambos os EOFC físicos são exigidos. 00537/00543/00561/00568 têm
setores nulos adicionais depois do GSCF. O leitor não usa essas caudas.
As tabelas curtas de boca (41, 94 e 200 entradas) usam o mesmo leitor de
índice; LIPS/count limita o trecho vivo, como nas vozes dos personagens.
Não se alteraram as receitas nem as faixas automáticas da USA.

| Prova leve | Resultado e limite |
|---|---|
| Roteiros | 67 recursos; bytes/marcas por região e bits idênticos; 40 recusas USA mantidas |
| Bocas | 134 recursos, incluindo nove variantes antes recusadas; 67 textos continuam conformes |
| Negativos dos roteiros | nove entradas inválidas e 72.402 provas adulteradas recusadas; restauração |
| Negativos das nove bocas | 63 recusas e 12.386 provas adulteradas; restauração |
| USA | 150 recursos com bytes e marcas exatos à biblioteca de 182d7e7b; sem executar o jogo |

Testes: teste_roteiro_b14.py, teste_falas_b14.py e teste_bocas_b14.py.
Saídas e MIPS fora do git em port/build/bt4-etapas34/falas-investigacao,
roteiros-novos-pc-ppc e falas-novas-pc-ppc. Esta conferência de receita
não prova índices dos roteiros nas tabelas curtas, combate, imagem final
nem o banco completo. Builds finais e .text ficam para o fechamento,
conforme a nota de ritmo da tarefa. As partes A e B continuam abertas.

As ferramentas C89 PC/PPC conferiram os 67 roteiros e recusaram as nove
entradas estragadas, com restauração. Nas falas, quinze amostras incluem
todas as nove bocas antes recusadas; os 54 estragos de boca foram recusados
também diretamente pelas duas ferramentas e restaurados. O censo completo
cai de 472 para **423 pendências**: 293 sem receita, 53 modelos, 27 efeitos,
40 cenários e dez metadados. Sem imagem parcial publicada.

## Poses do visor B14, 08/11/2026

O leitor SLUS 0x26BF0C..0x26BF60 carrega 0xF3C + personagem e instala
a animação sem BPE em obj+0x754. Isso identifica a faixa pzs4us2/00500..00749.
Receita explícita bt4_pose, com os limites de animação B14 existentes,
sem seleção automática de arquivos da USA alterada.

| Prova leve | Resultado e limite |
|---|---|
| Poses | 233 recursos conformes; 16 posições ADX/vazias; 00738 recusada por volume fora da seção |
| Larguras | todas as regiões vivas e preservadas; bytes/marcas por região e bits iguais |
| Negativos | cinco entradas estragadas e 84.028 provas adulteradas recusadas, com restauração |
| Ferramentas C89 PC/PPC | 233 pares exatos; cinco estragos e 00738 recusados; positivo restaurado |
| Censo completo | 116.678 entradas; 5.691.449.344 bytes; 190 pendências, saída 1 |

Restam 59 entradas sem receita, 53 modelos, 27 efeitos, 40 cenários,
dez metadados e uma pose recusados. Nenhuma imagem parcial publicada.
A receita da pose não substitui o ajuste futuro do leitor do visor: o
port atual usa um fallback da animação zero, sem a prova da pose do MIPS.
A 00738 permanece pendente; não apagar seus eventos para fazê-la passar.
Testes em teste_pose_b14.py; logs e saídas em ~/bt4-etapas34-poses-pc-ppc.log
e port/build/bt4-etapas34/poses-pc-ppc. Builds/.text e banco completo
continuam reservados ao fechamento da parte A.

## Sentinelas VIF e caudas das cadeias de boca B14, 08/11/2026

Sete modelos tinham END na segunda ou terceira palavra do mesmo rodapé
que segue os qwc quadwords do RET. O rebase do MIPS 0x114860..0x114B18
procura a sentinela por palavra, não por quadword. A receita B14 admite
esse rodapé com exatamente uma END e zeros nas demais palavras. Mantém
o qwc e os limites originais do fluxo DMA. Cinco outros modelos têm
bytes antigos depois do rodapé da boca, fora dos dois percursos; só essa
cauda fica preservada. A receita USA conserva suas exigências anteriores.

| Prova leve | Resultado e limite |
|---|---|
| Recursos inteiros | doze modelos conformes, bytes por largura e bits iguais |
| Negativos | cinco entradas estragadas, duas recusas USA e 70 provas adulteradas, com restauração |
| Ferramentas C89 PC/PPC | doze pares exatos, cinco estragos recusados, positivo restaurado |
| Rastros preservados | doze mapas x86r conformes, sem repetir as cargas |
| Censo completo | 116.678 entradas e 5.691.449.344 bytes; 178 pendências, saída 1 |

Teste em teste_vif_b14.py. Ferramentas e mapas em
port/build/bt4-etapas34/vif-pc-ppc; MIPS em falas-investigacao.
Restam 59 entradas sem receita, 41 modelos, 27 efeitos, 40 cenários,
dez metadados e uma pose recusados. Sem imagem parcial, sem banco completo
nem aceite de combate. Builds, objetos e .text finais ficam para o fechamento.

## Metadados de reserva, 08/11/2026

Os nove metadados indisponíveis não são rostos: guardam um ADX na primeira
seção, parâmetros e câmeras vazios. A receita explícita
bt4_reserva_metadados se aplica só a 00911..00914 (marcadores 161..164)
e 00981..00985 (231..235, sem traje). O perfil exclui esses nove casos.
Não se liberou a receita bt4_metadados para aceitar esse ADX como TexFile.
O índice vizinho 00962 continua recusado na câmera.

| Prova leve | Resultado e limite |
|---|---|
| Reservas | nove recursos com cabeçalho u32, ADX e cauda preservados; bytes e bits iguais |
| Negativos | quinze recusas: nove cruzamentos com metadado vivo, cinco estragos e um vivo como reserva; 36 provas adulteradas |
| Ferramentas C89 PC/PPC | nove pares exatos; tabela, ADX, amostras e metadado vivo recusados; restauração |
| Censo completo | 116.678 entradas e 5.691.449.344 bytes; 169 pendências, saída 1 |

A prova classifica a reserva do perfil, sem inventar rosto, liberar
personagem ou provar a união dos seletores MIPS. Teste em
teste_reserva_metadados_b14.py; ferramentas em
port/build/bt4-etapas34/reservas-metadados-final. Restam 59 entradas
sem receita, 41 modelos, 27 efeitos, 40 cenários, uma câmera de metadados
e uma pose recusados. Imagem completa e partes A/B continuam pendentes.

## Fim lógico e cauda dos modelos B14, 08/11/2026

BObjFile_GetEntry (SLUS 0x24FA20..0x24FA4C) usa os vizinhos da tabela,
sem consumir os setores antigos depois do último delimitador. Dez modelos
passam com a tabela inteiramente dentro do arquivo e a cauda preservada.
Converter primeiro as peças e só depois marcar a cauda impede que uma
referência indireta ali seja ignorada. Duas variantes VIF conservam MSCNT
antes da END, no mesmo rodapé; ambos são u32 alcançados pelo rebase.
Nenhum fim fora do arquivo foi aceito nem corrigido por aproximação.

| Prova leve | Resultado e limite |
|---|---|
| Recursos inteiros | dez modelos conformes; caudas preservadas e cobertura por bits |
| Negativos | seis estragos e nove recusas de modelos truncados mantidas; vinte provas adulteradas; restauração |
| Referência indireta na cauda | imagem artificial fora do limite lógico recusada, inclusive pelo C PC/PPC |
| Ferramentas e mapas | dez pares C89 PC/PPC exatos e dez mapas preservados rc=0; negativos restaurados |
| Receitas dependentes | quinze recursos gerais, 95 recusas; 44 objetos extras, duas recusas; cauda de modelo agora preservada por contrato |
| Censo completo | 116.678 entradas e 5.691.449.344 bytes; 159 pendências, saída 1 |

Teste novo teste_cauda_modelo_b14.py; ferramentas e mapas em
port/build/bt4-etapas34/caudas-modelo-pc-ppc. Nove modelos com offsets
além do arquivo continuam recusados. Restam 59 sem receita, 31 modelos,
27 efeitos, 40 cenários, uma câmera de metadados e uma pose recusados.

Uma coleta dirigida nova na x86r preservada c61ef7ad percorreu o boot,
Duelo (38) e seleção (39), mas o roteiro BT3 parou na seleção B14 sem
começar a luta, rc=2. Seus 7.327.134 registros de 104 arquivos localizam
leituras dos menus, sem provar conversão nem equivalência. Saída em
menus-dirigidos/duelo. A tentativa em modo demo foi separada em duelo-demo;
a anterior sem .dat foi separada em duelo-sem-dat. Nenhuma delas é aceite.

## Menus essenciais e fundos da História B14, 08/11/2026

Receitas próprias para 00448 (Duelo e seleção), 00453 (Opções), 00461
(Treino e seleção), incluindo o conteúdo BPE convertido e recomprimido.
O preparo B14 no PC tem teto de 16 MiB, necessário para os 16.008.304
bytes da seleção. O mapa de 9 MiB do gancho da USA e sua conversão global
continuam com o teto anterior. Não preparar essas telas no console.

| Campo B14 | Leitor e limite |
|---|---|
| 250 fichas | DBZP 0x343C1C e 0x34B1F0, imediato 165 -> 250 nos laços |
| 99 ícones de estágio | 0x343C84 e 0x34B260, imediato 38 -> 99 |
| 57 seções | nova tabela de nomes instalada por lw em 0x345060; oito textos u16 por traje, 249 tabelas |
| Células | até sete formas e 165 células; IDs/formas até 249, mesma largura u32 |
| Listas | estágios abaixo de 99; músicas cabem nas 256 posições do perfil atual |
| Flash 32 | todas as tags 2/3/4/6/7 presentes, raiz por último, um byte nulo e sem tag 0; leitores MIPS baixos idênticos à USA |
| Fundos da História | 00007..00011: 0x340E98 soma 8 ao fundo, helper 0x3BE8A4 escolhe pela saga, até 4; derrota 3 |

| Prova leve | Resultado e limite |
|---|---|
| Arquivos inteiros | oito conformes, todos os conteúdos descomprimidos iguais à receita por tela; bits e bytes |
| Novas regiões | cabeçalhos, listas, células, fichas/ícones e textos dos trajes com larguras conferidas; 1.034 provas adulteradas recusadas |
| Negativos | dezenove recusas, incluindo receita antiga que só troca o invólucro; restauração |
| Ferramentas C89 PC/PPC | oito arquivos exatos; doze estragos de seleção recusados diretamente e restaurados |
| Mapa novo da seleção | 19.456 posições iguais, zero com outra largura e zero não trocadas, sobre o rastro x86r preservado da tela 39 |
| USA | Duelo, Opções e Treino convertidos e recomprimidos byte a byte iguais à biblioteca 79411175 |
| C89 estrito | cinco fontes alterados sem avisos, -Wextra -Werror -Wdeclaration-after-statement |
| Censo completo | 116.678 entradas e 5.691.449.344 bytes; 151 pendências, saída 1 |

Teste teste_menus_selecao_b14.py. Ferramentas, saídas e mapa em
port/build/bt4-etapas34/menus-selecao-pc-ppc; MIPS em menus-investigacao.
Restam 51 sem receita, 31 modelos, 27 efeitos, 40 cenários, uma câmera
de metadados e uma pose recusados. Nenhuma imagem parcial publicada.
A tabela de 249 nomes não prova uso seguro para todos os 250 índices,
nem corrige a seleção do jogo: banco, leitor e percursos finais ainda
precisam passar. A parte B permanece sem início.

## Grafo das câmeras dos metadados, 08/11/2026

A receita bt4_metadados planeja as três câmeras antes de trocar palavras.
No 00962, a segunda câmera tem três canais cujas chaves incluem a terceira
câmera e acabam em 0x7750, depois do fim lógico 0x75D0, dentro dos 0x7800
bytes físicos. Não se corrige ponteiro nem contagem. File_LoadSyncEx aloca
sectors * 2048 e lê todos os setores, não só a extensão da tabela interna.
FixupAnim/EvalAnim, SLUS 0x23D1E8..0x23D3F0, têm os mesmos 520 bytes
nas duas revisões: usam offsets a partir da câmera sem limitar pela próxima
subentrada. As palavras compartilhadas se convertem uma vez, depois da
validação de todos os intervalos, alinhamentos e índices da pose.

A assinatura CMAn não é lida, mas a da terceira câmera também é flags de
chave da segunda, portanto essa palavra precisa ser u32. As assinaturas sem
esse alias ficam preservadas. A versão e unk1C são palavras; FixupAnim
só rebasa/zera unk1C, sem dereferenciar seu bloco, e EvalAnim não o usa.
Duas câmeras dos demais metadados têm versão 0x20202020 já na origem.

| Prova leve | Resultado e limite |
|---|---|
| Metadados vivos | 241 recursos; grafo de câmeras conferido por bytes e marcas; mapas de bits exatos |
| Negativos | quatorze entradas estragadas e 6.740 provas adulteradas recusadas, positivos restaurados |
| Ferramentas C89 PC/PPC | 241 pares exatos, negativos e restauração do 00962 nas duas |
| Comparação anterior | os 240 metadados antes aceitos têm bytes e marcas exatos à 412fa7bd |
| Censo | 116.678 entradas, 5.691.449.344 bytes, 150 pendências; saída 1 |

Teste em teste_cameras_metadados_b14.py, provas em cameras-metadados-pc-ppc
e censo-cameras-metadados. Nenhum banco nem roteiro final repetido neste
ciclo. Efeitos com uma suposta câmera sem CMAn e chaves fora do arquivo
continuam recusados; essa correção não transforma dados truncados em zeros.

## Cenários B14 com RET e 24 posições, 08/11/2026

A receita explícita bt4_cenario conserva a receita USA e aceita duas formas
B14 comprovadas pelos leitores. Quatorze arquivos têm cadeias RET cujo fim
já é o começo de outra cadeia, sem END intermediário. Vu1Pkt_CallProg4,
SLUS 0x123588..0x123600, tem os mesmos 120 bytes: emite CALL para o endereço
da cadeia. A DMA retorna no RET após qwc, sem executar o END seguinte.
BtlStage_Relocate não varre o fluxo; todo o intervalo 0x114B18..0x116B98,
8.320 bytes de relocação e desenho, é idêntico nas duas revisões. Não se
aplica aqui a procura de END do MdlTex_RebaseChain dos lutadores.

A receita exige RET e valida o fluxo como NOP, MSCNT e UNPACK V4-32,
limitado pelo qwc. Um END completo imediatamente após o fluxo também é
convertido quando presente. Não se absorve o próximo RET como rodapé.
Cinco outros arquivos têm 24 posições, a primeira em 0x70. Os leitores
usam os deslocamentos da tabela e não leem uma posição 25. BindData/File,
0x242170..0x242668, também são iguais nos 1.272 bytes. Não se acrescenta
uma posição nem se desloca o conteúdo. 01600 e 01699 continuam recusados
por dados não reconhecidos nas texturas.

| Prova leve | Resultado e limite |
|---|---|
| Novos cenários | dezenove recursos, 6.327 cadeias conferidas, bytes e bits exatos |
| Negativos | dezenove recusas pela receita USA e sete estragos nas interfaces de bytes/bits; 114 provas adulteradas recusadas |
| Ferramentas C89 PC/PPC | dezenove pares exatos, sete estragos e restauração nas duas |
| Rastros preservados | nove mapas x86r conformes; as outras dez provas são estruturais |
| Compatibilidade | 106 cenários B14 antes aceitos e 78 USA com bytes/marcas exatos à b3dc2e9a; cópias USA arredondadas a setor |
| Censo completo | 116.678 entradas, 5.691.449.344 bytes; 131 pendências, saída 1 |

Teste em teste_cenario_ret_b14.py; provas em cenario-ret-pc-ppc,
censo-cenario-ret e logs ~/bt4-etapas34-cenario-ret-*.log. Restam 51 sem
receita, 31 modelos, 27 efeitos, 21 cenários e uma pose. Não há imagem
parcial nem aceite final de jogo.

## Malha rolante sem grupos, retomada de 08/11/2026

A entrada 7 de 01560 declara zero grupos. EftMesh_Init e as quatro
rotinas de desenho (SLUS 0x1A7608..0x1A8720) são iguais ao BT3 nos
4.376 bytes. Não há percurso dos triângulos ou vértices sem grupo.
A receita B14 confere os deslocamentos do cabeçalho e conserva os
dados antigos após ele. A USA mantém o caminho anterior.

| Prova leve | Resultado |
|---|---|
| Receita e verificador novos | cabeçalho u32, complemento em bytes; oito provas de saída/marcas adulteradas recusadas; positivo restaurado |
| Negativos de entrada | quatro recusas, incluindo grupo vivo sobre o cabeçalho e deslocamentos fora; USA continua recusando a entrada 7 isolada |
| Ferramentas C89 PC/PPC | original, complemento artificial e restauração exatos; quatro negativos recusados nas duas |
| Dependentes de texturas | 16 modelos e doze cenários anteriores, mais 01560; quatorze recusas e 168 provas adulteradas, bytes e bits |
| Compatibilidade anterior | 137 B14 e 78 USA com bytes/marcas exatos à d914b995; sessenta recusas idênticas |
| C89 estrito | cenario.c com -pedantic-errors -Wextra -Werror -Wdeclaration-after-statement |
| Censo completo | 116.678 entradas, 5.691.449.344 bytes, 51 pendências; rc=1 |

Teste teste_malha_vazia_b14.py; coletas malha-vazia-pc-ppc,
malha-vazia-controle e censo-malha-vazia, com logs ~/bt4-etapas34-malha-vazia-*.log.
Nenhuma build ou prova de jogo final nesta rodada leve. Imagem completa,
leitor, banco de fechamento, ambientes e parte B continuam pendentes.

## Rastro de lâmina B14, 08/11/2026

A subentrada 10 do pacote do personagem guarda EftBladeDef, 64 bytes.
O leitor é EftBlade_FindDef (SLUS 0x19D230..0x19D258), por obj+0x58 e
BObjFile_GetEntry(10); EftBlade_Update lê base/tip em
0x19C8E4..0x19C910, o desenho conserva os leitores de cor/camada.
Receita escrita a partir do MIPS, sem código dos forks. A USA mantém
a recusa da subentrada. O consumidor atual usa a tabela estática da USA;
a conversão não antecipa o ajuste da parte B.

| Prova leve | Resultado |
|---|---|
| Recursos | quatorze rastros isolados; doze arquivos completos antes recusados; 02149 e 02157 conservam os erros anteriores |
| Larguras e bits | três Vec4, camada/personagem u32 e oito bytes preservados; bytes e bits exatos |
| Negativos | quatro entradas estragadas, recusa USA isolada, dois arquivos ainda inválidos; 140 provas adulteradas; restauração |
| PC/PPC | quatro grupos nas quatro vagas; quatorze isolados, doze arquivos e restauração exatos; sete recusas também nas ferramentas |
| Compatibilidade | 214 efeitos B14 e 161 USA com bytes/marcas exatos à 9fa51161; quinze recusas idênticas |
| C89 estrito | personagem.c sem avisos com -pedantic-errors -Wextra -Werror -Wdeclaration-after-statement |
| Censo completo | 116.678 entradas, 5.691.449.344 bytes, 39 pendências; rc=1 |

Teste teste_rastro_b14.py; coletas rastro-pc-ppc, rastro-controle e
censo-rastro. Logs ~/bt4-etapas34-rastro-*.log. Continuam quinze efeitos,
quinze modelos, oito cenários e uma pose recusados. A imagem, o leitor,
as builds finais, o banco e a parte B continuam sem aceite.

## Caudas e reserva dos efeitos B14, 08/11/2026

A receita B14 respeita os fins lógicos das tabelas dos pacotes de
técnica e dos conjuntos, converte as peças e só então preserva o
complemento. Também conserva bytes após as structs de tamanho fixo
e fora das camadas/chaves V000. O 02051 tem dezesseis zeros na
sétima posição, sem leitor no BindTables. Nada é corrigido na origem;
a receita USA conserva seus bytes e suas exigências. Leitores e
intervalos MIPS estão registrados no guia, com igualdade byte a byte.

| Prova leve | Resultado |
|---|---|
| Arquivos inteiros | dez antes recusados, conferidos por região: tabela, parâmetros de efeito, sprite e reserva |
| Verificadores | nove entradas estragadas e 98 provas de bytes/marcas adulteradas recusadas; restauração |
| Ferramentas PC/PPC | dez positivos e nove negativos/restaurações exatos, quatro grupos pelas vagas |
| Compatibilidade anterior | 226 efeitos B14 e 161 USA com bytes/marcas exatos à b9adb1a6; cinco recusas mantidas |
| Rastros dependentes | quatorze isolados, treze arquivos inteiros, seis recusas e 140 provas adulteradas |
| Teste geral restaurado | quinze recursos e 94 recusas; expectativa antiga da cauda de metadados corrigida após falhar |
| C89 estrito | personagem.c com -pedantic-errors -Wextra -Werror -Wdeclaration-after-statement |
| Censo | 116.678 entradas, 5.691.449.344 bytes, 29 pendências; rc=1 |

O 02157 agora para antes, na struct de efeito menor que o leitor;
o 02204 chega à tabela das câmeras ainda fora da subentrada. Os três
outros efeitos continuam nos mesmos erros anteriores. Coletas
caudas-efeitos-pc-ppc, caudas-efeitos-controle e censo-caudas-efeitos,
logs ~/bt4-etapas34-caudas-efeitos-*.log. A parte A continua aberta:
quinze modelos, oito cenários, cinco efeitos e uma pose recusados,
sem imagem parcial, builds finais ou começo da parte B.

## Câmera 02204 na cauda física, 08/11/2026

A tabela da câmera alcança 0x91FE0, além do fim lógico 0x91460 do
pacote pessoal, ainda no bloco carregado. Os leitores de pacote e
FixupAnim/EvalAnim usam suas próprias bases; a receita valida a
extensão física e impede conteúdo posterior sobreposto. Os ponteiros
e tamanhos originais não são reescritos.

| Prova leve | Resultado |
|---|---|
| Câmera completa | palavras do cabeçalho, pose, canais e chaves conferidas até o fim físico; bytes e bits |
| Negativos | cinco entradas inválidas e doze provas de bytes/marcas adulteradas recusadas; positivos restaurados |
| PC/PPC | recurso inteiro e cinco restaurações exatos; cinco estragos recusados nas duas |
| Compatibilidade | 236 efeitos B14 e 161 USA com bytes/marcas exatos à 32447a36; quatro recusas idênticas |
| Censo completo | 116.678 entradas, 5.691.449.344 bytes, 28 pendências; rc=1 |

Teste teste_cauda_efeitos_b14.py --somente 2204; coletas
camera-efeitos-pc-ppc, camera-efeitos-controle e censo-camera-efeitos,
logs ~/bt4-etapas34-camera-efeitos-*.log. O piloto não agrupado também
recusou 5.878 adulterações; a versão final usa regiões adjacentes unidas.
C89 estrito sem avisos. Quinze modelos, oito cenários, quatro efeitos e
uma pose continuam recusados; nenhuma imagem parcial ou parte B.

## Cabeçalho DMA contado como textura B14, 08/11/2026

Seis modelos contam o primeiro cabeçalho DMA como último registro.
Os leitores de rebase e envio consultam os offsets zero; os materiais
e o rosto não usam o registro. A receita confere essas condições e
converte os registros reais e o pacote DMA, mantendo a contagem original.
Também cobre a entrada 26 de 02762/02763. Receita pelo MIPS, sem corrigir
a origem nem alterar o caminho USA. Leitores registrados no guia.

| Prova leve | Resultado |
|---|---|
| Seis arquivos inteiros | 02314, 02762..02765 e 03176, incluindo TexFile alternativo; bytes e bits |
| Negativos | seis entradas inválidas e 36 provas de bytes/marcas adulteradas recusadas, positivos restaurados |
| PC/PPC | seis arquivos e seis restaurações exatos; seis estragos recusados nas duas, quatro grupos pelas vagas |
| Mapas preservados | seis mapas x86r conformes, sem largura diferente ou leitura não trocada; nenhuma nova carga do jogo |
| Compatibilidade | 1.579 modelos/objetos B14 e 1.288 modelos USA com bytes/marcas exatos à 5b11293b; nove recusas idênticas |
| C89 estrito | personagem.c sem avisos com -pedantic-errors -Wextra -Werror -Wdeclaration-after-statement |
| Censo | 116.678 entradas, 5.691.449.344 bytes, 22 pendências; rc=1 |

Teste teste_textura_dma_b14.py, coletas textura-dma-pc-ppc,
textura-dma-controle e censo-textura-dma, logs
~/bt4-etapas34-textura-dma-*.log. Restam nove modelos com fim além
do arquivo, oito cenários, quatro efeitos e uma pose. O censo não
substitui a prova de consumidores: 02828 e 03684 ainda precisam da
conferência da entrada 52 com BOM e a 26 presente, já apontada no
relatório anterior. Nenhuma imagem parcial ou aceite da parte A/B.

## Nove modelos com animação final nula e offsets virtuais, 08/11/2026

A tabela original aponta textos antigos além do arquivo, mas o último
conteúdo físico é uma animação inteiramente nula, com o cabeçalho de
0x94 presente. Os leitores não seguem eventos/trilhas ausentes. A 26
está vazia e não há câmera nem outra animação não vazia fora do arquivo;
nomes/falas são lidos dos metadados no B14. A receita exige toda essa
forma, mantém os offsets e não preenche bytes faltantes. Qualquer dado
vivo no trecho final ou referência externa continua recusado.

| Prova leve | Resultado |
|---|---|
| Nove arquivos inteiros | 02880..02883, 03549..03551, 03607 e 03789; tabela original u32; cabeçalho nulo com larguras 1/2; bytes e bits |
| Dados físicos | bytes/marcas idênticos ao percurso regular sobre uma cópia com offsets finais limitados; original intacto |
| Negativos | sete entradas estragadas e 108 provas de saída/marcas adulteradas recusadas; positivos restaurados |
| PC/PPC | nove positivos e sete restaurações exatos; sete estragos recusados nas duas, quatro grupos pelas vagas |
| Rastros preservados | nove mapas x86r conformes, sem repetir o jogo |
| Compatibilidade | 1.585 modelos/objetos B14 e 1.288 USA com bytes/marcas exatos à 1ba07521 |
| Caudas anteriores | dez modelos, seis recusas genuínas e vinte provas adulteradas restauradas |
| C89 estrito | personagem.c sem avisos com -pedantic-errors -Wextra -Werror -Wdeclaration-after-statement |
| Censo completo | 116.678 entradas, 5.691.449.344 bytes, treze pendências; rc=1 |

Teste teste_modelo_sem_cauda_b14.py; coletas modelo-sem-cauda-pc-ppc,
modelo-sem-cauda-controle e censo-modelo-sem-cauda; logs
~/bt4-etapas34-modelo-sem-cauda-*.log. Não houve reparo dos dados, pergunta
respondida por essa prova conservadora. Restam oito cenários, quatro
efeitos e uma pose; os consumidores de 02828/03684 ainda precisam de
conferência específica. Builds finais, imagem, leitor, banco e parte B
continuam sem aceite.

## Olhos ausentes em 02828 e 03684, 08/11/2026

Os dois arquivos têm a 26 presente e BOM na 52, mas não têm olhos na
13. CreateFace condiciona o bit EYES à 13; a inicialização que alcança
o salto B14 para a 52 e o piscar dependem desse bit. GetFaceTexture não
segue a tabela com quadro de olho zero. A 52 desses casos é conservada
em bytes. Com a 13 presente, uma 52 com BOM é recusada como TexFile
inválido. A pista pendente anterior fica resolvida por essa condição,
sem inventar olhos ou remover dados.

| Prova leve | Resultado |
|---|---|
| Dois modelos inteiros | BOM da 52 em bytes, largura 1; bytes e bits iguais |
| Negativos | dois casos com olhos presentes e BOM recusados, quatro provas de saída/marcas adulteradas; restauração |
| PC/PPC | dois originais/restaurações exatos e dois estragos recusados nas duas |
| Mapas | 02828 preservado; 03684 novo, 111.432 leituras; ambos conformes |
| Compatibilidade | 1.594 modelos/objetos B14 iguais fora da 52 dos dois casos; 1.288 USA exatos; nenhum aceite novo |
| Dependentes | trinta modelos e seis lábios, 36 recusas, bytes e bits restaurados |

Teste teste_olhos_ausentes_b14.py; coletas olhos-ausentes-pc-ppc-final,
olhos-ausentes-rastreio/grupo1, olhos-ausentes-mapas e
olhos-ausentes-controle. O piloto falhou por mapa ausente; o final exige
os dois e passou. Não houve build nova do jogo, reparo dos dados ou
prova final de combate. Permanecem as treze recusas: oito cenários,
quatro efeitos e uma pose.


## Trilhas constantes e volumes efetivamente lidos, retomada de 08/11/2026

SampleRot B14 não consulta quadros com count == 1. UpdateEvents só segue
o shape do último HIT_BEGIN quando um HIT_END equilibra as contagens.
A receita bt4_pose respeita esses percursos e a ponte Port_ConvertAnim
seleciona essa receita pelo perfil. A receita USA continua anterior.
Implementação pelos leitores MIPS 0x24BFCC..0x24BFF4 e
0x24CD28..0x24CE18, sem código dos forks.

| Prova localizada | Resultado |
|---|---|
| Dez animações BPE e três sintéticos | treze pares PC/PPC exatos; 322 trilhas constantes; bytes e bits |
| Ponte real Port_ConvertAnim | originais e sete restaurações exatos PC/PPC; sete estragos recusados; perfil USA preservado |
| Verificadores | sete entradas inválidas e 182 provas adulteradas recusadas, com restauração |
| Compatibilidade dos bancos | 85.605 B14 antes aceitos preservados fora dos campos não lidos; oito novos aceites; quarenta recusas mantidas; 85.653 resultados USA idênticos |
| Dependentes | seis modelos, dezoito recusas e 2.320 provas adulteradas; 233 poses, seis recusas e 84.028 provas adulteradas |
| Censo | 116.678 entradas e 5.691.449.344 bytes; treze pendências, saída 1 |

Saídas: animacao-efetiva-final/grupo0..3, anima-auditoria e
censo-animacao-retomada em port/build/bt4-etapas34. A auditoria não é
aceite do jogo: após o filtro atual, 85.652 conteúdos passam, mas
01828/353 ainda tem sobreposição viva. Sem o filtro, quarenta conteúdos
continuam recusados. A pose 00738 agora expõe a trilha sobre o evento,
não um volume vivo fora do arquivo. Nenhum offset ou evento foi alterado
para fazê-la passar. As outras doze recusas e os critérios finais da
parte A permanecem; a parte B não começou. Builds finais, objetos e
.text ficam para o fechamento, conforme o ritmo autorizado da tarefa.


## Transporte FATX preparado, sem imagem B14 parcial

O leitor comum agora aceita uma imagem lógica em BASE.000/.001/... e
BASE.idx, com até dezesseis partes de no máximo 4 GiB menos um setor.
A ferramenta de PC dividir_imagem.py publica o índice por último, recusa
saída existente e não altera a origem. Formato e comandos em
[iso-partes](../../formatos/iso-partes.md).

| Prova sintética localizada | Resultado |
|---|---|
| iso360.c real em PC/PPC | busca explícita e automática; AFS; fronteira e limites pelas duas vias |
| Tamanhos | imagem lógica acima de 4 GiB e offsets físicos acima de 2 GiB |
| Recusas | dezoito casos por arquitetura; partes ausentes, truncamento, índice, limites e divisor; restaurações |
| Verificador | dois leitores mutantes compilados e recusados em execução por arquitetura |
| Compatibilidade | teste_iso_avisos.py completo e teste_som360.sh, com seus dezoito mutantes de som/fluxo/travas, aprovados no PC |

Não se produziu imagem do jogo. A identificação USA e a exigência da marca
continuam no caminho da imagem lógica. Falta identificar B14, fornecer os
metadados do perfil pela imagem, integrar o caminho às builds sem janela
e preparar os quatro volumes depois de resolver as treze recusas.
O transporte sozinho não fecha os itens 2 e 3 nem autoriza combate PPC
com conversão parcial. A compilação XDK continua pela revisão.


## Tabela de técnica compartilhada com modelo, 08/11/2026

02156 converte sem reparar a palavra que é fim do pai e palavra 0 do
modelo. Os leitores MIPS 0x12CD58 e 0x24FA20 permitem essa disposição;
a tabela de 252 posições e as peças são validadas numa cópia privada.
O arquivo publicado conserva o fim original, convertido uma vez.

| Prova localizada | Resultado |
|---|---|
| Recurso inteiro e controle com tabelas separadas | bytes/marcas projetados exatos; bits iguais; PC/PPC |
| Negativos | sete entradas, recusa USA e quatorze provas adulteradas; restaurações |
| Compatibilidade | 237 efeitos B14 e 161 USA com bytes/marcas exatos; três recusas B14 mantidas |
| C89 | personagem.c com pedantic-errors, Wall/Wextra/Werror e Wdeclaration-after-statement |
| Censo completo | 116.678 entradas, 5.691.449.344 bytes, doze pendências; saída 1 |

Evidências em tabela-modelo-pc-ppc-final, tabela-modelo-controle e
censo-tabela-modelo, sob port/build/bt4-etapas34; logs homônimos em ~/.
A primeira sonda da ferramenta recebeu a cauda de setor e foi recusada;
a final faz o mesmo corte lógico do censo, com comparação após recolocá-la.
Não houve build do jogo ou imagem B14 parcial.

Correção dos rótulos de arenas: File_Request3 usa ID e o AFS usa ID-1.
As oito recusas de cenário são 11, 23, 46 e 58, versões normal/dividida.
Todos continuam oferecidos pelo Duelo. Sondas novas x86r c61ef7ad sobre
originais e saves inéditos chegaram à luta nas quatro arenas e saíram
normalmente; não provam PPC, renderização ou receita. Em 11/46, o GDB
observou a lista da célula sobrescrever o cabeçalho da parte: 0x00010001
vira o ponteiro 0x03467A04. Em 23/58, o reparo nativo já existente muda
três offsets de colisão e a conversão passa na cópia reparada; nenhuma
nova regra de reparo foi integrada por essa observação.

O roteiro de Duelo BT3 parava na cor do segundo lutador: os personagens
iniciais B14 têm a seleção adicional de formas. A sonda que confirma
cada etapa com X chegou à luta com save novo, ainda nos originais x86.
Está em ~/bt4-etapas34-roteiros-piloto/duelo-bt4.txt. A parte A, o
leitor B14 e a parte B seguem abertos, com o transporte FATX já preparado.


## Câmera dos efeitos limitada pelo contexto, 08/11/2026

O censo agora usa os tipos das três técnicas nos metadados validados
para a receita explícita bt4_efeitos_camera2, só quando a receita comum
recusa e apenas o slot 3 tem tipo 2/9. Em 02033, os outros dois slots têm
tipo 0; a terceira posição da tabela fica dentro das chaves da câmera
viva, mas não tem consumidor. Os offsets originais são mantidos.

| Prova localizada | Resultado |
|---|---|
| Recurso completo | grafo vivo com bytes/marcas e bits iguais, PC/PPC |
| Negativos | sete estragos da câmera, dois contextos de metadados e duas receitas sem o contrato recusados; restaurações |
| Verificador | seis provas adulteradas na rodada PC/PPC; 4.822 no piloto, todas recusadas |
| Metadados dependentes | 241 grafos, quatorze recusas e 6.740 provas adulteradas conformes |
| Compatibilidade | receita comum: 238 efeitos B14 e 161 USA com bytes/marcas exatos; três recusas B14 conservadas |
| MIPS | BuildParam, ambos os inicializadores, GetCharPackEntry e a tabela de classes iguais à USA, 2.728 bytes ao todo |
| Censo | 116.678 entradas, 5.691.449.344 bytes; onze pendências, saída 1 |

Evidências: cameras-contexto-pc-ppc-final, cameras-contexto-controle e
censo-cameras-contexto, sob port/build/bt4-etapas34; logs e a conferência
MIPS em ~/bt4-etapas34-cameras-contexto-*. Não houve jogo PPC sobre dados
crus, imagem parcial ou build final. Restam oito cenários, 00738 e os
efeitos 02157/02209. A parte A e toda a parte B continuam sem aceite.


## Rebase da colisão antecipado do port nativo, 08/11/2026

A receita bt4_cenario_rebase aplica no PC o caso de três offsets que
Port_TagStageRepair já faz na build atual. Não é uma nova regra do MIPS
nem substituição de arena. O parser nativo foi mantido e fica idempotente
sobre os dados prontos. Crédito do comportamento: Tag Team nativo
integrado, port/src/gs/stage_scale.cpp, AGPL-3.0.

| Prova localizada | Resultado |
|---|---|
| Quatro cenários antes recusados | 01545/01580/01644/01679 exatos contra a conversão do reparo real PC; três offsets por recurso |
| Ferramentas C89 e parser nativo C++03 | quatro grupos independentes pelo ~/vez.sh; PC/PPC exatos, reparo posterior sem mudanças |
| Negativos | oito estragos de geometria, limites e cabeçalho curto; seis provas de saída/marcas adulteradas; restaurações |
| Bits e C89 | cobertura inteira igual; cenario.c com pedantic-errors, Wall/Wextra/Werror e declaração após comando proibida |
| Compatibilidade | 138 cenários B14 e 78 USA com bytes/marcas exatos; oito recusas da receita normal preservadas |
| Censo completo | 116.678 entradas e 5.691.449.344 bytes; sete pendências, saída 1 |

Evidências: cenario-rebase-pc-ppc/grupo0-curto e grupos1..3,
cenario-rebase-controle e censo-cenario-rebase em port/build/bt4-etapas34;
logs correspondentes em ~/. Sem imagem parcial ou banco final. Restam
01533/01568/01632/01667 (cenários 11/46), pose 00738 e efeitos
02157/02209. O transporte FATX está preparado, mas a identificação e o
leitor B14, os metadados pela imagem, os ambientes e as provas oficiais
continuam pendentes. A parte B não começou.

## Palavra de habilidade compartilhada, 08/11/2026

02157 converte pela receita bt4_efeitos_habilidade2_vazia. A primeira
habilidade empresta scroll[2] do cabeçalho zero da segunda, cuja classe
-1 não lê o pacote. O censo valida os metadados completos e os cinco
tipos antes de usar o contrato contextual. Offsets e tamanhos originais
são conservados; o complemento sem consumidor permanece em bytes.

| Prova localizada | Resultado |
|---|---|
| Recurso e controle com pacotes separados | PC/PPC, bytes/marcas exatos e bits iguais |
| Negativos | seis entradas, contexto habilitando a habilidade e duas receitas sem contexto recusados; restaurações |
| Verificador | seis provas adulteradas recusadas |
| Dependências alteradas | tabela compartilhada: oito recusas e quatorze provas; câmeras: doze recusas e seis provas; PC/PPC conformes |
| Compatibilidade | 238 efeitos B14 e 161 USA exatos; três recusas normais mantidas |
| C89 | personagem.c com pedantic-errors, Wall/Wextra/Werror e declarações após comandos proibidas |
| Censo | 116.678 entradas, 5.691.449.344 bytes; seis pendências, saída 1 |

Evidências em habilidade-vazia-pc-ppc, habilidade-vazia-controle e
censo-habilidade-vazia sob port/build/bt4-etapas34, logs em ~/.
Restam quatro versões dos cenários 11/46, pose 00738 e efeitos 02209.
A imagem completa e a parte A continuam sem aceite; parte B não iniciada.

## Pose com duas vistas preservadas, 08/11/2026

bt4_pose_vistas separa a trilha 0 da pose 00738 na cauda nula do mesmo
recurso. Não apaga evento nem trilha: mantém todos os valores lidos e
4.096 bytes, alterando só a posição da cópia e seu offset. A receita
normal continua recusando o original; o censo tenta a explícita após ela.

| Prova localizada | Resultado |
|---|---|
| Controle separado | receita normal e partição independente exatas em bytes/marcas; mapa de bits igual |
| Leitores reais | 21.230 amostras PC/PPC, eventos e cursores iguais; passos de meio quadro nos dois sentidos |
| Negativos | sete casos de evento, offsets, tamanhos, volume, cauda e ausência de espaço recusados nas duas ferramentas; restaurações |
| Verificadores | onze provas adulteradas recusadas, incluindo chave passada ao amostrador real |
| C89 | personagem.c com pedantic-errors, Wall/Wextra/Werror e declarações após comandos proibidas |
| Censo | 116.678 entradas e 5.691.449.344 bytes; cinco pendências, saída 1 |

Evidências em pose-vistas-pc-ppc e censo-pose-vistas sob
port/build/bt4-etapas34; logs ~/bt4-etapas34-pose-vistas-final.log e
~/bt4-etapas34-censo-pose-vistas.log. Não é prova de menu, banco completo
ou imagem. Restam os quatro cenários 11/46 e o efeito 02209. A auditoria
das animações ainda recusa o volume sobre evento de 01896, entrada 261,
após o filtro atual; é pendência adicional ao censo dos arquivos externos.

## Volume de animação preparado dentro do BPE, 08/11/2026

bt4_personagem_anim substitui a receita genérica apenas nos bancos B14.
Examina a expansão e separa o volume de 01896/261 do último evento,
recomprimindo no PC. O fluxo continua LE e cabe na entrada original;
tamanhos externos, offsets e o caminho USA permanecem como antes.

| Prova localizada | Resultado |
|---|---|
| Banco inteiro e segundo codificador literal | PC/PPC exatos; 3.113 para 3.105 bytes no fluxo real, sem mover entradas |
| Bytes/marcas/bits | exatos; todos os outros bytes fora da entrada preservados |
| Amostradores e UpdateEvents reais | 9.180 amostras e 85 passos de eventos PC/PPC, cursores e volumes iguais |
| Negativos | seis entradas recusadas nas ferramentas PC/PPC; restaurações |
| Verificadores | sete provas adulteradas recusadas, três delas em componentes do volume realmente amostrado |
| Dependência | pose com duas vistas repetida PC/PPC: 21.230 amostras, sete recusas e onze provas adulteradas |
| Corpus PC repartido | 241 bancos, 85.653 BPE; só 01896/261 muda; nenhuma recusa após o filtro nativo |
| C89 | personagem.c e menus_iso.c estritos com avisos como erros |
| Censo externo | 116.678 entradas, 5.691.449.344 bytes; cinco pendências, saída 1 |

Evidências em volume-evento-pc-ppc, bancos-animacao-controle e
censo-volume-evento sob port/build/bt4-etapas34; logs correspondentes em
~/. A partição PC por bancos foi 61/61/60/59 e 21.585/21.679/21.366/21.023
animações. Falta a prova funcional do corpus inteiro PC/PPC, além do
banco oficial completo, imagem e demais critérios da parte A. A recusa
01896/261 da auditoria anterior foi resolvida; as cinco externas não.

## Auditoria funcional do corpus de animações em preparação, 08/11/2026

Ferramenta auditar_amostras_b14.py e leitores isolados em headless/.
O piloto final 01750 passou PC/PPC: 361 animações, 3.170.274 amostras,
29.179 passos de eventos, nenhum componente não finito; seis estragos
recusados pelo novo comparador e restaurados. Fontes, executáveis,
hashes e resumo em amostras-corpus-piloto-final, log homônimo em ~/.
A rodada completa será repartida em quatro grupos por ~/vez.sh e terá
cerca de 731 milhões de amostras. Ainda sem aceite do corpus completo.
Não foram repetidas builds do jogo nem a conferência final da parte A.

## Leitor da imagem B14, 09/11/2026

`iso360.c` inclui `iso_bt4.h`: confere o rodapé v1, CRC32, total lógico,
ISO original de 5.914.853.376 bytes, contagens, flags, nomes/intervalos e
SHA-256 da cauda. O perfil é o JSON canônico do construtor, sem aceitar
chaves extras ou repetidas; os três programas reais também precisam ter
os hashes da revisão inglesa. O rótulo ISO é o mesmo da USA, portanto
BOOT2 e identidade dos programas distinguem os jogos. A marca USA continua
sendo conferida pelo caminho anterior.

A imagem parcial é sempre recusada. A imagem de teste exige exatamente
BT3_IMAGEM_TESTE=1 e deixa aviso no diário. Nenhuma guarda dos cinco recursos
pendentes foi aplicada. Seus contratos de conversão continuam dependendo
da decisão indicada no fim da tarefa de 09/11.

As tabelas u16 do DBZ4 original dão as posições das 116.678 entradas dos
quatro volumes, conferidas contra as extensões ISO antes das threads.
A cauda fica acessível por Iso_Abrir e pelo stdio do console, inclusive os
metadados que PortGame_Metadata lê diretamente. Os cabeçalhos do perfil
BE são interpretados na ordem já convertida; o leitor LE das expansões
de animação foi preservado. O ramo x86 original de plat_game.c continua
nas linhas originais dos #else.

O adaptador de teste `headless/iso_stdio.c` usa o leitor real e cookies de
stdio. Sem BT3_ISO, entrega as chamadas à libc. Ele permite conferir a mesma
API nas duas arquiteturas, mas não inverte os recursos BE para consumo pelo
jogo x86. A referência funcional x86 pela imagem continua pendente e não
foi substituída pelo ensaio do leitor.

| Prova localizada | Resultado | Limite |
|---|---|---|
| Leitor PC de 32 bits | 116.678 aberturas, cauda, conteúdo inventado por volume, seek/EOF e fronteira nas duas vias; 32 recusas restauradas e dois leitores mutantes acusados | volumes esparsos, sem carga do jogo |
| Leitor PPC de 32 bits | mesmos casos, tudo certo dentro de uma vaga de vez.sh | sem combate, banco ou desenho |
| stdio e perfil PC/PPC | fopen/fread/fseek/ftell/fgets/EOF, elenco, trajes, vozes, metadados e cache; referência adulterada recusada e restaurada | comum3 na ordem do host; não é imagem inteira convertida |
| Identificação USA | testes sintéticos e oito leitores mutantes, tudo certo | não substitui os cinco controles pela imagem |

Logs locais: ~/bt4-etapas34-leitor-b14-pc-9.log,
~/bt4-etapas34-leitor-b14-ppc-4.log e ~/bt4-etapas34-leitor-avisos.log.
A conferência das builds do commit e os controles do adaptador serão
registrados no relatório externo. A etapa 4 não está fechada, a etapa 3
não começou e nenhum ambiente de console recebe o ensaio esparso.

## Imagem de teste inteira e referência x86, 09/11/2026

A integração de `claude-arenas` antecipa o reparo nativo inteiro das arenas
11 e 46 no PC. A imagem `--teste` tem flags 2, cinco entradas marcadas
como teste e nenhuma pendência. Release continua recusando os cinco
recursos, e o leitor exige BT3_IMAGEM_TESTE=1 para a imagem de teste.
Não foi aplicada guarda no jogo para a lista aliasada ou a câmera 02209.

A rodada do leitor edc11136 foi julgada: C89, builds x86/x86r/PPC,
objetos antigos iguais salvo o carimbo validado, 32 recusas por arquitetura,
dois mutantes por leitor e os dezoito mutantes de som aprovados. Duelo,
opções e treino BT3 aprovaram memória, saves e 9/11/13 imagens, mas sem
imagem no adaptador. Não são os cinco controles pelo leitor pedidos para
o fechamento. SHA1 da .text x86 daquela build:
76ceb4d515479b4b15603189b27c927a5b63908b.

`referencia_imagem_bt4.py` prepara as larguras para a x86 consumir a mesma
imagem BE pelo leitor real, conservando os reparos e o BPE já preparado.
O adaptador headless confere os hashes BE/LE de cada entrada e do rodapé;
só então desfaz a ordem dos números. O console não recebe esse código nem
o mapa. A preparação conferiu as 116.678 entradas da imagem e gerou
2.078.674 trechos em 34.278.392 bytes. O ensaio localizado conferiu doze
recursos reais, perfil, trajes, vozes e metadados sem raiz extraída, e
recusou doze adulterações com os positivos restaurados.

`ensaio_jogo_imagem_bt4.py` prepara os pilotos de menu, duelo e equipe
de duas vistas sobre builds limpas e pela imagem, com saves inéditos,
comparadores existentes de rastro e imagens e teto por arquitetura.
Esses pilotos ainda precisam ser executados. Não provam memória nem o
banco completo. Imagem, mapa, logs e resumos ficam em
port/build/bt4-etapas34/referencia-piloto e ~/bt4-etapas34-referencia-*.
A etapa 4 continua sem aceite; a etapa 3 não começou.
