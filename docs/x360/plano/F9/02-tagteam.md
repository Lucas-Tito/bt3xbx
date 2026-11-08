# F9, etapa 2: integração local do Tag Team

Etapa 2 aprovada no escopo fechado em 08/11/2026, conforme a nota da tarefa
das 01h50. Pendências BT4 transferidas para bt4-etapas34; o encerramento está
registrado no fim deste arquivo. As seções intermediárias conservam o histórico.

O merge de troca/ref/tagteam-nativo foi registrado em f13fd93f,
sobre 02a9f898 de troca/bt4-base. O histórico dos autores, LICENSE AGPL-3.0 e
LICENSE-MIT estão preservados. Créditos da referência: z3xox e colaboradores,
RexxColder pelo renderizador OpenGL e suporte a cenários e músicas externos,
e Tag Team Mod contributors pelas mudanças do fork. O README público do 360
foi preservado; a auditoria pública de licença continua a da etapa 1.

## Integração preparada

PORT_X360 e PORT_TEST_X360 selecionam as mesmas capacidades locais, sem
ativar a ABI do XDK na referência x86. Dez atores, quatro controles, sem
corpos extras do mapa online. A seleção comum de fontes exclui os módulos de
lobby, rede e voz de rede. Os pontos estão em [02-corte-online](02-corte-online.md).
A sessão local deriva do módulo AGPL original, preservado no repositório.
Os menus locais usam a fonte do disco e pacotes GS, sem ImGui ou TrueType.
O HUD nativo continua ativo; a ponte local adicional ainda exige conferência
de todos os indicadores e opções contra o HUD completo da referência.

A entrada XInput e o leitor de roteiros aceitam quatro portas. O pareamento
mantém quadrantes distintos e inclui os quatro motores na parada pela Guide.
Os roteiros f9_equipe1, f9_equipe2 e f9_equipe4 conferem vistas, atores e
controles únicos, depois exigem a ação de carga de cada jogador. São provas
de carregamento direto; não substituem a seleção pelo menu. f9_bt4_menu
percorre o boot normal do mod. Esses roteiros ainda aguardam a rodada oficial.

As builds de teste usam o esqueleto nas duas arquiteturas, com manifesto
.dat que copia os valores na partida. BT3 usa seus executáveis originais;
BT4 usa native-tables0.bin e native-tables1.bin, reconstruídos das receitas
AGPL a partir de SLUS_219.78, DBZ4.BIN e DBZP.BIN do próprio disco. O hash do
manifesto confere e um byte alterado foi recusado. A verificação geral de
cobertura de todas as regiões das receitas ainda reprova o manifesto atual;
precisa ser julgada, sem confundir o hash aprovado do BT4 inglês com suporte
a todos os perfis regionais.

O mesmo default.xex consulta native-disc.json sob BT3_DATA, com game=bt4 e
revision=b14-rev2. A etapa 4 deverá gravar esse marcador, as tabelas
normalizadas e os quatro pacotes no formato do leitor do 360. O leitor de
ISO atual continua específico do BT3. O cartão do BT3 conserva saves/card1;
o BT4 usa saves/bt4/card1 e seu arquivo complementar native-bt4-custom.bin.
Não foi criada uma segunda imagem executável.

## Provas preparatórias

A extração reconheceu B14 Rev2 inglês pelos três hashes. Temporariamente em
~/bt4-tagteam-dados: /srv/bt3/dados não permite criar a subpasta bt4 pelo usuário
codex. Nenhum dado foi colocado no git. As sondas x86 de BT3 e BT4 chegaram a
30 quadros de combate, com as tabelas do próprio jogo, sem menu nem imagem.
São sondas de árvore em integração, sem valor de aceite oficial.

C89 preparou 359 fontes; a sintaxe GCC passou e recusou declaração estragada.
O leitor de cenários C++03 produziu os mesmos hashes de buffers que o C++17
original em uma arena BT3, uma BT4 e uma cópia inválida. Isso não prova o cl.
O inventário tem 82 chamadas convertidas; a tabela nm não contém símbolos de
rede Tag Team. A cópia adulterada com TagNet_Active foi recusada.

## Levantamento para a etapa 5, sem cortes novos

Battle_DrawSplit repete StgModel_Cull, StgModel_Draw, BtlCam_ApplyView,
BtlScene_Draw e Ot_Draw por vista. A gravação VIF/GIF e os lotes da VU1 passam
pelo mesmo GS e backend D3D9. Recorte, viewport e alvo de cada vista precisam
de captura no console, inclusive a terceira vista larga e câmeras partilhadas.

BtlObj_UpdateAll calcula a pose e BtlObjPose_CalcMatrices antes das vistas,
duas vezes por atualização por causa das cadeias. Este fork já faz essa parte
fora do laço de vistas; não se deve prometer o ganho da estimativa da F8 sem
medir a nova árvore. BtlObj_UpdateVisibility e BtlObj_BuildDrawList repetem
visibilidade, projeções, listas e caixas por câmera. Matriz mundial e ossos
podem ser reaproveitados; projeção, recorte e ordenação dependem da câmera.

