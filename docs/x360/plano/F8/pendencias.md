# F8: itens anotados para o acabamento

[Índice do plano](../../plano.md)

Itens que o mantenedor pediu para o acabamento ao longo das outras fases. O [escopo da F8](00-escopo.md) (29/10/2026)
dá a situação de cada um, a etapa em que entra e as perguntas que faltam responder.

## A ISO (22/10/2026)

Hoje (decisão 23, `port/x360/src/iso360.c`): o `convert_iso.py` converte no PC e confere o tamanho, o MD5 e o SHA256
da SLUS-21678; no console, uma ISO sem a marca da convertida é recusada com uma caixa do sistema, e o jogo não começa.
A mensagem é a mesma para qualquer ISO sem a marca.

1. **Mensagens separadas por caso** (pedido): a ISO USA original sem converter ("converta no PC com o script"), uma
   versão não suportada (outra região, outra revisão: "só a USA SLUS-21678") e a imagem ilegível ou truncada. O console
   distingue pela identificação do disco (o `SYSTEM.CNF` e o volume) antes de olhar a marca.
   Implementado no WSL em [01-avisos](01-avisos.md), junto com a busca pela convertida (item 6); build e sessão no
   360 ficam para a revisão.
2. **Conversão no próprio console** (decisão 23 revista pelo mantenedor): implementada no WSL em
   [03-conversao-console](03-conversao-console.md), com os conversores C comuns, ícones, autenticação integral,
   temporário, conferência e publicação. A carga continua lendo a ISO preparada; BPE se converte na carga.
   Build XDK, sessão FATX/Guide e aprovação dos textos provisórios aguardam a revisão.


## Os textos para o usuário (22/10/2026)

3. **Todo aviso que aparece para o usuário em inglês** (pedido): as caixas do sistema (a ISO recusada, a falta de
   memória, a queda), as telas de falha e qualquer texto do port na tela. O que vai só para o log (`bt3xbx.log`,
   `output.txt`) pode seguir em português. Fazer o levantamento dos textos visíveis (as chamadas de `XShowMessageBoxUI`,
   as telas de cor por fase e os textos desenhados pelo port) antes de traduzir.
   Levantamento e tradução em [01-avisos](01-avisos.md); as telas de cor não tinham texto.
   A queda ganhou a caixa aprovada e `crash.txt` em inglês em [04-queda-e-logs](04-queda-e-logs.md).
   Saves padrão já usam nomes em inglês; cores de fase só com diagnóstico. Aceite visual no 360 pendente.
   A tradução dos arquivos de diagnóstico e dos modelos de ambiente está em
   [05-arquivos-ingles](05-arquivos-ingles.md), com inventário, provas nativas e limites de validação.
9. **A caixa de ISO ausente fala com o usuário comum** (visto pelo mantenedor no console, 28/10/2026): a recusa funciona
   (a caixa aparece e o jogo não começa), mas o texto mistura inglês com os nomes em português dos arquivos e manda
   mexer no `BT3_ISO` do `environment.txt`, que só o projeto usa. O texto deve dizer que a ISO não está na pasta raiz do
   jogo com o nome esperado, dizendo o nome. Os nomes que o usuário vê (a ISO convertida, o script de conversão)
   passam para inglês, e nenhuma caixa cita o `environment.txt`. Vale para as outras caixas da ISO também.
   Implementado no WSL em [02-icones](02-icones.md): `bt3-x360.iso`, `convert_iso.py` e marca versão 2.
   Aparência das caixas e ícones no console aguardam a revisão.

## Fechamento de gaps, antes do release (27/10/2026)

Defeitos conhecidos que o mantenedor mandou deixar para o fim do plano, para não travar as fases:

4. **O preto intermitente de Namek na animação do Shenlong** (vinha da F5, etapa 9): no começo da animação, com as
   esferas subindo, um pedaço do céu e da água fica preto e volta. O pulso do brilho do Shenlong, que era outro
   defeito, foi corrigido (o cache das tabelas, `f5-clut`). Já testado no console sem resolver: o cache da GPU
   (`BT3_INVALIDA`), os alvos limpos, o alfa (`BT3_ALFA255`, `BT3_ALFA_INT`), o alvo sobreposto (`BT3_PULA_FBP`), o
   brilho em 100% (`BT3_GLOW`) e todos os efeitos de tela fora. O céu são 32 triângulos da CPU com Gouraud e CLUT
   estável; a água, grupos da VU1 com DATE e FBA. Estado, hipóteses e a rodada de 4 aberturas preparada:
   [F5/09](../F5/09.md) e os branches `f5-shenlong` e `codex/f5-namek`.
5. **O estágio do deserto à noite escuro demais** (visto pelo mantenedor jogando, 23/10): talvez o mesmo brilho somado
   mais fraco no 360 (a H9 de [F5/09](../F5/09.md)); sem captura ainda.
   **Estado em 29/10** ([05-brilho](05-brilho.md), decisão 34: o brilho igual ao do PC a 60%): a H9 não mostrou defeito
   do 360. A referência dela, o rasterizador x86, lê no ponto a cadeia do brilho que o jogo pede bilinear, e isso
   desloca o halo dele 40 pixels em x (o modelo da cadeia prevê 40,5; as capturas dão 40) e o estreita; os 39% são os
   60% do port vezes 0,615, e o que falta nos 0,615 tem candidato comum ao PC (o alfa acima de 0x80 que o PC e o 360
   prendem). Nenhuma mudança no 360. Armado no WSL (`bt3-brilho-ref`, esperando a trava): o rasterizador com o bilinear
   do GS e o alfa do PC contra as capturas da H9. Preparada a rodada curta de console: o Shenlong na configuração de
   release a 60% e a 0%, e o deserto à noite em luta a 60, 0 e 100 (ambientes em [05-ambientes](05-ambientes/)).
   **Problema conhecido (decisão do mantenedor, 29/10):** sem mais teste. A rodada de console e a prova no WSL não serão
   feitas (o serviço `bt3-brilho-ref` foi desarmado antes de rodar). Vai para os problemas conhecidos do README da
   release: os estágios à noite podem parecer escuros demais no console. Fica em dúvida se a causa é o jogo ou a TV do
   o mantenedor (os "Níveis de referência" de vídeo do console contra a faixa que a TV espera escurecem os tons baixos); o
   brilho do 360 segue o do PC a 60% pelo que se mediu.
6. **Arrumação para a finalização** (27/10/2026): o 360 achar a ISO convertida quando há a original e a convertida na
   mesma pasta (hoje a busca pega a primeira `.iso`); a numeração repetida das seções das notas da F5; as pastas
   temporárias do WSL; propor ao upstream as correções do cache que valem também para o PC (a colisão das tabelas do
   `f5-clut` e as 16 cores do `codex/f5-clut16`).

7. **Todos os logs desligados por padrão** (pedido do mantenedor, 28/10/2026): no release, o jogo não grava nada que só
   serve ao desenvolvimento. O `bt3xbx.log` e o diário, as medidas (picos, tempos, cortes, perfis da GPU e da CPU,
   deriva do som, filme) e as capturas ficam desligados sem `environment.txt`, e continuam ligáveis por ele para teste.
   Implementado no WSL em [04-queda-e-logs](04-queda-e-logs.md): `BT3_LOG=1` obrigatório, tempos
   desligados e ambientes de teste explícitos. Ensaios e varredura passaram. Conferir no console a árvore
   completa de arquivos e o custo no quadro pelo método da nota; custo literalmente zero não foi medido.

11. **As duas provas de console que restam da F6** (decisão do mantenedor, 28/10/2026, para não repetir depois): a
    sessão longa (uns 30 min de jogo livre, com ciclos de luta e menu e a Guide algumas vezes, a memória no mesmo
    estado depois de cada ciclo e o som sem desandar) e a saída para o dashboard pela Guide (o BT3 não tem opção de
    sair e o port não criou uma), sem travar nem deixar som preso. Ficam para a sessão final de console do
    fechamento, sobre a build do release. O resto da lista de console da F6 etapa 9 saiu: filme e escuta (item 10),
    frio e aquecido (a F5 já mede) e a queda provocada.

13. **Falhar com elegância, não com uma tela vermelha solta** (pedido do mantenedor, 28/10/2026, depois da queda do Final
    Flash no Broly): hoje uma queda pinta a tela de vermelho e espera um botão, sem dizer nada. No release, a queda
    mostra um aviso claro em inglês (o jogo encontrou um erro e vai voltar ao painel), guarda o log para quem quiser
    reportar e volta ao painel limpo, sem deixar a FreeStyle em laço (o defeito do laço é tratado antes, na tarefa da
    queda). As cores por fase continuam só para o desenvolvimento.

15. **Análise do suporte a mods** (pedido do mantenedor, 29/10/2026, para o fechamento): estudar o que seria preciso para o
    port do 360 aceitar (a) os mods do BT3 que a comunidade usa (personagens, trajes, estágios, texturas, sons; hoje a
    pasta `mods/` é recusada ou convertida na carga, decisões 18, 23 e 24) e (b) o Tag Team na versão do port de PC (o fork
    nativo do autor sobre o Tenkaichi3Decomp e a branch `tagteam-exp` do upstream, `pesquisa/05-tag-team.md`). Só
    análise: formatos, conversão para big-endian, memória e desempenho no Xenon, e a licença (o código do Tag Team de PC
    é AGPL-3.0; trazê-lo muda a licença do port, decisão a tomar então). Não mexe na decisão 16 nem antecipa a F9.
16. **As regras das issues, para rever no fechamento** (mantenedor, 29/10/2026): ficam como estão por enquanto, mas ele não
    concorda com a forma atual. Hoje: dois formulários (queda e defeito sem queda), queda sem `crash.txt` fechada na
    hora pela ação e reaberta quando o arquivo chega, respostas prontas por rótulo, nada fecha por prazo
    ([06-publicacao](06-publicacao.md), seção 5a). **Fechado em 31/10/2026:** o mantenedor manteve os dois formulários e a
    triagem; a preocupação dele era spam, palavrão e baixaria, e a triagem ganhou a moderação automática (seção 5a, item 3).

## A abertura do repositório, a última parte do plano (27/10/2026)

8. **Antes de abrir o repositório** (pedido do mantenedor, só anotado, sem plano ainda): os documentos em inglês, com o
   guia de instalação e o de contribuição; e o GitHub configurado para receber as contribuições.

## Depois da primeira release (29/10/2026)

14. **Otimizar a GPU para subir a resolução** (pedido do mantenedor). **Desistido em 11/11/2026:** a resolução fica como
    está; o que segue abaixo é o registro de quando o item estava aberto. Hoje a resolução é limitada pela GPU, não pela CPU. Na
    escala 1,33 a GPU tem uns 8 ms de folga na mediana e uns 2 ms nos quadros pesados do Duelo de teste; a escala 1,5
    mediu 32 ms de GPU na mediana e 45 nos trechos pesados (22/10, `plano/F5/08-720p.md`). Caminhos já levantados: o
    desenho comum sem textura, as leituras de alvos e a cadeia do brilho (perfil fino de 28/10, seção 31 do
    `plano/F5/08-gravacao.md`), os efeitos de tela na escala 1 (`BT3_ESCALA_FX`, 3 a 5 ms estimados) e o ganho de tabela
    dos prefixos. Começa por uma rodada curta medindo a GPU em 1,33, 1,4 e 1,5 sobre a build da release.
    **30/10:** a 1,4 entrou pela chave (640 x 480 em 896 x 672) e a primeira otimização foi o desenho sem textura sem a
    leitura da branca (`BT3_OTIM_SEMTEX`, 1,6 a 3,9 ms estimados na 1,4), não o `BT3_ESCALA_FX` (até 1,3 ms); a rodada de
    console está preparada ([09-escala](09-escala.md)).
    O MSAA 2x da EDRAM no lugar ou ao lado do FXAA: estudo de custo e protótipo sob `BT3_MSAA=2` em
    [10-msaa.md](10-msaa.md) (30/10/2026, branch `claude/f8-msaa`), com a rodada de console preparada.

17. **A biblioteca da VU0 do port em float nativo no 360** (30/10/2026; o mantenedor deixou como ponto de melhoria, sem mudar
    essa lógica agora): os floats andam como bits `uint32_t` e cada conta vai e volta pela memória (load-hit-store); na luta
    comum isso é uns 11,7 ms por quadro da thread do jogo, e o conserto estimado ganharia 8 a 9 ms. Exige provar o mesmo
    resultado na x86, na PPC e no 360 pelos roteiros. Estudo em [11-cpu-vu0](11-cpu-vu0.md), item A; o item B (a projeção
    por vértice na explosão do planeta) foi feito antes da release. Implementação do item A preparada em
    `vu0-nativo` em 04/11: **aceite sem console concluído**, 2 milhões de casos por função e fastvec em cada
    variante x86/PPC, modelos inteiro/360; mutantes recusados e roteiro oficial `f5_duelo` com “tudo certo”,
    hashes e sete pontos de memória aprovados. Objetos e `.text` x86 preservados. A seção nova do estudo
    lista a guarda e as contagens GCC. **Continua pendente no XDK e no console**: desmontagem do cl sem
    fusões e medida do amostrador. Não considerar o ganho estimado como medido.
18. **A luta de tela dividida mais rápida** (31/10/2026, pedido do mantenedor): roda a 25,4 quadros por segundo, com o jogo a
    85% da velocidade; a gravação do GS (39,6 ms), o jogo (33,8) e o desenho (30,1) estão todos perto do limite. Os pontos
    de melhoria, com ganho e custo, estão em [13-tela-dividida](13-tela-dividida.md). O recorte justo do estágio (C1) e o
    desenho no núcleo do áudio (ponto A) entraram na 1.0 por padrão, com 30 quadros firmes no roteiro (decisão 39); a
    cópia especializada (D2) piorou e ficou de fora. O resto fica para a 1.1.

## Fora do plano do port (28/10/2026)

10. **As provas da F6 que ficaram por fazer no console** (o mantenedor tirou do plano: não são importantes o suficiente).
    Etapa 7: a abertura pelo modo 2 do título, o START no meio da abertura e o final da História; as capturas da
    abertura já bateram com a referência e o boot foi visto e ouvido perfeito (28/10). A medida do sincronismo da
    abertura recusa porque as duas primeiras imagens saem antes de o BGM ter posição (`geracao=0`, uns 33 ms, ninguém
    percebe); fica como está. Etapa 8: a escuta de 11 min com a Guide, o tom de 1 kHz e o Treino sem som. Os
    ambientes estão prontos em `build/sessao_2810b/subir/` (`f6e7b_03` a `08`) se um dia valer rodar.

## Recuperação da queda (29/10/2026)

13. **Queda com aviso claro e relatório independente dos logs** (aprovado pelo mantenedor): caixa do sistema
    `Unexpected error`, relatório inglês `crash.txt` com carimbo e contexto, OK seguido de desmontagem com teto
    e retorno ao painel. Implementado e ensaiado no WSL em [04-queda-e-logs](04-queda-e-logs.md), sobre
    [F7/queda-freestyle](../F7/queda-freestyle.md). Produtores gráficos param antes da caixa para a main apresentar;
    cargas, som e vídeo terminam depois do OK. Falha de caixa conserva o caminho de tela e botão.
    Compilação XDK, Guide, FATX, painel respondendo e reabertura continuam pendentes na revisão.

## Importar e exportar saves (3/11/2026)

19. **Mover o save entre o PS2 e o 360 pela pasta do jogo** (desenho aprovado pelo mantenedor): a pasta `game:\import` com `.psu`
    abre uma tela SAVE IMPORT na abertura do jogo (IMPORT ou SKIP; o save atual vai antes para `game:\backup\NNN`; os arquivos
    vão para `done`, `skipped` e `failed`, nunca apagados), e a pasta `game:\export` faz o jogo gerar
    `export\BASLUS-21678DBZT3.psu` a cada gravação do save. Feito no ramo `save-importa`: a lógica em C89 com sistema de
    arquivos trocável, o gancho em `plat_mc.c` atrás de `PORT_X360`, a tela, os textos em `iso_avisos.h` (pendentes de
    aprovação do mantenedor), a seção "MOVING SAVES TO AND FROM THE PS2" do README do pacote (texto público pendente da
    auditoria do mantenedor), os testes no Linux com mutantes e a build do XDK sem stub novo. Documento:
    [save-importacao](../../formatos/save-importacao.md).
    **Falta:** o teste no console (FATX, `MoveFile`, `FindFirstFile`, a tela na TV, o controle), com um `.psu` de verdade
    exportado de um PS2 ou do PCSX2; ver uma exportação no console abrir no PCSX2 pelo mymc++; aprovar os textos da tela e
    o README; decidir se a importação vai na 1.0.2 (a lista de problemas conhecidos diz hoje que importar não existe).
    **11/11/2026:** o mantenedor não vai fazer o teste com um `.psu` de PS2 ou PCSX2; a prova com save real fica aberta
    para a comunidade.
20. **A caixa de erro não aparece quando o vídeo é recusado** (console, 09/11/2026, rodada 5 da conferência da 1.1.0,
    ambiente falha_video): o jogo saiu direto para a FreeStyle, sem a caixa Unable to continue. O diário mostra o
    porquê: `vídeo: inicialização recusada` (código 7), e na desmontagem a thread de desenho do GS não parou no teto
    de 2000 ms (`saída: GS desenho: espera=00000102`, WAIT_TIMEOUT); com produtor pendente, a saída segue direto ao
    dashboard sem retomar o D3D, que é o recuo previsto. O mantenedor aceitou a saída limpa para a 1.1.0 e pediu para
    resolver depois: fazer a thread de desenho parar quando o renderer nunca chegou a iniciar. Log em
    `local/console/rel110/logs/r5_bt3xbx.log` (fora do git).