EftSteam_Emit usa Rand_FloatRange; eft_e.c também usa rand() nas partículas e
rajadas. StgHaze sorteia Rand_IntRange ao gerar a textura. FlashAnim_Blink e
FlashAnim_Talk sorteiam no avanço de animação. Antes de limitar qualquer
emissão ou atualização, inventariar todos os chamadores do gerador da luta e
comparar os rastros de estado. Nenhum teto de partículas, distância, modelo,
sombra ou atualização alternada foi introduzido nesta etapa.

## Pendências de aceite

A amostra de ec999e0c terminou com saída 1 antes dos roteiros: cores.py
examinava tag_online_menu.c apesar da exclusão do build. O inventário passou
a usar a seleção local comum. Os controles negativos em cópias recusaram
escrita local sem classe, guarda de rede retirada e menu online reincluído.
A correção do inventário não constitui aceite de execução do jogo.

As duas chamadas diretas de Bpe_Decode também voltaram a ser conferidas:
o verificador aceita os preâmbulos explícitos de validação BT4 e exige o
buffer e o tamanho corretos. O idle alternativo de ChrView_StepLoad ganhou
a conversão BE ausente, depois da validação do formato little-endian.
Retirada do conversor, tamanho incorreto e código intermediário arbitrário
foram recusados. A execução do visualizador BT4 ainda exige rodada própria.

Por pedido da tarefa, o bloco PORT_X360 de DiscFusion_Input foi retirado
em commit próprio. DiscFusion_UpdateHave conserva a correção 094a365b sob
PORT e já reconhece os dois discos no Init. Os objetos menu_menu_o_b.o
x86 e PPC foram recompilados antes/depois e comparados por objcopy
--strip-debug e cmp, sem diferença. O C89 preparou 359 fontes sem falhas.
Nenhum roteiro adicional foi aberto apenas para essa limpeza. O XDK e o
console devem conferir as duas placas disponíveis desde a entrada.

O pacotes64.py também foi executado antes da nova rodada: oito gravações
novas de GIF/CLAMP em StgBlur_Draw precisavam de PS2_PKT64 na PPC. A correção
preserva o original no #else e o objeto x86 sem depuração ficou idêntico.
O inventário reconhece agora as contrapartes BE de gravação somente quando
o bloco inteiro difere pelos invólucros e a ocorrência exata está envolvida.
O relógio uint64_t de Port_LoadTrace tem classe numérica por escopo.
Os controles negativos recusaram macro ausente, dupla, valor diferente,
comando extra e guarda trocada. A regressão deve repetir a checagem completa
e comparar os objetos x86 e a .text contra 93466cdd.

Rodada oficial do commit limpo, 19 roteiros BT3 e saves, comparação nominal
com a bt4-base, BT4 no menu e combate nas duas arquiteturas, quatro controles
e vistas reais, julgamento do HUD local e conversores BT4. O XDK e o console
ficam para o Lucas. Não marcar esta etapa concluída antes dessas provas.

As 178 funções do anexo estão em [03-lacunas-inventario](03-lacunas-inventario.md).
BtlSkill_Apply e BtlAct_SetFormRandom continuam iguais à v0.1.37 nos dois
forks: são lacunas prioritárias para comparar com o executável BT4.

## Julgamento da rodada d1fe3f94

Terminou em 05/11 às 20:54:37 com saída 1, antes de qualquer roteiro ou save.
As oito variantes compilaram e ligaram, os layouts PPC compararam 1.980
estruturas sem diferença e a .text x86 manteve SHA1
f5216e81d521f5f9267ccef02b73073c382457c8. A comparação integral dos objetos
parou no carimbo de x360_passos.o, que identifica o próprio commit.

A conferência posterior cobriu a lista exata dos 370 objetos: 369 idênticos
por cmp sem depuração; x360_passos.o idêntico salvo kCarimbo, inclusive o
mesmo código. headless_objetos.py valida somente os 64 bytes desse vetor e
exige igualdade de todo o restante. Cópias com instruções, carimbo, zeros
de preenchimento e lista de objetos adulterados foram recusadas. A nova
rodada deve repetir essa prova com as builds do commit limpo e executar os
critérios ainda pendentes. A saída desta rodada não aprova o jogo.


## Correções recebidas da revisão XDK da etapa 1

Incorporados os commits ee7dd252, f6287bc7 e 85cc0208 do bundle fornecido
pela tarefa, mantendo autor e mensagens: cópia dos WallPt, Port_pow no
float360.c e GsDraw esperado com 132 bytes. A conferência dirigida encontrou
também o vetor de ponteiros de wall_tri; o ramo BE agora o preenche por
atribuições, preservando a linha original no #else. A checagem de sintaxe,
provedores matemáticos e layout compartilhado fica em confere_limites_xdk.py,
com negativos e restauração em teste_limites_xdk.py. As builds de teste
precisam repetir a comparação dos objetos fora dos fontes afetados.


A falha de GsGpu_Init no 360 agora encerra o jogo pelo caminho comum de
saída, com motivo no diário e descarga antes de sair. A main desmonta as
threads e o áudio, recupera a posse do D3D e volta ao dashboard sem botão.
O ensaio nativo cobre cinco caminhos e três negativos; a desmontagem
existente passou também seus negativos. A prova das APIs reais fica no
XDK/console, sem tela de aviso ou texto pendente de aprovação.