21. **O replay com bug desde a primeira release até a última** (informado ao mantenedor, 11/11/2026; sintoma de
    segunda mão: "sempre trocava para o Goku e travava"). **Causa provável achada no código em 12/11/2026, sem
    reproduzir:** `BattleReplay_Load` (`src/battle/battle_load.c:1714`) confere o cabeçalho com `*(u64 *)buf` contra
    `(BTL_SETUP_VERSION << 32) | BTL_SETUP_MAGIC`, constante montada para little-endian. No 360 os bytes
    `62 74 6C 73 00 00 00 07` dão `0x62746C7300000007` e a comparação nunca passa. O `McFlow_UpdateReplayLoad`
    (`src/sys/mcflow_a.c:2379`) ignora o retorno: a luta começa com o setup do `Battle_ClearWork` (personagens 0, o
    Goku) e sem as entradas gravadas. A varredura do `47a4097d` (`PS2_LOW`/`PS2_LD64`) não pegou este caso porque a luta
    de demonstração não passa por ele, e nenhum roteiro grava nem carrega replay (o `datacenter` só abre a tela 56 com
    a lista vazia). `PS2_LD64` sozinho não conserta: a comparação tem de ser pelos bytes do `magic` e pela `version`.
    **Corrigido no código em 12/11/2026** com `PS2_TAG32` (a constante na ordem do host) e `PS2_LD64` na leitura; a
    build de matching expande para a expressão original. Compilado nos dois modos do port e conferido numa conta com
    os bytes do cabeçalho, sem rodar o jogo. **Provado na PPC em 12/11/2026** pelo roteiro `replay` (`09da6fd3`,
    `SEMMAPA=1`): com a correção, "tudo certo", a luta carregada do cartão igual na x86 e na PPC e os dois `confere
    luta` com o Kuririn; sem a correção, a PPC carrega a luta do setup zerado, lê arquivos que a x86 nunca leu e para
    na guarda (a guarda da PPC sem mapa corta antes do segundo `confere luta`, então ele não foi visto falhando). Build
    do XDK do `dev` pronta (`1c042253`). Falta: o console, com a falha vista na build velha e o mesmo replay carregado
    na nova (`local/console/replay/`). **Aprovado no console em 12/11/2026:** na build gravorig (sem o conserto) o replay
    assistido no fim da partida funciona (vem da memória) e o carregado pelo Data Center falha; na build do `dev`
    (`1c042253`, com o conserto) o mesmo replay, do mesmo cartão, carrega certo. O `src/battle/eft_g.c:499`, anotado
    como da mesma classe, foi conferido em 12/11 e não é defeito: o campo em `0x19F0` é `u64 flags`
    (`include/battle/battle.h:257`) e todo acesso a ele usa a mesma largura (`eft_g.c:499`, `eft_r.c:497`,
    `gfxm_b.c:934`, `gfxm_e_b.c:702`), então a ordem dos bytes não muda o bit.
22. **Mods no console, rodada de 11/11/2026 (build `mods-telas`, `ee205cdb`)**: controle e pacote aprovados (o pacote
    não avisa na reabertura; o pacote novo avisa uma vez e segue). **Defeito:** com arquivos soltos em subpastas
    (`mods\pzs3us1\...`) o boot registra `mods: nenhum` e `mods: preparação recusada (-1)` e mostra a caixa "Cannot
    load mods"; com um arquivo solto na raiz de `mods` a tela dos soltos abre. A varredura do Xbox (`mods_pasta.c`,
    `FindFirstFile`) nunca tinha rodado no console (o WSL usa o ramo POSIX); a separação pela subpasta está no
    diário da rodada. **Pedidos do mantenedor para as telas:** a tela dos soltos no mesmo estilo da "Unsupported",
    com OK e Cancel (não segurar A e B); só a mensagem principal em vermelho, não todas as letras. Feito na
    `mods-telas` (build do XDK pronta, falta o console); o texto novo foi **aprovado** pelo mantenedor em 11/11: o
    destaque "WARNING: unconverted mod files detected." em vermelho e o resto do aviso aprovado antes, sem o "Press A to
    continue.".
    **Aprovado no console em 12/11/2026** (build `cd7b30fe`): os soltos em subpastas achados (o "Cannot load mods" de
    11/11 sumiu), Cancel cancela, OK segue e grava o `mods-vistos.bin`, reabrir não avisa, um arquivo novo avisa uma
    vez. Falta só o texto da tela (pendência 25).
23. **A troca de corpo do Ginyu no BT4** (`bt4_body_change.c`, do BT4decomp R3, `83e3bd9`; meio dia a um dia): fora da
    primeira release com BT4 por decisão do mantenedor (11/11/2026), anotada para depois (decisão 40, nota de 11/11).
24. **Sessão de console seguinte (ordem aprovada em 11/11/2026):** terminar a gravorig2 (C6 a C9; a C6 já está no
    `environment.txt` do console), depois as 4 aberturas curtas dos mods com a build corrigida da `mods-telas`
    (`cd7b30fe`; soltos em subpasta com Cancel, com OK, reabrir sem aviso, um arquivo novo avisa), depois a sessão do BT4
    (build do XDK da `bt4-etapas34`, a imagem de teste de 5,5 GB e os ambientes `bt4-etapa4`, inclusive o teste das
    recusas: arenas 11 e 46 e a técnica 4 do Broly Super Saiyan 3). Antes da sessão do BT4: a caixa de erro do
    complemento corrompido e o nome `bt4-x360.*` (decisão 40, notas de 11/11).
25. **Tela dos mods soltos, antes da release** (pedido do mantenedor no console, 12/11/2026, build `mods-telas` `cd7b30fe`):
    a tela funcionou como esperado com os soltos em subpastas (aviso, Cancel cancela). Mudar o texto: tirar o "load mods"
    e começar direto pelo aviso ("WARNING: unconverted mod files detected."); a linha de cima, "BT3 X360 <versão> ISO
    conversion", fica. Não fazer agora; entra antes da release que levar os mods.
26. **Integrar a `main` e o `dev` no branch do BT4 antes da primeira release com BT4** (12/11/2026): o `bt4-etapas34`
    saiu de `9c69c4ba` (época da 1.0.2) e não tem a release 1.1.0 nem o que entrou no `dev` depois (o conserto do replay,
    entre outros). Ensaio de fusão de 12/11 (`git merge-tree` do `dev`, 91 commits, contra o BT4, 408): 16 arquivos em
    conflito, 4 de documentos e 12 de código (`main360.cpp`, `gs_d3d.cpp`, `gs_draw.c`, `float360.c`, `headless.py`,
    `c89.py`, `rastreio.c`, `stg_c.c` e ferramentas de teste). Por pedido do mantenedor, começa já, num branch novo
    `bt4-integracao`, para os próximos testes de console serem sobre a base certa; a sessão de console do BT4 de 12/11
    roda sobre o `bt4-etapas34` como está.
    **Feito no `bt4-integracao`** (12/11): um commit de merge (`111ec140`) do `dev` (`0d784420`) sobre o
    `bt4-etapas34` (`80bf35be`), sem rebase nem squash, e dois ajustes de verificadores achados depois da fusão. Os 16
    conflitos e as provas estão no relatório da tarefa; falta a revisão do mantenedor e a build do XDK (do Claude) antes
    de o branch virar a base do console.
27. **Menu "MODDED MODES" do Tag Team deixa a entrada passar para o menu do jogo** (console, 12/11/2026, build do
    `bt4-etapas34` `2ec1e4ea`, ambiente `bt3controle`): com a lista de modos do mod aberta (o botão que a abre e fecha
    pelo menu principal; textos em `port/src/gs/tag_text_*.inc`), mexer nela também mexe o menu principal do jogo por
    baixo. O menu do mod tem de ficar com a entrada só para ele enquanto estiver aberto. Anotado pelo mantenedor como
    importante; corrigir antes da release com BT4. Confirmado também no BT4 (ambiente `bt4menu`, 12/11).
    **Causa achada no código (13/11):** no PC, o `TagMenu_SetPage` (`src/menu/menu_a.c`) regrava as texturas das placas
    do menu principal com os nomes do mod: o menu do mod é o próprio menu principal renomeado. No 360 (`ec999e0c`) essa
    regravação ficou de fora e o menu do mod é um painel de texto (`Ps_Rect` e `Ps_Text`) desenhado por cima, mas o
    cursor continua sendo o do `gMainMenu`: as placas do jogo por baixo giram com ele, com os nomes de sempre. Não é
    entrada vazando, é o mesmo menu com dois desenhos. Correção proposta: no 360, esconder as placas e as setas em toda
    página do mod (hoje só a página 3, a do `TagSetup`, esconde), o que deixa só o painel; a outra saída, regravar as
    texturas como no PC, é maior.
    **Decisão do mantenedor (13/11): esconder as placas**, não portar o desenhista do PC (dias de trabalho). Feito no
    `bt4-integracao` (`3c9b7370`, build em `local/console/bt4diag`): no 360, toda página do mod esconde as placas e as
    setas, como a página 3. Falta conferir no console.
    **Conferido no console (13/11):** as placas somem, os botões saem como os do Xbox (o mantenedor aprovou). A lista do
    mod passou a se chamar TAG TEAM (`d559a026`). Achado novo: uma linha embaixo do HUD de vida e do retrato do
    personagem no Tag Team, como a do BT3 corrigida no começo do port (`docs/x360/plano/F5/08-720p.md`, a peça do HUD
    lida meio texel deslocada); falta ver por que caminho o HUD do Tag Team desenha.
    **A linha do HUD (13/11, leitura):** o HUD de cada vista é o do jogo, reescalado pela metade para a vista
    (`port/src/gs/gs_draw.c`, `tagHudViewport`). Com a escala 0,5 o afiado cai no ramo `lin` do shader
    (`port/x360/src/gs/gs_d3d.hlsl`, `afiado_eixo`), que não prende à caixa da peça e lê meio texel deslocado: o mesmo
    defeito do BT3 em outro ramo. Antes de mexer no shader, capturas da luta em equipe com `BT3_AFIADO=1` e `=0`.
    **A linha do HUD no console (13/11, `hud_af1` e `hud_af0`, capturas em `local/console/bt4diag/logs/capturas`):** a
    linha continua com `BT3_AFIADO=0`, então não é o afiado. Na captura ampliada é um trecho roxo logo abaixo da barra de
    vida, fora da peça: com o HUD da vista reduzido a 0,5 (`tagHudViewport`), cada pixel cobre dois texels e o da borda
    lê a primeira linha da peça vizinha na folha do HUD. Próximo passo: prender a leitura à caixa de uv da peça também no
    caminho comum (hoje só o afiado prende, `chamadas_af`) para as peças 2D reduzidas, e repetir as duas aberturas.
    **Linha do HUD aprovada no console (13/11, `4150e4d0`, `hudc_af1`):** a linha sumiu; até 78 peças de arte 2D
    reduzida por quadro pelo `ps_gs_red_af`. O mantenedor dispensou a abertura com o afiado desligado.
28. **Gravação de origem: opção 2** (decisão do mantenedor, 12/11/2026, depois da gravorig2): adotar com a cópia das
    páginas de textura feita no envio (lado da gravação, que ficou com folga) em vez de na primeira leitura do desenho.
    Antes de mexer, confirmar a causa: build com um contador por quadro de páginas materializadas e de `Gs_PageHash`
    junto da linha dos cortes, C10 e C11 de novo, e a correlação com a diferença da classe `vu0`. Se confirmar, a mudança
    e depois B (c, o, o, c), C10/C11 e um A rápido. Análise em `local/console/gravorig2/LEIA-ME.md` (fora do git).
    **Feito e medido no console em 12/11/2026, à noite** (branch `gravacao-origem2`, `4bc1cd9e`: o contador por quadro e a
    variante `BT3_ORIGEM_ENVIO=1`, provada igual em imagem no WSL): a materialização **não** explica o atraso (o candidato e a
    variante gastam menos GPU na classe `vu0` que o controle; correlação fraca e de sinal contrário), e a variante **piora** o
    ritmo: imagens fora de 2 vblanks no duelo, controle 57, candidato 93, variante 114. O custo está no trabalho posto na
    thread de gravação. Opções ao mantenedor: adotar o candidato (−27% de CPU na gravação, ~36 imagens a mais fora do ritmo
    por duelo), não adotar, ou a variante que só copia quando o destino ainda não tem a identidade. Resultados em
    `local/console/gravorig3/LEIA-ME.md` (fora do git).
    **Decisão do mantenedor (12/11): não adotar ainda; entender o problema antes de tentar outra variante (o ganho de CPU é
    indispensável, principalmente para o Tag Team).** Diagnóstico pelas linhas `picos: tela` dos três ritmos (medianas nos
    quadros fora do ritmo): a GPU acaba no mesmo ponto nos três (0,2 a 0,6 ms depois do prazo); o que muda é quando o quadro
    começa. No controle a gravação é lenta (30,8 ms ocupada), o jogo espera por ela (14,5 ms) e entrega o quadro 49,3 ms antes
    do prazo; no candidato a gravação cai a 17,9 ms, o jogo passa a esperar o vblank (15,8 ms) e entrega 32,8 ms antes, um
    vblank mais tarde. O controle tinha folga por acidente; o candidato tira a folga e os quadros mais pesados da GPU passam do
    prazo. Caminho: dar à cadeia uma antecedência fixa (o jogo começar o quadro com folga garantida, ou o desenho apresentar um
    vblank depois), para a CPU economizada virar margem da GPU. Nada mexido ainda.
    **Sem acrescentar latência (pedido do mantenedor, 12/11):** a cadeia é em série (jogo, gravação, desenho, GPU) e soma
    33,2 ms para 32,8 de orçamento. Opções levantadas (análise só de leitura): (1) medir antes: quanto dos 7,6 ms de CPU do
    desenho da classe `vu0` (75% do `frame_end`; a GPU fica 2,4 ms esperando a CPU nessa classe) é o D3D bloqueado, e se a
    gravação lendo cedo veria dado instável (`BT3_GS_RACE`); (2) refazer os lotes (`BT3_GS_LOTES`, plano F5/08, seções 38 a
    41: falharam em 30/10 por serializar as duas threads, correção escrita e nunca testada), 4 a 8 ms; (3) baratear o envio
    dos lutadores (buffers de comando do XDK, `BeginCommandBuffer`), 1 a 3 ms e cresce com o Tag Team; (4) a gravação
    começar durante a montagem do quadro pelo jogo, 5 a 8 ms, o mais invasivo.
    **Medida no console (12/11, build de perfil `BT3_PERFIL_CADEIA`, `BT3_CADEIA_CPU=7055,7175`, candidato):** a CPU do
    desenho dos lutadores (classe `vu0`) são **2.093 desenhos por quadro**, num duelo de dois; nenhuma etapa domina (preparo
    3,2 ms, a chamada que desenha 1,75 ms a 0,8 µs cada, estado 1,64 ms em 17.607 chamadas, constantes 1,0 ms em 4.083), e a
    chamada que desenha não mostra bloqueio do D3D. O custo é a quantidade de desenhos. Os buffers de comando (opção 3) rendem
    pouco; a alavanca maior é **juntar desenhos seguidos dos lutadores com o mesmo estado** (cada vértice com o índice das suas
    constantes, o shader buscando por ele), que escala com o Tag Team, seguida dos lotes refeitos. Log em
    `local/console/gravorig3-perfil/` (fora do git).
    **Análise de leitura do juntar desenhos (12/11):** a gravação já funde desenhos seguidos idênticos (`vu_fecho`,
    `same_state_vu`); os 2.093 restantes trocam de textura em ~95% dos casos (2.044 `SetTexture`, 2.012 samplers, ~2.050
    uniformes por quadro), então juntar por estado rende pouco sem trocar a textura por vértice (atlas, vários samplers ou
    reordenar, todos com risco de imagem). Opções em ordem: (1) filtro por campo do sampler e do blend e tirar as constantes
    c14/c15 do tamanho de textura dos desenhos que não usam o afiado, ~1 ms, risco baixo; (2) medir se as texturas se
    alternam numa janela curta; (3) os lotes refeitos, 4 a 8 ms; (4) juntar com `vfetch` (exemplos no XDK) e textura por
    vértice, só se a medida (2) mostrar alternância.
    **Filtro de estado medido no console (13/11, `a82dcf38`, `local/console/estado-perfil` e `estado-normal`):** a imagem
    não muda (as 30 capturas da rodada A idênticas byte a byte às da build sem o filtro, `4bc1cd9e`; as 30 distintas entre
    si e com conteúdo); o quadro da luta cai 0,48 ms (15,03 para 14,55 ms de CPU da cadeia, média de 121 quadros), quase
    todo nas chamadas de estado (17,6 mil para 11,8 mil por quadro, 1,64 para 1,08 ms). **A alternância das texturas dos
    lutadores:** dos 2093 desenhos por quadro, a textura é a mesma do anterior em 5,2%, a do penúltimo em 78,3%, entre as
    4 últimas em 8,6%, entre as 8 em 5,9%, nova em 2,0%: os lutadores alternam entre duas texturas (A, B, A, B). Juntar
    desenhos por textura numa janela curta volta a ser candidato; falta saber o que são A e B e se a ordem entre eles
    pode mudar.
    **O par A/B (13/11, leitura):** A é a textura de cada parte do lutador e B a rampa do toon da mesma parte, desenhada
    em seguida subtraindo do que A pintou (contexto 2 do GS). A ordem A, B da mesma parte importa, então reordenar todos
    os A antes dos B muda a imagem; os desenhos iguais seguidos já se juntam (`vu_fecho`), e o que impede o resto são as
    matrizes de cada parte. Candidato novo: A e B da mesma parte num desenho só, com um shader de duas texturas que faz
    a subtração (mesma geometria e mesmas matrizes); cortaria ~metade dos 2093 desenhos (~4 a 5 ms). Riscos: B cobrir
    pixels diferentes de A (costuras, a cabeça, os ramos de profundidade); prova pelas 30 capturas idênticas.
    **Fusão A+B no console (13/11, `gravacao-origem2` `89d18563`, chave `BT3_TOON_UNICO`):** o autoteste da GPU passou
    (65536 pares, nenhum byte diferente); 560 pares fundidos por quadro, nenhum recusado; a CPU da cadeia caiu de 14,55
    para 7,91 ms por quadro (desenhos dos lutadores de 2093 para 1117). Imagem: 24 das 30 capturas idênticas às do
    filtro de estado; as 6 outras diferem em 14 pixels isolados no total (1 a 7 por captura, diferença de 5 a 42),
    o empate exato de profundidade entre dois triângulos da mesma parte (a sequência escurece duas vezes, a fusão uma).
    **Decisão do mantenedor: aceita por enquanto, com a anotação de tentar eliminar sem perder o ganho** (ideias: tratar
    o empate no shader com a profundidade de A, ou fundir só os pares sem triângulos sobrepostos na mesma parte).
    Falta medir no Tag Team e na tela dividida, onde está o ganho que importa.
    **Os 14 pixels da fusão estudados (13/11, só leitura):** todos mais claros com a fusão (+1 a +42), em bordas de
    contraste forte; em 9 deles o valor da fusão é o de um vizinho na referência (a referência tem um pontinho escuro).
    Causa confirmada: empate exato do z quantizado em 24 bits entre dois triângulos da mesma parte (culling desligado),
    onde a sequência subtrai a rampa uma vez por triângulo empatado. Nenhuma saída exata numa passada: o shader não lê o
    alvo (EDRAM sem resolve); detectar o empate na CPU pede transformar e rasterizar os vértices com pele (mais caro que
    o ganho); e nenhum estado de profundidade, stencil ou mistura separa "passou por empate" de "passou por z maior"
    numa passada só (isso exige dois testes, ou seja, as duas passadas originais). Os empates vêm da quantização do
    Xenos, não do jogo: o GS do PS2 interpola z em ponto fixo e empata em outros pixels. Recomendação: aceitar.