O retângulo 4:3 ao pular a apresentação corresponde ao caminho ScrXfade,
cuja captura em tiras ainda era estreitada no ramo BE. A exclusão
sWholeFrame de 60a8a3ed agora vale nesse ramo também, preservando o PC.
O teste de vértices passou nos dois ramos e recusou a condição anterior;
a prova visual continua reservada ao console.


## Julgamento da regressão d5c36476 e próximos pilotos

O serviço regressao3 terminou em 06/11 às 13:43:45, com resultado.rc=1.
As seis sondas de equipe e o menu BT4 passaram na x86; o controle de equipe
adulterado foi recusado. Os 19 roteiros BT3 foram executados, mas o aceite
falhou: memória com tipos/tamanhos antigos, Referência sem reconhecer o
estado ampliado e comparações contra a base com diferenças de som, mixer,
História nova e Sim Dragon. As referências não foram alteradas.

A leitura espelhada de CharRef no teste foi substituída pelo tipo real.
O ensaio isolado do cartão ganhou o include de plat_game.h e o provedor
neutro BT3 explícito; na x86 passou com zero falhas. O serviço seguinte
deve refazer as builds limpas, conferir objetos fora dos fontes afetados,
executar os saves completos e repetir os pilotos corrigidos antes de
outra rodada dos 19. Os verificadores de memória ainda exigem adaptação
às capacidades do fork, sem dispensar o contexto vivo ou diferenças reais.


## Pilotos c31c996e julgados e correção da coleta de memória

Serviço encerrado em 06/11 às 14:51:49, saída 1 e cinco critérios reprovados.
Oito builds e provas estáticas passaram. A x86 comum mudou somente o teste
roteiro e o carimbo validado; .text SHA1
46a28c879d51429fafa7d6ac30eb27301aac406f. Os saves completos passaram:
save_mc, confere_save_mc e save_entre. A Referência completou o percurso e
produziu nove imagens idênticas entre x86/PPC, mas reprovou na memória.

As seis equipes BT3/BT4 na x86 passaram. Na PPC passaram as de dois e quatro
humanos do BT3; a de um humano parou na guarda do cenário 00369, ausente da
coleta de leituras de quatro humanos. As três do BT4 caíram em SpuHeap_Alloc
após o banco 00330: os volumes pzs4 ainda não têm formatos selecionados pelo
conversor BT3 e chegaram crus. Não há aceite BT4/PPC nem imagem de equipes.

A coleta passou a usar os 25 slots e a máscara do BtlPool real, retirando
registros no reset dos pools nativos. O contexto obtém os limites dos
objetos pelo DWARF das duas builds e valida a lista de blocos nativos, seus
donos e tamanhos, inclusive o cabeçalho de 64 bytes. O gerente de discos
combina a vista de recursos com a fila real ampliada. Testes recusaram tipos
ausentes ou incompatíveis, testemunhos incompletos, slots inválidos, listas
cíclicas, nós deslocados e tamanhos adulterados. O bloco SndMgr só explica
o ponteiro iopBuf no campo exato, com dono conferido; o relatório real da
memória final da Referência foi rejulgado e passou, inclusive restauração.

Nova rodada dirigida deve provar os objetos fora de memoria.c, registrar
a .text final e executar Referência e f5_duelo com imagem, som e memória,
além dos negativos sobre as memórias reais. Não repetir os 19 antes de
julgar os deltas de áudio, rnd e Sim Dragon. Continuam pendentes BT4/PPC,
seleção de equipes pelo menu, imagens e julgamento do HUD local, além dos
itens de console e dos dados compartilhados já registrados no relatório.

## Rodada aaab2b8e julgada e contexto intermediário corrigido

O serviço de memória terminou em 06/11 às 17:30:12 com saída 1. Oito builds,
objetos fora de memoria.c e do carimbo, estáticos, rede excluída e equipes
BT3 de um, dois e quatro humanos passaram nas duas arquiteturas. A .text
x86 tem SHA1 1f98052a7f822d06f32fc38eae7904438de3e099. As capacidades de 25
slots foram testemunhadas e os negativos da Referência passaram. O aceite
oficial ainda falhou na comparação completa de memória.

O f5_duelo foi cortado pelo timeout antes do retorno, com onze das treze
imagens, todas idênticas. A ausência do dump final impedia gerar marcas
para as memórias anteriores; a ferramenta agora as gera independentemente.
A coleta do GDB devolveu struct EftODiscRes, deixando de compor a fila
porque o teste comparava apenas o nome do typedef. A seleção agora usa
a tag e o dono; o teste passa pelas duas formas do tipo. ChrView e seu slot
também cresceram; o contexto usa o DWARF real e preserva todas as condições
de vida útil. Dez estragos do contexto dos buffers vazios foram recusados.
As memórias 60 e 600 da Referência e 38/39 do duelo foram rejulgadas sobre
os dumps originais e passaram. Falta repetir a conferência oficial final;
não há aceite BT4/PPC nem de menus, HUD e imagens de equipes nesta rodada.

O rejulgamento do ponto de combate localizou a regra antiga de buffers DMA
de 1 MiB. Os dois buffers do fork têm 16 MiB, com as mesmas 16 diferenças
nos campos sem leitor dos pacotes de sprite. O novo contexto identifica
os buffers pelos ponteiros, limites e pedidos vivos, pareados entre as
arquiteturas. Não concede exceção pelo tamanho apenas; não muda formas,
tetos ou larguras proibidas. O relatório real passou e as cópias com
contexto, capacidade, forma ou largura erradas foram recusadas. A rodada
oficial do commit final continua pendente.

## Primeiros formatos BT4 sondados sem executar dados crus na PPC

A extração preserva enchimento de setor. A sonda agora o valida e restaura,
com receita explícita, sem seleção automática por nome ou suporte de ISO
no 360. bt4_comum1 tipa a seção 12 como quatro u32 por personagem, conforme
BtlParam_GetFlags. bt4_som admite os inícios 0x20 e 0x40 presentes no mod.
Oito recursos passaram e 36 estragos em cópias foram recusados; os oito
recursos BT3 correspondentes mantiveram saída idêntica à ferramenta anterior.

A receita da equipe de quatro humanos converteu 17 arquivos e recusou oito:
modelos com 52 entradas e pacotes de efeitos com sete. Isso ainda não é
prova de BT4/PPC. Também faltam as leituras diretas de PortGame_Metadata,
fora da coleta de Port_FileReadAt. Não executar luta sobre a conversão
parcial. A próxima rodada deve primeiro sondar o boot BT4, com os formatos
que de fato passarem, e registrar a próxima guarda. O empacotamento e o
leitor BT4 de console continuam reservados à etapa 4.

A sonda de setores também distingue contêineres BPE inteiros das tabelas:
00961 passou como folha_bpe, com tamanho lógico 8 + packSize. O conjunto
agora tem nove recursos restaurados e 39 negativos recusados. O boot real
BT4/PPC ainda precisa ser executado com a receita dos arquivos coletados.

## Conferência 0d6a650c e correção do boot B14

Serviço encerrado em 06/11 às 21:53:42 com resultado.rc=1. Oito builds e
objetos aprovados: x86 comum idêntica salvo carimbo validado, PPC muda só
os três conversores previstos e o carimbo. .text x86 permanece
1f98052a7f822d06f32fc38eae7904438de3e099. Referência e f5_duelo passaram
oficialmente com SEMMAPA=1 IMG=1 SOM=1 GUARDA_SOM=1 TP=7200: memória igual,
9 e 13 imagens idênticas, inclusive o retorno. Os sete testes sobre memórias
reais recusaram 6109 estragos. O ponto de retorno tem zero alocações desse
teste, sem fingir cobertura negativa ali.

O único bloqueio dessa rodada foi o boot BT4/PPC, rc=139 em
Res_RelocateOffsets/Dialog_Init/BootCard_Init; a comparação de telas falhou
como consequência. A sonda convertia o invólucro BPE por --formato e não
as telas. Receitas completas explícitas agora convertem e recomprimem
00473, 00449 e 00477, sem acrescentar pzs4 à seleção automática do 360.
O menu B14 tem 34 seções, com bancos 29..34 usados por MainMenu_Init e
14/26 vazias. O cartão B14 tem dois ícones opacos menores. O ramo BE de
McFlow_SetupRequest limita o pedido à seção BT4; o original fica no #else.
A receita BT3 permanece com 28 seções e seus tamanhos originais de ícones.

Provas locais: seis conteúdos descomprimidos conformes à conversão direta,
21 estragos recusados e restauração aprovada, inclusive as receitas antigas;
nove recursos comuns/folha/bancos com 39 negativos; três menus BT3 com
saídas byte a byte idênticas; função real dos pedidos em C89 aprovada e
retirada da correção recusada. A próxima rodada precisa conferir objetos,
.text, estáticos e boot PPC do commit final, além dos saves BT3 afetados
pelo fonte. Não repetir os 19 antes de julgar os deltas contra a base.

C: abaixo dos 40 GiB exigidos, mesmo após reduzir saídas antigas no WSL.
O próximo serviço deve esperar esse mínimo antes de compilar e disputar
uma das quatro vagas de vez.sh. Continuam pendentes combate BT4/PPC,
seleção pelo menu, imagens/HUD de equipes, diferenças nominais contra a base,
complemento de save BT4 e dados compartilhados. Sem aceite da etapa inteira.

## Julgamento do boot 043a0617 e preparo reproduzível

O serviço terminou em 06/11 às 23:22:43 com resultado.rc=1. As oito builds,
objetos, .text x86 e estáticos passaram. SHA1 da .text:
1f98052a7f822d06f32fc38eae7904438de3e099. Saves BT3 aprovados por save_mc,
confere_save_mc e save_entre, este com `== tudo certo`.

O BT4 passou pela criação do cartão nas duas arquiteturas, mas parou no
desbloqueia de boot.txt:19 porque o controlador não exportava
BT3_DESBLOQUEIO=1. O rc=0 do GDB e as 26 linhas de telas iguais escondiam
uma execução incompleta. Não há aceite de menu nessa rodada.

bt4_boot.sh registra agora esse fluxo no repositório, exporta a chave,
propaga o código do inferior no GDB e exige tela 4 e fim nas duas execuções
antes de comparar as telas. Os oito negativos do aceite foram recusados
em cópias dos logs reais e o positivo restaurado passou. O GDB também foi
visto propagando saídas 0 e 2 de processos mínimos. Nenhum fonte compilado
do jogo mudou nesta correção; falta a nova execução com builds do HEAD.

## Boot bcc0005e aprovado e próxima prova com capturas