29. **BT4: a luta trava numa técnica por falta de memória de textura** (console, 12/11/2026, build `bt4-etapas34`
    `2ec1e4ea`, ambiente `bt4menu`, Gogeta Blue contra Goku Black SSJ, no golpe do meteoro): no quadro 13794 o golpe
    pediu de uma vez texturas e alvos grandes; o `gs_d3d` descartou mais de 700 texturas (uns 63 MB), ficou com 29 MB
    livres (piso 32), 90 MB pendentes e 118 protegidas, devolveu 20 texturas brancas e, no pedido de um alvo de 896x672,
    esperou a GPU e nunca voltou (o vigia registra a thread do jogo parada a partir dali; saída pela Guide). Dois
    defeitos: a demanda das técnicas do BT4 passa do teto de textura do 360, e o backend trava em vez de seguir quando a
    memória acaba. Log em `local/console/bt4e34/logs/bt4menu_bt3xbx.log` (fora do git). Bloqueia a release com BT4.
    **Segundo travamento** (ambiente `bt4equipe`, luta em equipe com tela dividida, no agarrão): a thread do jogo parou
    sem nenhuma pressão de memória. Nos dois casos ela parou logo depois da primeira vibração da luta (o primeiro
    impacto pesado); a chamada da vibração voltou normal (`XInputSetState 0`, a linha é escrita depois dela), e no BT3
    (`bt3controle`) o primeiro impacto passou. O vigia diz que a thread do jogo parou, mas não onde: próximo passo, o
    vigia registrar o `Iar` e o `Lr` da thread do jogo parada (resolvidos pelo `.map`), e repetir o agarrão em equipe,
    que reproduziu. **Vibração descartada** (12/11, terceira abertura): com a vibração desligada nas opções, o mesmo
    agarrão em equipe travou igual, sem nenhuma linha de vibração e sem pressão de memória. O agarrão em equipe trava
    sempre que tentado (2 de 2); a falta de memória do primeiro caso pode ser outro defeito no mesmo golpe.
    O mantenedor duvida da hipótese da memória: o golpe final do Gogeta Blue passou sem travar na `bt4complemento`,
    e o agarrão, que trava, não é um golpe pesado. A thread do jogo presa na lógica do golpe é mais provável.
    **Diagnóstico pronto (13/11, `bt4-integracao` `205dd734`, `local/console/bt4diag`):** o amostrador (`BT3_AMOSTRA`)
    já lia o `Iar` e o `Lr` da thread do jogo pelo KTHREAD e despejava o histograma numa trava; agora ele escreve também
    uma linha "amostra: trava crua" com o `Iar`, o `Lr` e os retornos, e `amostra_perfil.py trava LOG MAPA` resolve cada
    endereço pelo `.map` (o commit também no `dev`). Ambiente `environment_bt4trava.txt`: o da `bt4equipe` com
    `BT3_AMOSTRA=1000`; repetir o agarrão em equipe.
    **Achado no console (13/11, `bt4-integracao`):** o amostrador pegou a thread do jogo três vezes no mesmo ponto,
    `BtlStage_FindZone` pelo `StgCol_MoveFighter`. O `StgCol_SplitStep` converte distância / (raio / 2) para inteiro, e
    fora da escala o x86 dá 0x80000000 (um passo) e o PowerPC satura em 0x7FFFFFFF (2 bilhões de passos). Corrigido
    seguindo o PC (`7d0d55d0`); com ele o agarrão não prende mais ali, mas as duas vistas ficam cinzas e o jogo trava
    adiante, no `Mathf_WrapAngle` (um ângulo enorme que somar 2π não muda). **A causa de verdade:** o diário registrou o
    salto do lutador com distância 1,84467e19, que é 2^64 (um inteiro de 64 bits valendo -1 convertido para float), e
    outro de 3,08e15. Próximo passo: achar no agarrão em equipe de onde vem esse valor no 360 (no PC ele não aparece).
    **Causa achada no código (13/11, `d58fe3c4`):** não é inteiro de 64 bits. O `retarget_height` (`src/battle/bobj_a.c`)
    lê no BT4 a altura do esqueleto como float em +0x74 da parte 3 do modelo, e o conversor do 360 deixa essa faixa como
    bytes (`port/x360/conv/personagem.c`, `modelo_versao`): lida direto, a altura sai absurda (1,05 vira 2,7e23), e a
    escala do retarget da vítima, que toca a animação do atacante no agarrão (`BtlObjAnim_PlayFrom`), leva o par a
    posições que saturam em FLT_MAX (o 1,84467e19 do diário é a raiz de FLT_MAX). Corrigido lendo os bytes
    little-endian sob `PORT_BIG_ENDIAN` (a outra forma, trocar no conversor, pede ISO nova; as duas juntas se anulam).
    As primeiras 20 escalas do retarget vão ao diário ("retarget:"). Previsão a conferir: sem a correção, o agarrão
    também quebraria no 1x1 entre personagens diferentes do BT4.
    **Correção levada ao conversor (13/11, `2508778a`, decisão do mantenedor: dados certos na fonte):** uma varredura
    das leituras de dados do disco no código só do BT4 e do mod contra as marcas do conversor achou dois campos: a
    altura do esqueleto (+0x74 do modelo B14, agora `Conv_U32` em `modelo_versao`) e o destino da troca de cenário (um
    byte em +0xD do registro env da entrada 2 do cenário B14, que era trocado como parte da palavra de +0xC; agora
    bytes no B14, em `registro2`). O contorno do `bobj_a.c` saiu (a leitura volta a ser a do PC). Vale para o
    `convert_iso` e para os mods no console; pede gerar a imagem do BT4 de novo. Fora da varredura: rede e menus do mod,
    acessibilidade, painéis, `stage_scale.cpp` além de uma amostra, e acesso por campo de struct mal declarado.
    **Aprovado no console (13/11, imagem nova do BT4 com o conversor `2508778a`, build `d955876f`):** o agarrão em
    equipe não trava nem leva as vistas ao cinza; as escalas do retarget no diário saem 0,8 e nenhuma linha de colisão
    fora da escala.
    **O primeiro travamento (o meteoro) revisto pelo código (13/11):** o backend não trava quando a memória acaba. No
    log `bt4menu` a gravação estava ociosa (`gGsThreadEstado` 1), a espera da pressão (teto de 100 ms) tinha terminado e
    o quadro 13794 foi entregue e apresentado; a GPU só é esperada pela dona do dispositivo e por trabalho já enviado.
    As brancas são o caminho degradado previsto (o descartado só vira memória livre depois que o retrato do quadro passa
    pela GPU); o `bt3controle` teve a mesma crise num quadro e se recuperou no seguinte. Quem parou foi a thread do jogo,
    com a mesma assinatura do agarrão: muito provavelmente o mesmo retarget (o meteoro é um 1x1 entre personagens
    diferentes do BT4), já corrigido. A frase "o backend trava em vez de seguir" não vale. Para o console:
    `local/console/bt4hud/environment_meteoro.txt` (o golpe, com o amostrador) e `environment_pressao.txt`
    (`BT3_MEM_PISO_MB=48`, a falta forçada: tem de seguir com brancas e sem vigia).
    **Meteoro e pressão aprovados no console (13/11, `4150e4d0`):** o meteoro do Gogeta Blue contra o Goku Black passou
    sem vigia (retarget 1,02), com 17 pressões e 16 brancas de um quadro que o mantenedor não notou; com
    `BT3_MEM_PISO_MB=48`, 195 pressões e 40 brancas, sem trava. O mantenedor achou a rodada do meteoro lenta e o mapa
    pesado: teste depois de juntar as correções e as otimizações.
30. **Menu do Tag Team no 360: tradução incompleta e nome de botão do PS2** (console, 12/11/2026, `bt4equipe`): parte
    dos textos do menu do mod não está traduzida, e a página pede "Cross" (nome do botão do PS2) em vez do botão do
    controle do Xbox. Os nomes de botão no 360 seguem a tabela do port (X do jogo = A, círculo = B, quadrado = X,
    triângulo = Y, Select = Back).
    **Leitura do código (13/11):** os textos do mod passam pelo `Port_TagText` (`port/src/gs/tag_text.c`), que só tem a
    tabela em espanhol (`tag_text_es.inc`); com o menu do jogo em outra língua, o mod fica em inglês, e várias linhas nem
    passam por ele (literais em `tag_setup.c`, `tag_tournament.c`, `tag_lobby_menu.c`). Os nomes de botão do PS2
    ("Cross", "Triangle", "Square", "Circle", "Select") são literais nessas mesmas linhas e nas opções do `tag_hud.cpp`.
    Caminho proposto: uma troca dos nomes de botão no 360 num ponto só (no desenho do texto do mod), pela tabela do port.
    **Decisão do mantenedor (13/11): o mod fica todo em inglês.** Feito no `bt4-integracao`: os nomes de botão do PS2
    trocados pelos do controle do Xbox no `Port_LocalText` e nos valores das opções (`d261d517`; "Select" só vira Back
    quando é o botão de um par), e os textos que o 360 tinha em português trocados pelos do PC (`ed7c0539`). Junto saíram
    dois defeitos: a entrada "CPU Only" mostrava "Voltar" (o `TAG_LABEL_CPU` é o 9, o mesmo do último "Back" da lista
    base) e as entradas dos desafios e dos torneios mostravam todas "Selecionar". Build em `local/console/bt4diag`;
    falta conferir no console.