A rodada boot2 terminou em 06/11 às 23:33:16, resultado.rc=0. Oito builds
limpas e objetos sem depuração passaram: somente o carimbo validado mudou
nas duas arquiteturas. A .text x86 continua com SHA1
1f98052a7f822d06f32fc38eae7904438de3e099, cmp igual à 043a0617.
Estáticos e negativos aprovados. Os saves BT3 da 043a0617 continuam
aplicáveis pela igualdade dos fontes compilados e dos objetos.

BT4 chegou ao menu nas duas arquiteturas, com saída 0, tela 4 confirmada
no vblank2873/quadro2867 e fim no vblank2993/quadro2987. As 30 linhas de
telas são iguais. A receita explícita converteu os nove arquivos inteiros.
Isso aprova o percurso de boot sem imagem, não combate ou a etapa inteira.

bt4_boot.sh --imagens acrescenta três capturas ancoradas no título,
pergunta de criação do cartão e menu. f9_equipes_imagens.sh prepara os
recursos pela união das leituras de uma, duas e quatro vistas BT3 e exige
capturas do começo, da ação de cada humano e do combate posterior: 13 pares.
O aceite f9_equipes.py exige equipe, portas, ações e fim em ordem. Os três
logs reais passaram; 36 cópias adulteradas foram recusadas e restauradas.
O comparador de imagens existente recusou cinco cópias: imagem ausente,
PPM truncado, pixel alterado, momento ausente e duas imagens pretas iguais.
Nenhum fonte compilado do jogo mudou nesta preparação. As capturas reais
dessas sondas ainda precisam de rodada e inspeção visual do HUD e recorte.

O levantamento dos recursos recusados confirma que não basta ampliar uma
contagem: os modelos B14 têm seções 26/52 não vazias, com dados diferentes
do BT3, e o pacote de efeitos tem sétima entrada vazia nas quatro amostras.
PortGame_Metadata lê quatro arquivos próprios fora de Port_FileReadAt;
ao menos uma tabela de lábio não é monotônica no último deslocamento.
Não foi relaxado o validador nem executado combate PPC sobre esses dados.
Permanecem os deltas dos 19 contra a base, combate BT4/PPC, seleção pelo
menu, complemento de save BT4, cobertura das tabelas e dados compartilhados.

## Capturas f062a882 julgadas e fila determinística no ensaio

O serviço terminou em 07/11 às 01:20:57, resultado.rc=1. Oito builds e
comparações integrais dos objetos sem depuração passaram, variando só os
64 bytes validados do carimbo. A .text x86 conserva SHA1
1f98052a7f822d06f32fc38eae7904438de3e099. Boot BT4 completo, 30 linhas de
telas e três pares de imagens passaram. A inspeção confirma título B14,
pergunta do cartão e menu principal, sem demonstrar combate BT4.

As seis execuções de equipes BT3 saíram com 0 e passaram portas, atores,
ações e fim. Os 13 pares de pixels são idênticos, mas telas e momentos
reprovaram. A entrada na luta variou -9/+3/+3 quadros na PPC para 1/2/4
humanos; seq 3, ações e fim conservaram exatamente esse deslocamento.
O aceite das equipes permanece reprovado. As referências foram preservadas.

File_UpdateRequests usa até 32 passos ou 2 ms do relógio do host quando
Port_FastFileQueue está ativo. BT3_TAG_TEAM o ativa; o controlador não
selecionava a opção existente BT3_TAG_LEGACY_LOADING. O ensaio passa a
exportar essa opção, que devolve um passo por atualização. As comparações
estritas de telas, quadros, vblanks, âncoras e pixels são mantidas. A nova
rodada precisa demonstrar o resultado com builds do commit limpo.

A inspeção das 13 imagens confirma cenário e lutadores nas vistas única,
dupla vertical e quatro quadrantes. O HUD continua como painel único no
topo da imagem; falta demonstrar os indicadores por jogador da ponte local.
Há anúncio central de início durante as ações iniciais, e a captura posterior
já mostra o combate. Não aprovar HUD completo, seleção pelo menu ou D3D9
pela igualdade de pixels. Continuam pendentes combate BT4/PPC, formatos e
metadados, saves BT4, dados compartilhados e deltas nominais contra a base.

## Equipes 6bf8b888 aprovadas como sondas e diagnóstico dos deltas

O serviço equipes-estavel terminou em 07/11 às 02:48:57, resultado.rc=0.
Oito builds e todos os objetos sem depuração passaram, mudando apenas os
64 bytes validados do carimbo. A .text x86 mantém SHA1
1f98052a7f822d06f32fc38eae7904438de3e099. Com a fila legada, as seis
execuções BT3 de um, dois e quatro humanos completaram portas, atores,
ações individuais e fim, com telas, quadros/vblanks e 13 pares de imagens
iguais. A inspeção confirma as três disposições e os quatro lutadores.

O aceite cobre as sondas de carga direta e o controle de cada humano.
O HUD continua com um painel único no topo; a ponte local adicional só
desenha barras sobre outros atores e o marcador de alvo. Não equivale ao
HUD completo do fork. Seleção pelo menu e backend D3D9 continuam pendentes.
O boot BT4 com três pares de imagens da f062a882 permanece aplicável pela
igualdade dos objetos; combate BT4/PPC ainda não foi provado.

A triagem dos 19 mixers preservados da d5c36476 contra a bt4-base encontrou
nove iguais e oito que diferem somente por blocos ADX inteiramente em falta
na base, com hash FNV de silêncio conferido. Os blocos comuns, incluindo
PCM, ganho, faltas e vozes, são exatos e conservam a ordem. Quantidades
ausentes no fork: duelo 380, duelo_time 380, f5_duelo 1.172, missão 2.846,
sobrevivência 2.386, Sim Dragon 1.174, Disc Fusion 4.792 e torneio 1.186.
O novo BtlSeqIntroTalk_Update chama Voice_Stop ao terminar cada fala,
destruindo o fluxo que a base mantinha ligado depois de acabar o PCM.
Isso explica os blocos silenciosos, sem dispensar os demais deltas do
rastro de som. História nova tem 1.843 blocos comuns diferentes; a
Referência antiga estava incompleta e não vale para esse julgamento.
Nenhuma referência nem comparador oficial foi alterado.

A captura divergente de Sim Dragon mostra outra pose do sprite animado
da carga, no mesmo momento. O único objeto do jogo que ainda referencia
gPad é sys_loading.o: loading.c declara LoadPad gPad[2] e não inclui
sys/pad.h, onde o fork redireciona gPad para gNativePad. As builds x86 e
PPC apresentam essa referência antiga. É uma hipótese concreta a provar,
sem tratar uma intervenção do depurador como correção entregue.

bt4_diagnostico.py coleta as pilhas e os estados de Port_Rand na primeira
janela divergente de História nova. Na carga, registra os dois controles
antigos e nativos, a pose e os contadores. A intervenção opcional copia
somente gamePressed das duas portas antes de Load_ReadInput. A comparação
dirigida usa executáveis preservados, sem build ou mudança do jogo, e
corta explicitamente no vblank indicado. O conferente aprova apenas a
integridade dessa coleta, nunca o fim de um roteiro. Três processos mínimos
no GDB passaram; 17 negativos, incluindo fim prematuro real, foram recusados
e restaurados. A próxima rodada coleta a base e o fork no sorteio e o fork
com e sem a intervenção na carga. Depois será necessário julgar a causa,
corrigir sob a guarda do port e executar os critérios afetados.


## Diagnóstico 29863477 julgado e coleta corrigida

resultado.rc=1: os dois processos do gerador chegaram ao corte e passaram
na integridade; os dois de Sim Dragon falharam no primeiro desenho por
gLoadScreen sem tipo no GDB. Não houve imagens; rc=1 da comparação não
significa pixels distintos. Corrigido o cast para union LoadScreen do
DWARF. O teste agora reproduz os símbolos sem tipo do esqueleto com os
headers reais e foi visto falhando antes da correção. Quatro processos
mínimos passaram, com 22 negativos recusados e restaurações conformes.

O corte de Sim Dragon também precisa ir de 11282 para 11340: a imagem
carga +60 acontece em vblank 11335, quadro 11267. Não alterar o comparador
nem os momentos exigidos. Ainda falta confirmar a hipótese de gPad antigo.

História nova fez 499/508 sorteios na base/fork entre 7250 e 7262. A primeira
pilha distinta, índice 232 em vblank 7255, é EftGndDustImpact_Init no fork
contra HudGauge_UpdateAura na base. Nesse vblank a poeira usa 13/26 sorteios.
A lista cresceu de 16 para 32 tarefas, provável motivo para mais um efeito
inicializado. A nova coleta registra as vagas livres antes dos sorteios
para confirmar, sem atribuir a causa ao HUD pela ordem numérica do estado.
Nenhum fonte compilado ou referência oficial foi alterado; permanecem as
provas e pendências registradas acima. A próxima execução é diagnóstica.


## Duas regressões BT3 confirmadas pela coleta c256ccdc

A coleta deltas2 terminou em 07/11 às 03:17:18, resultado.rc=0. Os quatro
processos chegaram ao corte e passaram na integridade. Em vblank 7255, a
base tem zero tarefas livres da poeira durante os últimos 13 sorteios; o
fork tem 16 e depois 15 quando inicializa mais uma emissão. A capacidade
ampliada explica o primeiro desvio do gerador, sem atribuí-lo ao HUD.

Em Sim Dragon, no vblank 11279, gNativePad recebe 512 e o gPad antigo fica
zero. A cópia só desse campo no GDB faz a captura alcançar a base no quadro
11267, vblank 11335: zero pixels diferentes. Sem intervenção, 2.343 pixels
diferem na pose do personagem da carga. As duas imagens foram inspecionadas.
Isso confirma causalidade, mas a intervenção não constitui correção entregue.

O ramo BE de loading.c passa a ler as duas portas de gNativePad diretamente.
EftGndDustMgr_Init conserva as 16 tarefas originais apenas no BT3 sem Tag
Team. BT4 e equipes mantêm a capacidade ampliada; não se fez corte da etapa 5.
Os originais do PC permanecem no #else. compat_bt3.c, só nos testes, fornece
a referência x86 por --wrap: espelha gamePressed após Pad_Update e pede 16
tarefas somente para a classe do gerente de poeira, BT3 e equipe inativa.
O espelho também roda no ensaio PPC para que o símbolo obsoleto compare no
mesmo estado na memória, embora o leitor BE corrigido já use o nativo.