31. **HUD da luta em equipe com tela dividida** (console, 12/11/2026, `bt4equipe`): cada vista desenha um HUD diferente,
    quatro barras de vida no total. O mantenedor achou estranho; conferir contra o Tag Team de PC se é o desenho
    pretendido (cada metade com as barras da sua luta) ou duplicação.
    **Resolvida sem mudança (mantenedor, 12/11):** os HUDs a mais fazem sentido no Tag Team com mais lutadores; nada a fazer.
39. **Tag Team em quatro vistas: as duas vistas de baixo sem nenhum lutador** (console, 13/11/2026, `cpu_base_equipe` e
    `cpu_otim_equipe`, capturas em `local/console/bt4otim-normal/logs/capturas/shq4otim`): a arena e o HUD aparecem, os
    modelos não, nem o do próprio jogador; nenhuma pressão de memória nem desenho pulado. Nunca testado antes (só duas
    vistas). E o ritmo com quatro vistas: ~73 ms por quadro (jogo e gravação ~52, desenho ~21), igual com e sem o
    filtro e a fusão: o gargalo é a gravação (a VU1 de cada vista na CPU), não o desenho.
    **Causa achada no código (13/11, `bt4-vistas` `f40a8d0c`):** o buffer de vértices da VU1 do modo direto
    (`BT3_VU_VERTS` = 98304) enche, e `GsGpu_DrawVu0`/`Vu4`/`Vu6` (`port/src/gs/gs_draw.c`) voltam calados sem desenhar,
    antes do backend (por isso o "0 pulados" do `gs_d3d`); o estágio das quatro vistas vem primeiro e os lutadores vista
    por vista, então as de baixo perdem os lutadores. O commit conta esses cortes no diário; o ambiente
    `local/console/bt4memvistas/environment_q4_memvistas.txt` dobra o buffer para a prova. **A gravação em quatro
    vistas (13/11, `bt4-grav` `fd6a66e0`, só leitura dos logs):** gravação ocupada ~70 ms por quadro (o gargalo), o jogo
    ~50 ms de trabalho próprio, o desenho ~20; toda a VU1 já roda no shader (a hipótese da VU emulada na CPU caiu); o
    peso é o volume (~5 mil desenhos, 13 mil lotes, a cópia dos vértices, 1069 envios ao GS por quadro). Meta realista
    sem cortes visuais: 20 a 25 quadros por segundo. Build de medida com o amostrador nas duas threads em
    `local/console/bt4grav/`. **Em curso (decisão do mantenedor):** os vértices de cada lote uma vez por quadro,
    reaproveitados entre as vistas (`bt4-vertuni`, chave `BT3_VISTAS_UNICO`), que também tira o estouro do buffer.
    **Sessão com o roteiro tag_q4 (13/11, `bt4-consolidado` d81dc8a3; logs em `local/console/bt4cons/logs`):** com o
    buffer da VU1 sem corte (262144) os lutadores aparecem nas quatro vistas (o quadro mais pesado pede 209.496
    vértices). Com `BT3_VISTAS_UNICO=1` no buffer de 98304: o maior quadro grava 35.643 vértices (-83%), nenhum corte,
    ~15 mil de ~18,7 mil lotes reaproveitados por quadro; as 60 capturas idênticas byte a byte às da referência sem
    corte (59 distintas); a conferência total, 909.597 reaproveitamentos e 0 divergências. Os desenhos (12.288) e as
    constantes (12.246) bateram no teto do primeiro corte de memória e voltaram ao tamanho de antes (d81dc8a3).
    Perfil do `q4_grav` (78,8 ms por quadro): o jogo, 35 ms em `Battle_DrawSplit` e 26 esperando; a gravação, 72 ms
    ocupada, com ~24 ms no envio de texturas (`envio_faixa32`, `memcpy`, `Gs_PageHash`), 33 ms nos lotes da VU1 e
    2,75 ms no `Port_GetEnv` (corrigido em 12d6492d). Decisão do mantenedor: atualizar as vistas em turnos (em curso,
    `bt4-turnos`, chave `BT3_VISTAS_TURNO`).
    **Vistas por turno aprovadas e envio igual sem ganho (console, 13/11 noite, `bt4-consolidado` d2a65b09, roteiro
    tag_q4):** com `BT3_VISTAS_TURNO=1`, 2 de 4 vistas desenhadas por quadro, 60 de 60 quadros revezados, 0 repostas sem
    imagem; o quadro da luta (mediana do "jogo" nos picos) caiu de 87,7 ms para 50,2 ms (de ~11 para ~20 quadros por
    segundo). O mantenedor achou as vistas mais cortadas, mas o jogo mais fluido, e aprovou o corte. Com
    `BT3_ENVIO_IGUAL=1` as capturas saíram idênticas, mas só 18 de ~1.300 envios por quadro foram pulados: 1.269 caem
    num destino reescrito desde a vez anterior (o jogo reveza texturas no mesmo lugar da VRAM a cada vista), então o
    ganho é nulo. Próximo candidato para os ~24 ms do envio: reconhecer a textura pela origem na memória do jogo, sem
    refazer o hash da página (candidato 3 de 08-gravacao.md).
    **Arena pesada no 1x1 do BT4 (console, 13/11, rodada livre, `livre1`):** o quadro da luta ficou entre 35 e 51 ms
    (picos até 114) com a gravação ~40 ms ocupada; a arena (a mesma da rodada do meteoro: números idênticos) manda ~5.700
    lotes da VU1 de cenário por quadro e até 48 mil vértices, contra ~2.300 a 2.700 lotes e 19 mil vértices da arena do
    duelo do BT3. Candidato: estender o reaproveitamento dos vértices (hoje dentro do quadro) entre quadros, para a
    geometria do cenário que não mudou.
    **Envio pela origem aprovado no console e o perfil de South City (13/11 noite, `bt4-consolidado` 849b6879):** com
    `BT3_ENVIO_ORIGEM=1` (tag_q4), 1.229 de 1.263 hashes de página evitados por quadro, o quadro de 52,3 para 48,3 ms e
    a gravação de 50,1 para 45,7 (a soma da identidade custa ~7 ms: uma mais barata rende mais); as 60 capturas
    idênticas e a conferência total com 74.110 hashes de página e 20.161 de paleta, 0 divergências; a cópia adiada
    pularia ~9,7 MB por quadro (não feita: segurança não provada). No 1x1 em South City (roteiro bt4_duelo_pesado com a
    condição `arena 24`; quadro 48,7 ms), a gravação de ~44 ms: lotes da VU1 23,2 (o cenário, hle_program4, 10,6; os
    lutadores 6,8), `Gs_Gif` 10,6 (primitivas fora da VU1), unpack 5,8 e a decisão do `BT3_VISTAS_UNICO` 3,1 (no 1x1 ele
    reaproveita um terço dos lotes, a medir se compensa). Candidatos: pular inteiro o lote de cenário igual ao do quadro
    anterior (o "nível 2"); o `Gs_Gif` no 1x1; o `BT3_VISTAS_UNICO` só com duas vistas ou mais se perder no 1x1.
32. **Complemento do BT4 no console: a caixa não apareceu, e o diário não mostra leitura nem gravação** (12/11/2026,
    `bt4complemento`, build `2ec1e4ea`): com um `native-bt4-custom.bin` truncado de propósito (o cabeçalho e 100 bytes
    zerados, sem dados do jogo) na raiz de `game:\sv_b4e4bt4menu`, o mantenedor jogou com o Gogeta Blue (personagem do
    BT4) e nada aconteceu; em nenhuma abertura do BT4 o diário registra o complemento lido, e nenhum save do BT4 tem o
    arquivo gravado. Duas hipóteses: o `PortGame_CustomSlot` não foi chamado para um personagem acima de 96, ou o
    `fopen` do 360 não acha o caminho com barras misturadas (`game:\sv_b4e4bt4menu/native-bt4-custom.bin`, de
    `custom_path` em `plat_game.c`) e o trata como ausente (então ele também nunca seria gravado no console, e o
    `3e986921` só vale no emulador). Próximo passo junto com o da pendência 29: uma build com o diário dizendo o caminho, o
    resultado do `fopen` e a gravação do complemento.
    **Leitura do código (13/11):** o `fopen` do 360 (`Port_X360Fopen`) troca as barras, então o caminho não explica. Só
    os menus de equipamento pedem vaga acima de 96 (`src/menu/menu_*.c`, `view_b_b.c`): numa luta comum o complemento
    não é lido, e a gravação do save sai sem ele (`PortGame_SaveCustom` volta sem gravar se nada foi lido). A build
    `205dd734` diz no diário o primeiro pedido de vaga, o caminho, se abriu, e cada gravação. Ambiente
    `environment_bt4complemento2.txt` (o save com o arquivo estragado): entrar na personalização de um personagem do BT4.
    **Resolvida no console (13/11, `bt4complemento2`):** a caixa do complemento corrompido apareceu na seleção da tela
    de personalização (tela 49), no primeiro pedido de uma vaga do BT4 (147), e o jogo voltou ao dashboard. Confirmado
    que só os menus de equipamento leem o complemento.