O teste nativo de 32 bits executa Load_ReadInput e EftGndDustMgr_Init reais,
com os headers reais, nas quatro combinações de botões e nos dois perfis,
com/sem equipe. Confere também outras classes e tarefas nulas. Passaram BE,
x86 com ponte, BE com espelho e PC original; seis mutantes foram recusados.
C89 preparou 359 fontes sem falhas. Faltam as oito builds limpas, objetos,
novo SHA1 e critérios oficiais afetados. Não antecipar aceite do jogo.


## Conferência 37b83aa9 aprovada e banco da arena 34 corrigido

O serviço compat terminou em 07/11 às 07:42:22, resultado.rc=0. Oito builds
limpas, objetos sem depuração, estáticos e negativos passaram. Na x86,
todos os objetos originais ficaram iguais; entrou apenas a ponte de teste.
Na PPC mudaram loading.c e eft_z.c sob guarda, além do carimbo e da ponte.
A nova .text x86 tem SHA1 9dd8c746a2b31e3f6b0bf07bfab146c3a2bd98f6.

História nova e Sim Dragon passaram oficialmente com SEMMAPA=1 IMG=1 SOM=1
GUARDA_SOM=1 TP=7200, memória completa e 14 pares de imagens por roteiro.
Telas, imagens e luta também ficaram iguais à bt4-base. O mixer de História
nova tem 52.710 blocos exatos, eliminando o desvio do gerador. Sim Dragon
não precisou de intervenção: seus 30.569 blocos comuns são exatos; os 1.174
exclusivos da base são silêncio completo após o fim das falas.

Save_mc, confere_save_mc e save_entre passaram. As seis equipes BT3
completaram portas, ações e fim, com 13 pares de imagens e momentos iguais.
O BT4 completou boot, cartão e menu nas duas arquiteturas, com 30 linhas
de telas e três pares de imagens idênticos. Permanecem os limites anteriores
do HUD, seleção pelo menu, combate BT4/PPC e console.

bt4_audio_deltas.py registra as classes nominais do áudio separadamente de
som.py. Confere canais extras parados, criação, pausa/parada sem reprodução,
máscara inicial, banco por índice, deslocamento de origem DMA, ordem de
BtlScript_StopVoices e Voice_Stop somente após leitura de estado 5 na base.
O mixer exige todos os blocos comuns exatos, na mesma ordem, sem blocos
novos, admitindo como diagnóstico só a ausência de silêncio completo com
FNV correto. Os dois roteiros corrigidos passam sem resíduo. O positivo
real de Sim Dragon foi restaurado e 22 cópias estragadas foram recusadas.
Nada foi alterado no comparador oficial ou nas referências aprovadas.

A triagem dos outros casos preservados deixou três rastros para julgamento:
Duelo tem estado 5/0 após Voice_Stop; Torneio consulta também o estado da
música em Bracket_Update; Sobrevivência troca realmente o banco da arena.
O diagnóstico conserva rc=1 nesses casos, sem transformar explicação em
exceção genérica. As coletas antigas não substituem a regressão final.

O último caso revelou o erro de limite do fork: 0x14e + arena é id do jogo,
mas PortGame_FileIndex subtrai 1. A arena 34 usa 00367, banco de três seções
com corpo de 68.032 bytes/CRC 8d7eed62; o fallback 00333 tem 79.232 bytes/CRC
fdd025cf. Os dois valores são os registrados em vblank 4173. Só a arena 35
chega a 00368, modelo de 25 seções. O ramo BE conserva agora o banco válido
da arena 34 e o fallback a partir de 35; BT4 não muda e o original PC está
no #else. Não alterar o tamanho do banco ou o CRC no comparador para aceitá-lo.

compat_stage_bank.c fornece a referência x86 somente no teste. A cabeça da
fila, a função do trabalho e seu estado identificam os três pedidos reais
de banco: carga inicial, recarga e troca de cenário. Só BT3/arena 34/id de
fallback são remapeados. Pedidos de outros trabalhos, estados, arenas,
perfis e ids permanecem intactos. O teste usa os headers e a macro reais,
prova três caminhos e recusa seis mutantes. A rodada seguinte precisa
comparar todos os objetos, registrar o novo SHA1 e executar os 19 critérios,
antes de aceitar a regressão completa. Não há novo aceite de produto só
pelo teste nativo ou pelo diagnóstico de áudio.


## Julgamento e0cc340c e cauda de retrato do Torneio

A regressão final terminou em 08/11 às 01:20:24 com resultado.rc=1. Os oito
builds, objetos, estáticos e negativos passaram. Na x86 todos os objetos do
jogo ficaram idênticos; só entrou a referência de teste do banco da arena.
Na PPC mudou battle_load.c sob guarda, além do carimbo e da referência.
SHA1 da .text x86: 82c26f01a6a283ffa5496c665eeb38871f7b21eb.

Os 19 percursos terminaram com rastro, arquivos, som, mixer e saves iguais
entre x86/PPC. Todos os pares de imagens passaram. A memória passou em 18;
o Torneio reprovou somente na cauda de 672 bytes após o retrato vivo da
chave, tela 35. As telas, imagens e estados de luta dos 19 também coincidem
com a bt4-base. Sobrevivência voltou ao banco 00367, com o mesmo corpo/CRC
da base. Os deltas nominais do áudio continuam registrados: 17 diagnósticos
passam; Torneio e f5_duelo ainda devolvem 1 por consultas/estados explicados
separadamente. Os comparadores oficiais de som e suas referências não mudam.
Saves isolados, equipes e boot não rodaram nesta coleta, pois o controlador
parou após a falha oficial. Os resultados aprovados de 37b83aa9 permanecem.

memoria_retratos agora testemunha somente os dois imageRes do Bracket vivo,
com dono, tela, estado, tamanho, textura e marcas conferidos nas duas ordens.
O julgador conserva o teto e a classe existentes para a cauda, sem ampliar
SO_NAS_TELAS. O novo teste recusou 22 cópias estragadas. O memdiff real foi
refeito sobre os dumps finais e o semmapa passou. Nenhum fonte compilado do
jogo mudou; falta consolidar os critérios sobre as builds do commit limpo.

A próxima conferência usa REUSA=1 em quatro grupos, sobre cópias das saídas
preservadas, após recompilar e provar objetos e .text idênticos. Nenhum lado
já igual precisa de emulação nova. Não refazer os 19 percursos do jogo.
A etapa inteira continua aberta pelos conversores/combate BT4 na PPC,
seleção pelo menu, HUD completo, complemento do save e cobertura de receitas.


## Rejulgamento 6aea7a4c e carimbo da coleta reaproveitada

Os grupos 1, 2 e 3 passaram com `== tudo certo`, incluindo os retratos vivos
no Torneio. O grupo 4 recusou somente os carimbos dos logs f5_duelo e
f5_treino: a coleta íntegra é e0cc340c e o julgador exigia 6aea7a4c.
As oito comparações de objetos e .text passaram, SHA1 x86
82c26f01a6a283ffa5496c665eeb38871f7b21eb. Nenhuma execução nova é necessária.

`REUSA_ORIGEM=pasta`, somente com `REUSA=1`, confere as oito builds arquivadas
contra as atuais por `objcopy --strip-debug`, `cmp`, lista integral e .text.
Somente os 64 bytes de kCarimbo são normalizados, com símbolo, seção e
preenchimento conferidos. Só então os julgadores F5 recebem o carimbo real
da origem. Os logs não são reescritos e as builds atuais continuam exigidas
no HEAD limpo. Nove cópias estragadas foram recusadas, com restauração.
A repetição fica restrita ao grupo 4, preservando os três grupos aprovados.

A nota da tarefa de 08/11 às 01h50 fecha a etapa 2 após esse aceite BT3.
As pendências de formatos, combate e equipes BT4/PPC, metadados, menu, HUD,
save complementar e receitas passam para bt4-etapas34. Não antecipar essas
mudanças nesta etapa; XDK e console continuam com a revisão.


## Aceite da etapa 2 no escopo fechado, 08/11/2026

Consolidação reusa-final-563d59a5 encerrada às 02h07 com resultado.rc=0.
O quarto grupo foi rejulgado após corrigir a origem dos logs, sem execução
nova do jogo. Os grupos 1 a 3 da rejulgamento-6aea7a4c foram preservados.
As oito variantes do commit limpo tiveram todos os objetos conferidos por
objcopy --strip-debug e cmp, com lista exata e .text idêntica à e0cc340c.
Somente os 64 bytes validados do carimbo diferem. SHA1 da .text x86:
82c26f01a6a283ffa5496c665eeb38871f7b21eb.

Os quatro grupos têm `== tudo certo`: 19 roteiros BT3, memória completa,
som/mixer x86 contra PPC sem mapa e 251 pares de imagens idênticas. O
Torneio testemunhou os dois retratos vivos; os logs F5 originais continuam
byte a byte intactos. Nove estragos da prova de objetos e oito carimbos
errados nos julgadores reais F5/passos foram recusados, com restauração.

A comparação nominal com bt4-base conserva telas, imagens e luta iguais.
As diferenças de representação de áudio e ausência de silêncio, as 985
consultas extras do Torneio e o estado após Voice_Stop em f5_duelo continuam
explicitadas no relatório, inclusive os retornos brutos 1. As referências
e os comparadores oficiais de som não foram modificados. A arena 34 usa
o banco 00367 com tamanho/CRC da base.

Saves BT3, seis sondas de equipes e boot BT4 continuam provados pela coleta
compat-37b83aa9, nos limites já registrados. A consolidação não refaz esses
ensaios nem amplia sua cobertura. O encerramento aceita a integração do
Tag Team local e a regressão BT3, conforme o escopo fechado pelo pedido.

Para bt4-etapas34 ficam os quatro modelos e quatro pacotes de efeitos sem
receita, metadados abertos por fopen, combate/equipes BT4/PPC, seleção pelo
menu, HUD completo, save complementar e cobertura geral das receitas.
Diagnósticos, arquivos recusados e logs estão em ~/entrega-bt4-tagteam.md,
seção "Para a bt4-etapas34". O inventário das 178 lacunas está em
[03-lacunas-inventario](03-lacunas-inventario.md). Nenhuma conversão parcial
BT4 foi aceita para combate PPC. XDK, console e desempenho com quatro
vistas/dez lutadores continuam para a revisão e para as etapas seguintes.