33. **As cinco recusas do BT4: as receitas de teste não passaram no console** (12/11/2026, `bt4recusas`, build
    `2ec1e4ea`): as arenas carregam, os lutadores pisam e os modelos aparecem normais, mas a técnica 4 do Broly SSJ3 caiu
    com a caixa de queda (`crash.txt`: `C0000005`, leitura de `6B91BA08`). Cadeia pelo `.map`: `DemoCam_Update` (a câmera
    da técnica) → `BtlCam_TraceStage` → `StgCol_TraceSphere` → `StgCol_QueryZone` → `ColMesh_WalkBox` →
    `ColMesh_WalkNode` → `ColNode_TestBox+0x8`, lendo um nó da árvore de colisão do cenário num endereço com lixo na
    metade de cima (`r3`, `r30`, `r31` = `00000001_6B91B9FC`). Logo antes, a imagem abriu `pzs4us2/02209` (a câmera) e
    `pzs4us1/01568` (a arena), os dois por receita de teste. Hipótese: um campo da árvore de colisão da arena que a
    receita do cenário não converte (o andar dos lutadores não usa esse caminho, e a câmera da técnica sim). Pela decisão
    40, as receitas de teste **não** viram normais: a imagem de release continua recusando as cinco. Próximo passo:
    reproduzir na PPC (a técnica 4 do Broly SSJ3 na arena da `01568`, com um roteiro) e achar o campo.
    **Causa achada em 12/11/2026 (branch `bt4-colisao`, `f516c1e2`, no troca):** não era a árvore de colisão (conferida
    nó a nó, toda trocada), e sim a câmera da técnica, `pzs4us2/02209`: o `Conv_Camera` pulava o array de chaves de um
    canal quando o primeiro byte já estava marcado, e os arrays de canais vizinhos se sobrepõem; os canais 2 e 4 ficavam
    em little-endian e, na PPC, a câmera ia a z = -4,6e19. Fora das zonas, o `BtlStage_FindZoneNear` devolve a zona 0; na
    01568 (a arena 46, normal) a zona 0 tem malha no deslocamento 0 (o cabeçalho lido como malha), e a raiz `base - 4` em
    64 bits dá o `r3` do crash (hipótese coerente com os registros; o qemu não cai, a conta dele é de 32 bits). **A receita
    normal tinha o mesmo defeito na `02149`**: as imagens do BT4 geradas antes têm de ser refeitas. Correção: converter
    toda chave declarada; censo das 116678 entradas: só 02149 e 02209 mudam, sem recusa nova; BT3 igual; câmera da técnica
    idêntica entre a x86 e a PPC (704 linhas), zona 0 nunca mais chamada; mutantes acusados. Falta o console (imagem de
    teste regerada, a técnica 4 na arena 46) e levar o branch à integração. Uma guarda no jogo para malha de zona no
    deslocamento 0 não foi aplicada (o PS2 lê igual; esconderia o próximo defeito de dados).
    **Aprovado no console em 12/11/2026, à noite:** com a imagem de teste regerada pelo conversor corrigido e a mesma build
    da queda (`2ec1e4ea`, só a imagem mudou), a técnica 4 do Broly SSJ3 saiu e as lutas foram até o fim nas arenas 46
    (`01568`) e 11 (`01533`), sem queda nem travamento. As arenas 11 e 46 divididas (`01632`, `01667`) não foram jogadas no
    console. A decisão 40 (as receitas de teste viram normais depois do teste do mantenedor) fica com o mantenedor.
    **Luta em equipe dividida (Tag Team, dois controles), 12/11 à noite:** as duas arenas carregaram e as lutas foram até
    o fim, mas o jogo abriu os arquivos normais (`01568`, `01533`), não as variantes divididas (`01632`, `01667`, que são
    `1622 + id`): falta achar o modo que as carrega (o catálogo `plano/F9/05-arenas.md` só dá o endereço do mapeamento,
    SLUS `0x127340..0x127384`) e testá-las. Proposta ao mantenedor: aprovar as três que passaram (`01533`, `01568`,
    `02209`) e manter as duas divididas recusadas até o teste.
    **Duelo 1P contra 2P com a tela dividida** (12/11 à noite, o mantenedor confirmou a tela em duas metades): as lutas
    nas arenas 46 e 11 foram até o fim, e o BT4 abriu de novo os arquivos normais (`01568`, `01533`), não as variantes
    `01632` e `01667`. Nos três modos que usam essas arenas (Duelo, Duelo dividido, equipe do Tag Team) elas nunca foram
    carregadas. As normais são `1522 + id` (46 e 11); as duas "divididas" da lista dão `1622 + id` com 45 e 10, um a menos:
    não se sabe o que são. Ficam recusadas (se um modo ainda não visto as abrir, a recusa aparece clara). A dúvida vai para
    a leitura do executável do BT4 no WSL (o mapeamento em SLUS `0x127340..0x127384`, `plano/F9/05-arenas.md`), sem console.
    **Decisão do mantenedor (13/11):** para a imagem de release do BT4 (hoje só existe a de teste: o imagem_bt4.py recusa
    terminar sem --teste enquanto houver entradas só de teste), as variantes `01632` e `01667` ficam como não usadas
    (copiadas sem conversão); as três aprovadas no console (`01533`, `01568`, `02209`) passam a receitas normais. O
    mantenedor acha que as duas variantes são da campanha: investigar depois.
35. **Texturas que somem e ficam transparentes às vezes** (mantenedor, console, 12/11/2026): visto desde o começo do port,
    em todos os modos, não só no Tag Team. Fica para depois.
34. **Engasgos na seleção de personagens e de arenas: leitura de disco na thread do jogo** (console, 12/11/2026,
    `BT3_PICOS=20`, build `2ec1e4ea`, BT3): cada movimento do cursor lê do disco um arquivo novo de 27 a 60 KB
    (retrato, prévia), e a thread do jogo para esperando. Normalmente a leitura sai em 1 a 2 ms (91 MB/s), mas às vezes
    passa de 60 ms (8 de 24 leituras acima de 20 ms, pior 113,8 ms) e o quadro inteiro espera junto: quadro 2306 com o
    jogo em 116 ms e o `00816.bin` (48 KB) lido em 113,8 ms; 2275 e `00761` em 96 ms; 2437 e `00921` em 90 ms. A gravação
    e a GPU ficaram ociosas nesses quadros. No BT4 os picos são maiores (66 a 196 ms) pelo mesmo caminho. Causa provável
    da lentidão ocasional: a disputa pelo HD com a leitura da música. **Decisão do mantenedor (12/11): opção 1**, ler de
    uma vez os arquivos da grade ao entrar na seleção (uns 8 MB de personagens e 2 a 3 MB de arenas, ~0,3 s na transição de
    tela, nada na abertura do jogo), e o cursor não toca mais o disco. Log em `local/console/picos-menu/` (fora do git).
    **Feito e aprovado no console em 12/11/2026** (`efb7e8c1`, só código do 360: `iso360.c` e `estado360.c`; `BT3_PRECARGA=0`
    volta ao jeito antigo): a entrada na tela 39 lê o bloco 761 a 960 do `pzs3us1` (200 arquivos, 16,6 MB, 324 ms); ao
    mover o cursor, 29 de 29 arquivos vieram da memória e nenhum quadro passou de 40 ms (antes, 8 de 24 leituras acima de
    20 ms, até 114 ms). Custo: a entrada na seleção passou de 366 para 749 ms, uma vez, na transição. Os quadros lentos que
    sobram são das transições (depois de escolher, os modelos e a arena; o começo da luta), fora do cursor. Falta a
    rodada dos roteiros no WSL (x86 contra PPC) e levar ao BT4 (outros caminhos de arquivo, `pzs4us`).
    **BT4 (13/11):** a integração (`75580902`) pré-carregou no BT4 os números do BT3 (`pzs3us1/00761` a `00960`, 1,5 MB,
    nenhuma leitura do cursor servida). No BT4 os retratos são `pzs4us1` 1820 em diante (`CHARSEL_FACE_FILE` 0x71C, 35
    a 60 KB cada; o 02069 é um arquivo de 4 MB que não é retrato) e as arenas 1721 em diante (`CHARSEL_STAGE_FILE`
    0x6B9). O mantenedor não sentiu engasgo na build do BT4; antes de levar a pré-carga, medir: a abertura
    `bt4complemento2` vai com `BT3_PICOS=20` e `BT3_PRECARGA=0`, passando pelos personagens e pelas arenas.
    **Medido no BT4 sem pré-carga (13/11, `bt4complemento2`, `BT3_PICOS=20`, `BT3_PRECARGA=0`):** na tela 39, 16 quadros
    acima de 40 ms e 7 acima de 60 ms, até 140 ms (fora a entrada); na seleção da personalização (tela 49), até 169 ms.
    É o mesmo quadro do BT3 antes da pré-carga; o mantenedor sentiu nas trocas de arena.
    **BT4 aprovado no console (13/11, `bt4-integracao` `a6196dfb`, imagem nova):** a entrada na seleção do modo normal
    pré-carrega `pzs4us1/01721` a `02069` (348 arquivos, 27 MB, 634 ms; a entrada leva 1,3 s uma vez), as 46 leituras
    do cursor vêm da memória e nenhuma do disco; na seleção, 2 quadros acima de 40 ms (antes 16), o pior com o cursor
    70 ms (antes 140). A pré-carga também começa quando a seleção aparece fora da tela 39 (o Tag Team abre a dele na tela
    40, onde ela não rodava); esse caminho ainda não passou pelo console.
36. **O "2D filtering" do upstream (v0.1.37) no 360** (12/11/2026; decisão do mantenedor: fica para depois desta release).
    A configuração `smooth_2d` (`sSmooth2d` em `port/src/gs/gs_draw.c`), ligada por padrão no upstream, manda toda peça 2D
    pelo caminho do retângulo da peça (`misc[3]` negativo), que antes só servia às texturas substituídas. O desenho da 1.1.0
    (`gs_d3d.cpp`) trata esse sinal como substituição: o afiado (`BT3_AFIADO`) amostrava fora do lugar e o estreitamento do
    16:9 só vale no caminho por pixel do GS, então a integração do BT4 saiu com a arte 2D torta, roxa, as logos brancas e os
    menus em 4:3. Achado no console por bisseção (o desenho da build do BT4 corrigia; mipmap, VU0 nativa e tela larga
    descartados; `BT3_AFIADO=0` tirava as cores erradas e deixava os menus em 4:3; `BT3_2D_SMOOTH=0` deixou tudo certo).
    Na `bt4-integracao` (`991e7932`) o padrão no 360 é desligado e `BT3_2D_SMOOTH=1` liga. Falta, no futuro: fazer o
    desenho do 360 entender o caminho novo (o afiado e o 16:9 com `misc[3]` negativo sem substituição) e testar no console.
37. **A base do BT4 (e a integração) começa com 97 MB a menos livres que o `dev`** (console, 12/11/2026): na linha
    `gs_d3d: pronto`, o `dev` (build da pré-carga) tem 314 MB livres e a build do BT4 (`2ec1e4ea`) 217 MB, antes de qualquer
    menu. Os buffers do `gs_draw.c` explicam 15 MB (63 contra 78 MB: o `MAX_VU_UNIFORMS` do upstream passou de 8192 a 32768);
    os outros ~82 MB vêm de reservas da partida da base do BT4/upstream que o diário não separa. Efeito: na luta do BT3, o
    `dev` não teve pressão nenhuma (mínimo 110 MB livres) e a build do BT4 teve 256 pressões e texturas brancas (mínimo 31 MB);
    na integração, com a pré-carga ocupada a luta inteira (a luta roda ainda na tela 39), 551 pressões, 60 texturas brancas
    e 4 alvos sem textura, e o mantenedor viu texturas piscando. A pré-carga agora sai quando a seleção termina (`4f716819`),
    mas a base continua no limite. Próximo passo: o diário registrar a memória livre depois de cada reserva grande da partida
    (a memória do jogo, os buffers do GS, o Tag Team, o som, o leitor), achar os 82 MB e decidir o que encolher no 360 (por
    exemplo o `MAX_VU_UNIFORMS` de volta a 8192 fora das quatro vistas). Pode ter relação com a pendência 29 (o primeiro
    travamento do BT4 foi por falta de memória de textura) e com a 35 (texturas que somem).

    **De onde vêm os 97 MB (13/11, leitura dos diários, dos `.map` e do código, sem console):** a diferença já existe
    antes do init do `gs_d3d` (337 contra 241 MB livres; do init ao `pronto` os dois perdem 23 a 24 MB), e as imagens BT3
    e BT4 da mesma build dão o mesmo número, então é a build. (1) o heap do jogo do BT4 vai até `0x06000000` em vez de
    `0x02000000` (`port/src/plat_mem.c`, `src/sys/heap.c`), 64 MB reservados e comitados de uma vez pelo
    `Port_X360Reserve` (conta pelo código); (2) a RAM de som `SPU_SIZE` de 2 para 16 MB (`port/src/gs/snd_se.c`,
    `include/sys/spu_heap.h`), ~14 MB de .bss; (3) os buffers do `gs_draw.c`, 14,4 MB (medido no diário); (4) outros
    estáticos (`gs_core`, `gs_draw`, `snd_adx`) ~3,3 MB e código ~0,7 MB. Soma ~97 MB. Candidatos a encolher no 360,
    todos dependendo de medir o pico de uso numa luta cheia do BT4 (equipe, quatro vistas) antes de cortar: o heap
    (até 32 a 64 MB, risco alto: lutadores, objetos e os dois DMA de 16 MB moram nele), a RAM de som (8 a 12 MB, risco
    médio: bancos de voz por lutador) e o `MAX_VU_UNIFORMS` fora das quatro vistas (~11 MB, risco médio).38. **O menu do mod como no PC e a tradução dos menus do upstream no 360** (conversa com o mantenedor, 13/11/2026):
    o PC escreve os nomes do Tag Team nas placas do menu principal com a fonte pintada do disco (`port/src/gs/menu_labels.c`:
    lê os arquivos 448 e 449 uma vez, numa thread, recorta as letras e compõe cada nome). No 360 o menu do mod é um painel
    por cima (pendência 27). Trazer o caminho do PC: o `menu_labels.c` na build do 360 (threads do Xbox no lugar de
    `pthread`/`usleep`), a leitura dos dois arquivos pela ISO numa thread de baixa prioridade na abertura, a composição só
    da página aberta (o PC compõe tudo, ~27 MB, que o BT4 não tem: pendência 37), o aviso ao cache de texturas do
    `gs_d3d` quando a placa muda, o `TagMenu_SetPage` do PC e a diferença de 11 linhas no 360 contra 12 no PC. Os textos do
    menu principal que o recorte usa vêm do `menu_translation.c`, que o 360 também não tem: sem ele, o BT3 passa os textos
    originais em inglês direto (o BT4 já os tem no código). Estimativa: 3 a 5 dias e duas ou três sessões de console,
    começando por um protótipo no BT3 medindo memória e tempo de troca de página. **O `menu_translation` (tradução dos
    menus) talvez entre, mas provavelmente depois da primeira release** (mantenedor).

    **Decisão do mantenedor (13/11): atacar.** Primeiro medir o pico de uso de cada reserva (heap do jogo, RAM de som,
    DMA, buffers do desenho, memória livre mínima) numa luta cheia do BT4 (Tag Team em quatro vistas e um 1x1 pesado),
    depois encolher cada uma para o pico mais uma folga, com o risco de cada corte decidido com ele.
    **Picos medidos no console (13/11, `bt4memmed` e `bt4otim-normal`, linhas "memoria: pico"):** Tag Team em quatro
    vistas e 1x1 pesado do BT4. Heap do jogo 68 MB de 93 (maior bloco livre 25 a 48 MB); RAM de som escrita até 2,8 MB
    de 16 (heap de som 3 de 16); DMA 0,9 MB de 16 em cada um dos dois; buffers do desenho ~8 MB de ~39 (vértices 0,4 de
    12,8, VU 4,6 de 12,2, índices 1 de 2, constantes 1,6 de 9,7, desenhos 0,8 de 2,1); livres do sistema no mínimo 36 MB,
    e o 1x1 teve 681 pressões e 20 brancas com esse mínimo. Proposta (2 a 4 vezes o pico): DMA 4 MB cada (+24), RAM
    de som 8 MB (+8), buffers do desenho em ~2 vezes o pico (+~18), heap 85 MB (+8): ~58 MB de volta às texturas.
40. **BT4: o Dragon History cai ao abrir a seleção** (console, 13/11/2026, build `bt4-consolidado` 849b6879, imagem
    nova do BT4, `local/console/bt4cons/logs/sc_grav2_crash.txt`): o roteiro do duelo entrou por engano no Dragon History
    (tela 6; o save reaproveitado deixou o cursor do menu em outro lugar) e o jogo caiu em `Res_RelocateOffsets`
    (`sys_gfxm_b_b`, +0x5c), chamado por `HistSel_Init` (`menu_b_d`, +0x580): leitura em 39AB9868, um ponteiro de
    arquivo relocado errado. Provável dado do modo história do BT4 que o conversor não trata (ou trata mal); o mantenedor
    suspeita que as variantes `01632`/`01667` (pendência 33) são da campanha. Investigar depois: qual arquivo o
    HistSel_Init lê e como o conversor o marca.
    **Causa e correção (13/11, `bt4-dragon-history` 7a635001, junto em `bt4-cenario-n2` 5ca4b0f0):** não é o conversor.
    A tela de seleção de saga (`pzs4us1/00460`, seção 1) tem 40 seções; no B14 as 34 a 40 vêm vazias (apontam para o fim
    do conteúdo) e o executável do BT4 lê só a 33 para as oito sagas (`DBZP.BIN`, 0x33D9E4: `addu $3,$zero,$6`, no BT3
    `addu $3,$16,$6`); o `HistSel_Init` do port seguia o BT3 (`SEL_RES(33 + i)`) e relocava lixo `0E0E0E0E` (base +
    0x0E0E0E0E x 4 = 39AB9868). A x86 e a PPC do WSL caem no mesmo ponto: o PC do upstream tem o mesmo defeito.
    Correção sob `PORT_BIG_ENDIAN`: `SEL_RES(PortGame_IsBT4() ? 33 : 33 + i)` (teste_histsel_bt4.py, três mutantes);
    estender ao upstream fica com o mantenedor. Falta o console: a seleção de saga e a primeira saga.
41. **BT4: a tomada do planeta destruído em South City sem os efeitos de explosão** (mantenedor, console, 13/11/2026):
    em todas as rodadas em South City, na destruição do cenário (o quadro ~10350 do roteiro bt4_duelo_pesado) o planeta
    aparece parado no espaço por ~150 quadros sem nenhum efeito por cima; depois vêm o clarão, a explosão alaranjada e a
    arena com lava. Igual com a fusão do toon, o reaproveitamento dos vértices e os turnos desligados (capturas em
    `local/console/bt4cenario/logs/capturas/shplan2off`): não é das otimizações de 13/11. Próximo passo: o renderizador de
    referência do PC no WSL nos mesmos quadros (se lá aparece, é o backend do 360; se não, o jogo ou a conversão).

