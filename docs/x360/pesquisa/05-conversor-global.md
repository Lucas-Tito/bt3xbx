# Conversão nos leitores para ISOs modificadas

Investigação sobre `conversor-global`, base `8ff03648` da `conversor-dublagens`.
Somente sondas sem janela e documentação. Nenhum caminho do produto foi alterado.
Convenções: **[lido]** no fonte, **[medido]** nas sondas, **[proposto]** ainda sem implementação,
**[estimado]** orçamento que precisa de medição no Xenon. Dados e logs: `~/convglobal/`.

## 1. Parecer e fronteira da proposta

**Recomendo um piloto híbrido, com conversão por recurso no leitor e acessos little-endian
nos dados ambíguos. Desaconselho prometer que qualquer ISO aceita no PS2 passará automaticamente.**
O próprio leitor precisa deixar de depender da ordem nativa, e só mover `Conv_Arquivo` para
`File_LoadSyncEx` conserva todas as regras que falharam nas dublagens. Um carregador conhece
buffer e tamanho; o significado de cada entrada só aparece nos consumidores.

A proposta conserva USA e BT4 no caminho que cada um já tem. Para um mod de dados sobre os
executáveis conhecidos do BT3, arquivos idênticos continuam pré-convertidos e só os diferentes
recebem o tratamento novo. Executável desconhecido, índices inválidos ou formato que exige código
PS2 ausente continuam recusados. Conversão de dados não implementa alterações no executável.
Mesmo o PS2 poder ler além de um recurso, dentro de uma reserva maior, não prova que um acesso
seja válido dentro do arquivo do port. Não restaurar dados da USA nem reparar a ISO para aprovar.

## 2. Inventário dos formatos e pontos

### 2.1 Denominadores e classes [lido]

`conv.c:sFormatos` contém **60 nomes**. `unpacks.py` encontra **82 chamadas de Sprite_Unpack em
62 funções**, com 40 nomes de formato e zero chamadas pendentes; há ainda um local lógico de
`Bpe_Decode` direto em `BtlObjAnim_Load`, com contrapartes condicionais no fonte. Não usar o antigo
número de 77 chamadas como denominador desta árvore.

- **C:** conversão uma vez por carga/materialização do recurso, antes da primeira leitura nativa.
- **C+A:** cabeçalho/tabelas na carga, conteúdos heterogêneos quando o consumidor os identifica.
- **A:** acesso explícito ou materialização tipada no primeiro uso; custo pode ocorrer na partida.
- **B:** bytes ou formato já tratado explicitamente pelo consumidor; sem troca genérica.

Leitura repetida durante a luta não implica conversão repetida. Um vetor tipado convertido e
residente pode ser usado por todos os quadros. Entretanto, o leitor nem sempre percorre a estrutura
inteira ao ligá-la: obter um ponteiro por índice não revela as chaves, a cauda ou todos os emissores.
As classes abaixo dizem onde inserir o tratamento, não que esse tratamento já exista.

### 2.2 Os 20 formatos fora dos conteúdos de Sprite_Unpack [lido/proposto]

| Formato | Carga e leitores concretos | Classe e limite |
|---|---|---|
| `personagem` | `BtlObj_RequestCharaModel`, carga dos slots em `btl_obj.c`; `BObjFile_GetEntry`, `BtlObj_BindTables`, `BtlObjPose_*`, leitores de parâmetros e técnicas | C+A: tabela, modelo, corpo e parâmetros ao ligar; lábios e câmeras por recurso alcançado. O índice seguinte só testa entrada vazia, não delimita o recurso |
| `personagem_anim` | slots de `btl_obj.c`; `BtlObjAnim_Load` em `bobj_a.c` | C no índice/cabeçalhos BPE; B no fluxo comprimido. Cada animação materializada é outro evento |
| `animacao` | `BtlObjAnim_Load`, `Bpe_Decode`, leitores de pose em `bobj_a.c` | C por descompressão; tabela de ossos e chaves compactas com larguras corretas. Não converter quaternion compactado como float |
| `personagem_efeitos` | `BtlScene_GetCharPackEntry`, `BtlScene_GetPackEntry`; `EftEmit_LoadSet`, `EftShotTechMgr_Init`, `EftRushShotMgr_Init` | C+A: tabela na carga; grupos e recursos pelo mesmo percurso do consumidor, incluindo grupos vazios e índices compactos |
| `comum1` | `Common_LoadBoot`/`Common_Reload`; `BtlObj_BindCommonTables`, `AiThink_BindData`, `DemoCam_PlayObjAnim`, leitores de IA/voz | C+A, residente; IA e texturas antes de relocar, câmeras/lábios ao ligar, não reverter ponteiros já escritos |
| `comum2` | `Common_Reload`, `BtlScene_GetCommonEntry`, `EftImpactMgr_Init`, `EftEmit_LoadSet`, famílias `eft_*.c` | C+A, mesmos tipos de efeitos dos slots; não converter entradas sem consumidor conhecido por aparência |
| `comum3` | `Common_Reload`, `Progress_Init`, `MPACK_AT` nos menus de personagem/itens | C: tabelas tipadas de personagem e itens, residentes; contagens dependem do perfil |
| `comum4` | `Common_LoadBoot`, `Font_SetFont`, `FontIcon_Init`, avisos do controle | C+A: cabeçalhos e métricas na ligação; pixels B. Troca de ícones do instalador permanece no legado |
| `hud` | `BtlLoad_StepInitial`, `Hud_Init`, `BtlMenu_Init`, `BtlMenu_GetText`, `HudSprite_*`, `Font_Print*` | C: tabela e folhas antes de relocar; textos u16 por comprimento/terminador, não caracteres de um byte |
| `som` | `Snd_LoadBank`, `Snd_ReloadBank`, `Snd_SetupBank`, `SndHd_GetVagInfo/Max/LoopFlags/LoopBits`; `snd_se.c` | C+A: cabeçalho do jogo pode ser nativo; corpo VAG/HD/SEQ entregue ao emulador continua no contrato PS2. HD possui campos compartilhados entre leitores, separar visões |
| `folha_bpe` | `Load_InitScreen` recebe arquivo e chama `Sprite_Unpack` | C no cabeçalho BPE, B no comprimido; sua saída é `folha` |
| `rosto` | `BtlLoad_StepInitial`, `HudGauge_DrawFace`, `hud_b.c`, `HudTeam_*` | C: cabeçalho, índices e tamanhos; pixels B, marcas de uso são estado nativo |
| `cenario` | `BtlLoad_StepInitial`, `BtlLoad_EndStageSwap`, `StgModel_InitStage`, `BtlStage_Init/Relocate/BindFile`, `ColMesh_SetBase`, `StgModel_Draw`, `DemoCam_PlayStageAnim` | C+A: árvore e colisão antes de relocar; efeitos e câmeras por entrada. Pacotes DMA/VIF exigem contrato separado |
| `transicao` | `BtlLoad_StepStageChange`, `EftBurst_Init/RelocateModel/DrawModel`, `EftCam_Start` | C+A: câmera, modelo cmdl, TexFile. cmdl tem offsets em bytes, TexFile em palavras; cores RG/BA são u16 numéricos |
| `roteiro_luta` | `BtlLoad` estado de carga, `Gsc_LoadFile`, `Gsc_StepTask`, `Gsc_NextCommand`, `Gsc_GetInt/Float/String`, `BtlScript_ScanEvents` | C+A: cabeçalhos e código podem materializar; GSDT tem interpretação por operando. A se aceitar aliases int/string, usar leitor tipado no acesso |
| `textos_luta` | `BtlScript_RequestTextFile/GetText`, comandos de fala e `Font_Print*` | C: tabela na carga, u16 no texto, respeitando o terminador e limite real |
| `labio_luta` | `BtlScript_RequestFile8/GetFile8Entry`, fala em `btl_script.c`, `BObjLip` | C+A: índices na carga; contagem/chaves de cada faixa no primeiro uso; aliases não são recursos disjuntos |
| `menu_pacote` | `File_LoadSync` nos Init; `MPACK_AT` e `Sprite_Unpack` | C no índice externo; C separado para cada conteúdo descomprimido; B no fluxo BPE |
| `menu_bpe` | `BootCard_Init`, `McFlow_Init`, atualizações de retrato, `Sprite_Unpack` | C no cabeçalho; conteúdo segue seu tipo. O contêiner não identifica o tipo da saída |
| `menu_inativo` | nenhuma leitura de conteúdo identificada; cadastro conserva a seção opaca | B; não inventar estrutura para conteúdo sem leitor |

Fontes que sustentam a decomposição: `formatos/personagem.md` seções 3 a 7,
`comuns.md` seções 1.3 e escritas de cada arquivo, `cenario.md` seções 1, 4 e 10,
`historia-luta.md`, `som-e-sprites.md`, `transicao.md`, e os leitores nomeados na tabela.

### 2.3 Os 40 formatos de conteúdo, 82 pontos existentes [lido]

C significa depois da descompressão e antes de `MPACK_AT`, Flash, fonte ou relocação. As peças
comuns são `TexFile`, folhas, Flash, atores de menu, texto u16, listas e tabelas. O conversor
atual conhece o agregado da tela; a proposta deve materializar as peças pelo leitor real,
sem impor o número de seções, enchimento zero ou contagens observadas somente na USA.

| Formato | Chamadas | Leitores após `Sprite_Unpack` | Classe |
|---|---:|---|---|
| `folha` | 1 | `Load_InitScreen` | C |
| `menu_bracket` | 1 | `Bracket_Load` | C |
| `menu_cartao` | 1 | `BootCard_Init` | C |
| `menu_charref` | 1 | `CharRef_Init` | C |
| `menu_dc_lista` | 1 | `DcList_Init` | C |
| `menu_dc_senha` | 1 | `DcPass_Init` | C |
| `menu_dc_topo` | 1 | `DcMenu_Init` | C |
| `menu_discfusion` | 1 | `DiscFusion_Init` | C |
| `menu_duelo` | 1 | `DuelMenu_Init` | C |
| `menu_entrysel` | 1 | `EntrySel_Init` | C |
| `menu_evo_topo` | 1 | `EvoTop_Init` | C |
| `menu_evoz` | 1 | `EvoZ_Load` | C |
| `menu_fundo` | 5 | `CharSel_Init`, `CharSel_UpdateStageLoad`, `EvoZ_Load`, `TeamSel_Init`, `TeamSel_UpdateStageLoad` | C |
| `menu_hist_fundo` | 1 | `HistResult_Init` | C |
| `menu_hist_lista` | 2 | `HistOutro_Init`, `ModeMenu_Init` | C |
| `menu_hist_resultado` | 1 | `HistResult_Init` | C |
| `menu_hist_sagas` | 1 | `HistSel_Init` | C |
| `menu_hist_save` | 1 | `HistSave_Init` | C |
| `menu_logos` | 1 | `FirstRun_Main` | C |
| `menu_loja` | 1 | `Shop_Init` | C |
| `menu_mcflow` | 1 | `McFlow_Init` | C |
| `menu_opcoes` | 1 | `Option_Init` | C |
| `menu_principal` | 1 | `MainMenu_Init` | C |
| `menu_replay` | 1 | `ReplayMenu_Init` | C |
| `menu_saga` | 3 | `HistOutro_Init`, `HistResult_Init`, `ModeMenu_Init` | C |
| `menu_selecao` | 3 | `CharSel_Init`, `TeamSel_Init` | C |
| `menu_shenlong` | 2 | `ShenSave_Init`, `Shen_Init` | C |
| `menu_sim_dia` | 1 | `SimDay_Init` | C |
| `menu_sim_inicio` | 1 | `SimTop_Init` | C |
| `menu_texfile` | 28 | 28 chamadas em 24 funções de atualização de retrato, Treino e torneio; lista integral em `unpacks.py --lista` | C |
| `menu_titulo` | 1 | `Title_Init` | C |
| `menu_tourbg` | 1 | `TourBg_Init` | C |
| `menu_tourmenu` | 1 | `TourMenu_Init` | C |
| `menu_treino` | 1 | `Train_Init` | C |
| `menu_ub_cursos` | 1 | `UbzSel_Init` | C |
| `menu_ub_menu` | 1 | `UbMenu_Init` | C |
| `menu_ub_ranking` | 1 | `UbRank_Init` | C |
| `menu_ub_resultado` | 4 | `MisResult_Init`, `SimResult_Init`, `SurvResult_Init`, `UbResult_Init` | C |
| `menu_ub_selecao` | 2 | `MisSel_Init`, `SurvSel_Init` | C |
| `menu_ubsel` | 2 | `SoloSel_Init`, `UbTeamSel_Init` | C |

A classe C da tabela é do conteúdo CPU da tela. Pacotes de imagem e VIF internos continuam
com o tratamento de hardware da seção 3. Os três pontos de `menu_saga` podem ler textos/falas
ao longo da tela; ainda é possível converter a tabela e os textos uma vez, preservando a
identidade dos aliases. `menu_texfile` reúne 28 chamadas em 24 funções distintas.

`MPACK_AT` é uma macro, não uma função interceptável. Em `include/menu/menu_a.h` lê
`((u32 *)pack)[n]` e limpa os dois bits baixos. `BObjFile_GetEntry` compara dois índices e
retorna `base + (indice & ~3)`. `BtlScene_GetPackEntry` lê o índice; sua função `Size` lê a
diferença. Há também acessos `file[n]` diretos. Interceptar só essas três interfaces deixa
consumidores de estruturas sem proteção. `File_LoadSyncEx` e `File_UpdateRequests` são os
dois caminhos de preenchimento; ambos precisam propagar tamanho, perfil e estado do buffer.

### 2.4 Extensões BT4 [lido, sem tocar no branch]

Referência congelada para esta pesquisa: `troca/bt4-tagteam` em
`d5c36476512869c8e0fce11a44e591b664864d5c`. A tabela `sFormatos` nessa referência continua
com os mesmos 60 nomes. Isso não significa cobertura BT4: o cadastro de nomes não descreve
seu índice físico nem seus leitores novos.

| Família BT4 | Leitor/importador | Tratamento a preservar e risco para um caminho global futuro |
|---|---|---|
| Quatro volumes de setores e índice u16 em DBZ4 | `extract_bt4.py`, `plat_game.c:PortGame_Partition/FileIndex` | índice em DBZ4, não cabeçalho AFS; preservar o importador do perfil |
| Tabelas dos executáveis e overlay | `native_tables.py`, receitas `native_table_recipes.json`, carga `.dat` | normalização específica a partir de SLUS_219.78, DBZ4 e DBZP; não tentar inferir por conversão dos recursos |
| Elenco, trajes, nomes e metadados | `plat_game.c:init`, `PortGame_Model`, `PortGame_*`, `native-roster.tsv` | 250 personagens, 99 cenários; cabeçalhos lidos com u32 little-endian explícito em vários pontos; arquivo de nomes é texto |
| Modelos e pacotes de combate | `PortGame_RepairModelBody`, ligação normal de modelos/efeitos | mesmo conjunto de famílias com dimensões novas; reparo de dois modelos de tamanho específico pertence ao perfil BT4, não ao algoritmo global |
| Animações maiores e trilhas inválidas | `PortGame_AnimationBuffer/Capacity/CheckAnimation`, `BtlObjAnim_Load`, `ChrView_StepLoad` | validação little-endian antes da conversão; armazenamento separado até 64 KiB por camada; reparo do perfil não pode receber um buffer já invertido |
| Cenários ampliados, escala e correções | `gs/stage_scale.cpp:Plan`, `Port_Stage*`, ligação de cenário | C+A, validação C++ e leituras memcpy de 2/4 bytes têm ordem implícita; preservar adaptação em andamento, sem aplicar swap genérico sobre as escritas do plano |
| Música/filmes e save extra de equipamento | `PortGame_MusicFile`, importador, `PortGame_SaveCustom` | fluxos B; `BT4CUST1` e cartão são persistência própria, não arquivo cru da ISO |

O documento F9/02 dessa referência diz que a etapa 4 ainda deverá fornecer marcador,
tabelas normalizadas e quatro pacotes ao leitor do 360. Não há conversão integral BT4 aprovada
nesta pesquisa, nem se substitui o perfil por uma suposição de compatibilidade com o BT3.

## 3. Onde a troca única no buffer não resolve [lido/proposto]

| Obstáculo | Evidência | Saída proposta |
|---|---|---|
| DMA, VIF e GIF misturam comando, endereço e carga útil | `gs_core.c:run_chain`, `GsVu1_Unpack`, pacotes de modelos e imagem | manter fluxo PS2 little-endian e decodificar no intérprete, ou gerar uma cópia nativa por cadeia na carga. Nunca inverter tudo em u32 sem distinguir V4-8, V4-16, V4-32 e dados empacotados |
| Microcódigo e dados da VU | `gs_vu1.c`, binários da VU e decodificador dos comandos | manter a representação do contrato da VU; produzir valores nativos na fronteira do emulador. Endereços/etiquetas da cadeia e componentes do vetor são tipos diferentes |
| Paleta, pixels, ADPCM, ADX e MPEG/PSS | `Conv_PacoteImagem`, `snd_se.c`, `snd_adx.c`, `filme360.c` | pixels/fluxos opacos B; ADX tem cabeçalhos big-endian já lidos explicitamente. Preservar os decodificadores e o upload de textura existentes |
| HD/SEQ do SPU e RPC | `Snd_SetupBank`, `SndHd_*`, `snd_se.c` | separar descritor CPU do corpo entregue ao emulador; a fila RPC criada pelo jogo já é nativa. Não trocar essa fila como se viesse do disco |
| Relocações substituem números por ponteiros | `Res_RelocateOffsets`, `BtlStage_Relocate`, `DemoCam_FixupAnim`, `AiThink_BindData`, cmdl | converter antes de relocar, ou criar descrição nativa separada; registrar estado por recurso e geração do buffer. Recarregar no mesmo endereço inicia nova geração |
| O jogo escreve estado no arquivo | `StgModel_Draw` altera `cur`, `DemoCam_FixupAnim` limpa `needsFixup`, listas de música e marcas do HUD | depois da materialização o recurso é nativo e mutável; proibir nova conversão. Um modo cru precisa traduzir também as escritas, ou mover esse estado para um descritor nativo |
| Leituras de 4 bytes sobre campos de 2, bytes sobre palavras e unions | rastreio/conflitos, `gsc.c`, `PS2_LOW`, grupos do Flash e malhas | não existe uma permutação única que conserve as duas interpretações. Usar `LerLE16/LerLE32` sobre origem crua, ou substituir a leitura larga por composição dos campos nativos. O rastreio nomeia o consumidor que precisa da correção |
| Deslocamentos em unidades diferentes | `BObjFile_GetEntry`, `Res_RelocateOffsets`, cmdl e `BtlScene_GetPackEntry` | conservar unidade e máscara de cada leitor. Não transformar uma tabela de índices em sequência de comprimentos obrigatórios |
| Aliases e recursos sobrepostos | lábios r16, índices compactos r13, recursos de emissores vazios r15 | acesso explícito não depende do fim no índice seguinte. Materialização precisa de identidade por intervalo/tipo, preservar contagens cruas antes de qualquer escrita e impedir dupla inversão |
| Campo sem contagem completa no Init | efeitos e câmera ligados sob demanda durante combate | validar o recurso usando tamanho do arquivo e tipo no primeiro uso; cachear materialização. Se falhar, recusar com arquivo, offset e leitor, sem completar com dados da USA |

Os consertos de layout e `PS2_LOW/PS2_PKT64` existentes continuam necessários para as estruturas
criadas pelo jogo. Um caminho de dados crus não corrige automaticamente bitfields e unions nativas.

## 4. Detecção automática e convivência [lido/proposto]

### 4.1 O que existe

A USA integral escolhe a receita v4 por tamanho e SHA256 (`iso_conv.c`).
`iso_imagem.c:IsoImagem_Igual` compara nome lógico, tamanho e SHA256 com as **3.366 entradas**
do `iso_originais.h`, não com todas as partições da ISO. Executáveis e SYSTEM.CNF têm
verificações próprias. Na base deste estudo, uma ISO modificada usa selo v5 e ainda precisa
passar por todos os conversores de formato. Falhar no conversor hoje é recusa, não acionamento
de um caminho global existente.

**[medido]** A comparação das extrações com o catálogo, sem escrever nas ISOs:

| ISO | Iguais ao catálogo USA | Diferentes/ausentes | Referências |
|---|---:|---:|---:|
| USA | 3.366 | 0 | 3.366 |
| Latino | 2.111 | 1.255 | 3.366 |
| BR BETA2 | 1.841 | 1.525 | 3.366 |

`~/convglobal/identidade.py` e `identidade.json` preservam o cálculo. Isso mede os recursos
catalogados, não a proporção de tempo poupado; um arquivo comum grande pesa mais que muitos
arquivos pequenos. Hash igual em ID diferente não autoriza conversão por outro tipo.

O importador BT4 da referência reconhece **a tupla de três SHA256 completos**, de SLUS_219.78,
DBZ4.BIN e DBZP.BIN; aceita B14 Rev2 inglês e espanhol. `native-disc.json` com `game=bt4` e
`revision=b14-rev2` comunica o resultado à camada nativa. O marcador sozinho não autentica o
conteúdo. Nome da ISO, nome do executável ou assinatura de quatro bytes não são identificação.

### 4.2 Decisão proposta

1. Autenticar primeiro a família do executável e os índices físicos. Executável desconhecido
   continua fora do escopo. Não encaminhar uma ISO corrompida ao caminho global só porque falhou
   uma leitura, um hash de saída ou uma validação de limites.
2. USA integral exata: receita e saída atuais, sem chamar qualquer protótipo novo. BT4 reconhecido:
   seu perfil em integração, sem passar por heurística BT3 nem redirecionar seus arquivos para a USA.
3. Executáveis BT3 conhecidos com dados modificados: comparar **cada recurso** com o catálogo
   do mesmo perfil/ID/tipo. Igual: saída da receita legada. Diferente: conservar cru e marcar para
   o leitor novo. Um fluxo só de bytes permanece fluxo, mesmo modificado.
4. Novo código/modificação de programa, índice fora do arquivo ou recurso que o leitor não consegue
   limitar: aviso de incompatibilidade específico, não tentativa de continuar com dados parciais.

Granularidade recomendada: **arquivo lógico**. Evita alterar os recursos idênticos e evita que um
pacote com seções convertidas e cruas exija um manifesto por campo. Quando uma única seção muda,
o primeiro piloto trata o pacote inteiro como cru. Uma otimização por seção pode vir depois,
com hashes e estado próprios; não é requisito para provar o desenho.

### 4.3 Contrato entre instalador e carregador

`bt3-x360.idx` atual descreve divisão física em partes de um arquivo lógico de 64 bits, tamanho,
limite e hash. **Não possui o estado de conversão de cada recurso.** O selo v4/v5 também não
resolve isso por arquivo. Não reutilizar bits desse índice sem uma versão nova validada.

Proponho um manifesto semântico novo, exclusivo da instalação híbrida, com:

- versão de esquema/receita, perfil autenticado, hash da origem e do conjunto de saída;
- partição e índice lógicos, posição física de 64 bits, tamanho e hash do recurso armazenado;
- estado inequívoco `LEGADO_BE`, `CRU_LE` ou `OPACO`, e tipo/contrato do recurso;
- hash/versão do catálogo que fundamentou a escolha. Rejeitar duplicatas, intervalos sobrepostos,
  enumeração desconhecida, alteração do manifesto e mistura de partes de instalações diferentes.

`IsoArq` propaga esse estado em `Iso_Abrir`/`Iso_DeArquivo` até o buffer do `File_Request` ou
`File_LoadSyncEx`. O buffer leva tamanho, perfil e geração. Uma descompressão herda a origem,
mas ganha um novo intervalo e estado: BPE legado tem cabeçalho nativo e, nos menus v4, conteúdo
já convertido; BPE cru tem cabeçalho LE e saída crua. Folhas/animações legadas ainda usam seus
ganchos atuais. A distinção precisa chegar **antes de Bpe_Decode e de Port_UnpackBefore**, não
só ao gancho depois da descompressão. Dupla inversão seria corrupção.

Descritores de sub-recursos separam `cru`, `nativo` e `relocado`. Não usar apenas um mapa de
endereços absolutos: heap reaproveitado, alias, troca de personagem e recarga de cenário exigem
geração e identidade da origem. O despacho ocorre no carregamento/ligação; não fazer busca no
manifesto nem SHA256 a cada acesso de vértice. Instalação confere hashes uma vez e publica
manifesto/partes somente depois da releitura integral, pelo protocolo de temporários já usado.

### 4.4 Aviso e garantia de identidade

Proposta de aviso para o Lucas aprovar, sem alterar frase pública nesta investigação:

> Esta ISO tem arquivos modificados fora dos perfis verificados. Esses arquivos serão lidos pelo
> caminho experimental de compatibilidade. A USA original e o perfil BT4 mantêm seus caminhos
> habituais. A compatibilidade desta ISO ainda não foi verificada.

Se o executável não for conhecido, usar aviso distinto de executável incompatível, sem oferecer
o caminho experimental como solução. A redação final e sua tradução pertencem à revisão do Lucas.

**Garantia proposta para USA/BT4:** escolher o caminho legado antes de construir qualquer estado
híbrido e não adicionar selo/manifesto nem recomprimir um byte nessas saídas. Comparar os hashes
integrais e cada intervalo com a saída da receita anterior, inclusive catálogo, selo e índice de
partes. Rodar USA única/partes, interrupção e releitura; BT4 com a receita exata que sua etapa 4
vier a aprovar. Depois conferir objetos normais sem depuração, `.text`, roteiros, imagens, som e
save entre arquiteturas. Sabotar hash, estado de um arquivo, cabeçalho BPE e geração do buffer
numa cópia e exigir recusa antes de consumir o conteúdo.

Nesta pesquisa a garantia é estrutural: só `port/x360/headless/`, ferramentas de teste e documentos
mudam; `src/`, `include/`, conversor e leitor do produto não mudam. Não existe uma nova saída híbrida
cuja igualdade possa ser declarada medida. A igualdade de uma futura implementação ainda deverá
passar pelos testes acima. Também não há suporte BT4 novo aprovado aqui.

## 5. Como medir CPU e comparar com a carga atual

### 5.1 Método e significado dos contadores

A variante optativa `headless.py --alvo x86 --cargas` cria `x86q`. Com
`BT3_CARGAS=arquivo.tsv`, cada chamada real a `Port_FileReadAt` registra bytes **efetivamente
retornados**, offset e vblank. `Bpe_Decode` registra tamanho efetivo da saída, inclusive quando
o chamador não o pede. `Load_RunBlocking` e `Load_RunFileQueue` registram vblank inicial/final
e tempo monotônico. As regiões podem conter leituras e descompressão: **não somar seus tempos
com os tempos internos como se fossem trabalho adicional**. Não há conversão global ligada.

`x86r` registra os mesmos volumes e dá origem aos conteúdos BPE. A instrumentação de cada
acesso é cara; seu tempo nunca é usado como desempenho. `conversor_global.py` calcula, por
origem, união de faixas numéricas lidas, posições mistas e escritas, consumidores e número de
materializações. Multiplica essa união pelas cargas da origem para orçar conversão das partes
observadas em todas as cargas. Não cobra o arquivo inteiro por bloco parcial: nesse caso marca
o orçamento como não calculado. O roteiro alcança uma amostra, não todos os campos possíveis.

Há três medidas diferentes:

1. **Volume efetivo** de arquivos e de saídas BPE, com repetição: teto de volume a examinar na
   estratégia que percorre cada buffer inteiro. Inclui bytes opacos que não devem ser invertidos;
   somar os dois inclui o trabalho de examinar contêiner e saída, não tamanho único em RAM.
2. **Plano da amostra:** união das faixas numéricas observadas por origem vezes as cargas.
   Inclui acessos ambíguos, que não autorizam uma inversão cega; não contempla campos não exercitados.
3. **Plano híbrido da amostra:** a mesma conta somente para origens cujo arquivo pai difere da
   USA. Decisão pelo arquivo inteiro, inclusive para seus BPE. Não é uma implementação de catálogo
   BT4 nem uma receita universal. Um novo leitor deve registrar os campos que ele realmente
   materializa para substituir esse orçamento por bytes convertidos medidos.

O teste de contadores confere leituras parciais e repetidas, BPE com `rawSize=NULL`, regiões e
recusa uma cópia com contagem errada. O resumidor recusa contagem negativa, eventos fora de ordem
e arquivo vazio. O rastreador conserva as correções da `bt4-base` e tem prova negativa para
origem tardia, origem perdida, falsa reescrita e anel final descartado.

### 5.2 Volumes observados em 06/11/2026 [medido]

Cada linha cobre o roteiro inteiro, incluindo boot e navegação; Duelo chega a uma luta e História conclui o primeiro episódio. Não é o custo isolado de uma única chamada de carregador. Contadores registram cada leitura e cada BPE; nenhuma soma foi deduzida só do tamanho da ISO.

| ISO / roteiro | Arquivos, bytes | BPE, bytes | Leituras / BPE | Plano numérico da amostra, bytes | Só modificados, bytes |
|---|---:|---:|---:|---:|---:|
| usa / opcoes | 9.655.728 | 13.925.440 | 17 / 9 | 132.382 | 0 |
| usa / duelo | 24.106.976 | 19.009.948 | 46 / 50 | 1.102.439 | 0 |
| usa / historia | 26.511.824 | 22.484.668 | 42 / 46 | 1.304.700 | 0 |
| latino / opcoes | 9.105.456 | 13.927.712 | 17 / 9 | 132.324 | 132.240 |
| latino / duelo | 23.710.016 | 19.932.644 | 53 / 49 | 1.092.369 | 921.001 |
| latino / historia | 26.419.904 | 22.533.024 | 42 / 57 | 1.338.896 | 1.099.830 |
| br-beta2 / opcoes | 9.157.264 | 13.927.744 | 17 / 9 | 132.518 | 131.186 |
| br-beta2 / duelo | 23.273.033 | 18.997.188 | 46 / 42 | 1.087.903 | 1.010.281 |
| br-beta2 / historia | 26.256.983 | 22.632.772 | 42 / 44 | 1.303.124 | 1.203.086 |

Os volumes das duas variantes, x86q e x86r, coincidiram em todos os nove casos. Todas as origens do resumo têm evento de carga; nenhum orçamento ficou indeterminado por leitura parcial. A coluna da USA modificada é zero porque a proposta conserva integralmente seu caminho atual. O plano numérico é menor que o marcado pelo conversor atual porque só inclui campos observados; **não é uma prova de que os demais campos possam ficar crus em qualquer partida**.

| Dublagem / roteiro | Incremento pela referência de 1,36 a 2,60 ns/byte | E/S atual x86, ms | BPE atual x86, ms | Região Load_RunBlocking x86, ms |
|---|---:|---:|---:|---:|
| latino / opcoes | 0,18 a 0,34 ms | 13,9 | 82,8 | 0,0 |
| latino / duelo | 1,25 a 2,39 ms | 32,7 | 118,5 | 24,8 |
| latino / historia | 1,50 a 2,86 ms | 27,9 | 129,1 | 27,3 |
| br-beta2 / opcoes | 0,18 a 0,34 ms | 14,3 | 83,0 | 0,0 |
| br-beta2 / duelo | 1,37 a 2,63 ms | 32,0 | 113,3 | 29,8 |
| br-beta2 / historia | 1,64 a 3,13 ms | 26,3 | 132,7 | 25,3 |

Tempos x86 são uma coleta de referência, sem cache frio controlado e sem rasterização; não representam o console. O orçamento híbrido é da ordem de 0,2 a 3,2 ms pelas referências escolhidas, ou aproximadamente 0,9 a 15,7 ms no cenário cinco vezes mais lento. Um percurso que examine todos os buffers (arquivos mais saídas BPE) toca cerca de 23 MB no menu e 42 a 49 MB nos outros casos, e pode custar dezenas ou centenas de ms. A vantagem depende de evitar esse percurso genérico. Não há ganho ou regressão de tempo no Xenon medido aqui.

### 5.3 Modelo de custo no Xenon [estimado]

A F5/08-gravacao, seção 13, mede **360 ns por cópia de 264 bytes** com pré-carga de 1 KiB,
contra 439 ns sem ela. Dividir dá **1,36 e 1,66 ns/byte**. A seção 12 explica que a primeira
linha fria por chamada domina. O guia também aponta **2,6 ns/byte** para envio PSMCT32
(`guia-de-port.md`, estudo do envio; F5/08-gravacao seção do envio por blocos).
Nenhuma dessas medições é de `Conv_U16/Conv_U32` nem de uma travessia genérica de estruturas.

Para planejar uso **1,36 a 2,60 ns/byte** como duas referências de trabalho sobre memória no
mesmo Xenon, não como limites garantidos. A tabela de orçamento aplica
`T_ms = bytes * (1,36 ou 2,60) / 1.000.000`. Conservar ainda um cenário cinco vezes mais lento
para validação, pequenos recursos dispersos e cache compartilhada. Não anunciar esse intervalo
como custo medido da conversão. No modo de acesso há também custo por leitura, não apenas por
byte único: multiplicar volume de carga por ns/byte subestima um acesso repetido a cada quadro.

Modelo que o protótipo deve medir: `T = B * custo_byte + N_recursos * custo_fixo +
N_acessos_LE * custo_acesso + alocações/validação`. Agrupar u16/u32 contíguos, especializar o
leitor ao entrar no recurso e guardar descritores nativos evita buscas por ponteiro no laço
quente. Não alocar ou zerar um mapa por byte do arquivo a cada recurso; considerar o mapa de
bits já reservado nos menus e descritores com geração. Comparar memória mínima livre também.

O tempo atual na x86 sem GS serve para verificar que os percursos de carga existem e expor
quantos bytes os alimentam. Não é o tempo de carga do console: armazenamento, GS, sincronização
com vblank e cache são diferentes. Aumento percentual no Xenon só pode ser medido contra
cargas do mesmo Xenon. O console já dispõe de `iso: ... leitura ... conversão ...` e contadores
de E/S; ampliar o registro para as regiões sem medir cada leitura de campo.

### 5.4 Roteiro curto de confirmação no console [proposto, não executado]

1. Duas builds Release do mesmo commit, protótipo desligado/ligado somente para arquivos marcados
   crus. USA exata e BT4 do perfil aprovado como controles com caminho e saídas iguais. Sem
   capturas nem registro por campo na medição; tempos finos somente nas fronteiras de carga.
2. Em cada build, executar boot até Principal, Opções e volta; uma carga de Duelo com dois modelos
   modificados; primeira luta da História com falas. Usar os roteiros e saves novos equivalentes,
   mesma mídia e mesmas opções. Primeira abertura fria e cinco repetições aquecidas por caso.
3. Registrar por região: bytes u16/u32 materializados, bytes opacos, recursos/aliases/cache hits,
   tempo de E/S, BPE, conversão, relocação, carga total e memória mínima livre. Comparar mediana,
   máximo e custo por byte para grandes blocos e pequenos recursos separadamente.
4. Na mesma luta, seguir troca de personagem, transformação, especial com câmera, fala e troca
   de cenário. Medir mediana/p95/p99 do passo com as marcas desligadas; não aceitar ganho de
   carga que introduza conversão ou busca repetida nos passos de combate. Conferir imagens,
   som e save antes de julgar o tempo. Faltam essas medições para aprovar a condição de pouca CPU.

## 6. Rastreio como mapa e prova

### 6.1 O que a comparação prova

A origem é a do instante da leitura, conforme a `bt4-base`. Os roteiros rodam sobre os dados
crus da ISO na x86. `rastreio.py mapa ... --prog ...` mantém conflitos fora do mapa de inversão;
`conv_tool --mapa` compara a largura do leitor com a marca do conversor. Por isso a comparação
com o mapa **não inclui todos os conflitos**: contar e julgar também `mapa.tsv.conflitos`.
Leituras de cópias, vetores e structs permutadas podem ser corretas mesmo com larguras diferentes.
A tabela do estudo mantém divergências e recusas, sem transformá-las em aceite.

Um leitor LE tipado deve abranger as posições que realmente consome; a união do rastreio é o
mapa de obrigações dessa amostra. Ainda falta implementar esse leitor e comparar seus valores,
memória, imagens e áudio na PPC sem mapa. O estudo não apresenta a reprodução do rastreio como
algoritmo para o produto, porque o roteiro seguinte pode ler outro campo.

### 6.2 Sondas dirigidas às famílias das r10 a r16

`sonda_conversor_global.py` compila os módulos reais com a mesma instrumentação da x86r;
o harness que imprime resultados fica **sem instrumentação**. O `fread` marca a origem, sem
normalizar nenhum dado. Recortes conservam somente os bytes presentes do sub-recurso. A seleção
de exemplos vem das rodadas anteriores; não há regra de conversão por ISO na sonda.

| Variação que motivou correções | Exemplos e consumidor real | Consequência para o desenho |
|---|---|---|
| Índices arredondados, lábios vazios e sobrepostos | Latino 01476, BR 02153; `BObjFile_GetEntry`, `BtlObj_SetSubState`, `BObjFace_StepLipData` | seguir início com a máscara do jogo e count; conversão tipada não exige intervalo disjunto |
| Lábio reutilizado por índice que volta | Latino 01765 e 01769, entrada 226 reaproveita 222 | uma leitura LE de count/última chave funciona no mesmo endereço, sem ordenar índices; materialização in-place precisa impedir dupla troca |
| Fim da tabela além do enchimento físico | Latino 01680/02348, BR 01635/02446 | limitar os campos lidos pelos bytes presentes, sem fabricar enchimento |
| Índices compactos de efeitos | Latino 02012/02022/02212/02242/02532/02922 e BR 02142; `BtlScene_GetPackEntry`, `BtlScene_GetCharPackEntry`, `BtlScene_TestCharPackBit` | olhar índices e bits usados; não exigir sentinela e recursos desativados que o consumidor não acessa |
| Três câmeras, limites seguintes antigos e última chave curta | BR 01772/02112/02422/02532/03002/03012; dois gerenciadores e `DemoCam_FixupAnim/EvalAnim` | seleção por pares do leitor e acesso aos campos de chaves; o índice seguinte não impõe o tamanho do recurso |
| Conjunto vazio, última chave de arco e câmera na cauda | BR 01782, `EftEmit_LoadSet`, `EftChain_SetKey`, gerenciadores e `DemoCam_*` | usar contagens e ponteiros do consumidor; recurso seguinte pode ser câmera, não zero obrigatório |

**Limite da prova:** as sondas executam consumidores dos índices, inicialização de lábio,
avaliação de câmeras em todas as chaves e pontos intermediários, carga de emissores e chaves
de arco. Não criam uma luta com todas as técnicas/partículas, nem provam que a campanha alcance
todos os recursos. Demonstram por que as suposições de ordenação/enchimento não pertencem a
um leitor global. Não demonstram ainda equivalência de uma implementação global no big-endian.

Há um limite material que essa direção não pode resolver: a investigação anterior documentou
20 modelos com count de lábio fora dos bytes presentes quando se força a segunda língua,
por exemplo Latino 01514 e BR 01490. O estudo conserva essa evidência como antecedente, sem
reexecutar ou alterar os dados para esconder a ausência. Outros recursos recusados continuam
sem causa demonstrada. Não deduzir "ISO corrompida inteira" nem "compatível inteira" disso.

### 6.3 Sem cobertura universal

Os roteiros amostram dois lutadores e um episódio; sobram elenco, trajes, técnicas, línguas,
transformações, outros cenários e seus destruíveis, torneios, replay e modos completos. O GS
sem desenho não exercita todos os uploads; SPU/filmes e execução do microcódigo exigem redes
próprias. Cópias de 16 bytes podem conter quatro floats, duas palavras ou opacos: só o leitor
resolve. PCs por posição são limitadas a quatro; uma lista cheia não é uma lista exaustiva.

O critério de avanço do piloto deve exigir zero leitura numérica crua sem contrato conhecido
nos percursos escolhidos, cada conflito com explicação pelo consumidor e controle negativo,
e comparação x86/PPC sem mapa. Expandir o corpus depois. Cobertura de 100% dos bytes marcada
pelo conversor atual não substitui esse critério.

### 6.4 Resultado dos roteiros [medido]

| ISO / roteiro | Origens | Posições no mapa | Largura igual | Outra largura | Não trocadas | Conflitos fora do mapa |
|---|---:|---:|---:|---:|---:|---:|
| usa / opcoes | 14 | 45.392 | 45.392 | 0 | 0 | 5 |
| usa / duelo | 71 | 305.139 | 305.139 | 0 | 0 | 18 |
| usa / historia | 63 | 341.276 | 341.274 | 2 | 0 | 1828 |
| latino / opcoes | 14 | 45.407 | 45.407 | 0 | 0 | 5 |
| latino / duelo | 80 | 303.408 | 303.408 | 0 | 0 | 18 |
| latino / historia | 69 | 350.640 | 350.638 | 2 | 0 | 1825 |
| br-beta2 / opcoes | 14 | 45.512 | 45.512 | 0 | 0 | 5 |
| br-beta2 / duelo | 62 | 301.388 | 301.388 | 0 | 0 | 18 |
| br-beta2 / historia | 61 | 340.642 | 340.640 | 2 | 0 | 1828 |

Todos os nove roteiros terminaram nas variantes de contagem e rastreio. Nenhum arquivo alcançado ficou sem conversor cadastrado. `conv_tool --mapa` saiu com 0 em Opções/Duelo e com **1 nos três casos de História**: duas posições de `00510.bin`, 0x2368 e 0x236C, lidas como u16 e marcadas u32. São os casos documentados em `formatos/historia-luta.md` seção 2.6 e em `roteiros.py:DIFERENTES_CONHECIDAS`, inclusive na USA. Não alterar o conversor nem omitir sua saída 1 para tornar a tabela verde. A conferência oficial de roteiros já tem a explicação por consumidor; aqui a saída bruta é conservada.

As posições mistas do resumidor incluem leituras de vetores com componentes e não são o mesmo denominador de conflitos do mapa. Os conflitos do mapa também incluem tabelas ELF, que não entram na coluna Origens. Nenhum dos dois números deve ser interpretado como quantidade de erros do jogo. As marcas numéricas atuais multiplicadas pelas cargas somam cerca de 0,43 MB em Opções e 7,2 a 7,6 MB nos outros percursos, contra 0,13 e 1,09 a 1,34 MB observados no plano. A diferença é cobertura não exercitada, não economia já aprovada.

As sondas dirigidas completaram **33 casos**, todos com saída 0 e leituras de consumidores reais. Seus nomes, larguras, contagens e PCs estão em `~/convglobal/dirigidas-final/`; a tabela com código de saída ou leitores adulterados foi recusada. Os controles do rastreador provam também que uma sonda com menos de 32 leituras não desaparece ao encerrar.

## 7. Tamanho do trabalho e recomendação

Estimativa de engenharia, com as famílias atuais e sem implementar executáveis arbitrários:

| Etapa | Dias úteis estimados | O que deve ficar provado antes de avançar |
|---|---:|---|
| Contrato de origem, catálogo por arquivo e manifesto novo | 2 a 3 | USA/BT4 passam pela mesma receita; manifesto corrompido, partes misturadas e estados inválidos recusados |
| Piloto de menus, BPE e textos | 2 a 4 | três telas de uma dublagem na PPC sem mapa, nenhum BPE invertido duas vezes, imagens iguais |
| Tabelas comuns, parâmetros, modelos e texturas | 3 a 5 | fontes/IA/colisão e modelos preservam valores, relocações repetidas não reconvertem, geração invalidada na recarga |
| Animações, lábios e câmeras | 3 a 5 | aliases e chaves curtas dos casos dirigidos, transformação e segunda língua, sem completar origens |
| Efeitos, tabelas compactas e cenários | 4 a 7 | emissões/técnicas/câmeras executadas, índices somente pelo leitor, transição e recarga com imagem/som iguais |
| Fronteiras GS/VU/SPU/DMA e persistência | 3 a 7 | fluxos crus e nativos separados, nenhuma escrita em representação errada, save e replay interoperáveis |
| Matriz de regressão, console e custo | 3 a 6 | caminhos legados byte a byte iguais; corpus das duas dublagens, negativos e custo no Xenon aprovados |
| **Total** | **20 a 37** | aproximadamente 4 a 8 semanas de trabalho focado, sujeito ao que os conflitos revelarem |

Tempo de máquina é separado: a matriz completa de modos/elenco já tem horizonte de centenas
de horas no plano F7. Este estudo não inclui esse horizonte no prazo humano nem promete que
uma rodada curta cubra qualquer ISO futura. Reservar ao menos as redes de boot/menu/luta,
som e save existentes a cada etapa que alterar seu consumidor; ampliar por risco e família.

**Decisão recomendada:** fazer só as duas primeiras etapas e uma família de modelos antes de
aprovar o restante. Medir no Xenon e exigir um leitor único da semântica, em vez de um segundo
parser completo com mais tolerâncias. Se o piloto precisar de uma exceção por ISO ou repetir
conversão a cada quadro, parar e rever a arquitetura. A alternativa conservadora para a release
é manter receitas verificadas e recusas explícitas. A direção híbrida reduz regras de arranjo
específicas das dublagens, mas não elimina formatos, validação, emulação nem testes de conteúdo.

## 8. Reprodução e limites da entrega

Na raiz desta worktree, gerar os dados de build a partir dos links somente leitura e compilar:

```sh
python3 port/tools/gen_data.py --asm asm
python3 port/x360/tools/headless.py --alvo x86
python3 port/x360/tools/headless.py --alvo x86 --cargas
python3 port/x360/tools/headless.py --alvo x86 --rastreio
python3 port/x360/tools/teste_cargas.py
python3 port/x360/tools/teste_conversor_global.py
python3 port/x360/tools/teste_rastreio.py --mutantes
```

O procedimento privado `~/convglobal/rodar.sh` registra comandos, dados, tempos e códigos dos nove
casos; foi executado por `~/vez.sh`, sem PPC nem emulador. Os roteiros Latino/BR usam
`duelo_latino`/`duelo_br_beta2`; Opções e História são os do repositório. Cada execução recebe
uma pasta de save vazia própria, `BT3_GS=none`, `BT3_NOMOVIE=1`, `BT3_SOUND_TICKS=1`,
`BT3_MENU_ITEM4=0`, `BT3_DESBLOQUEIO=1` e `BT3_SETTINGS=`. A análise usa
`conversor_global.py RASTREIO CARGAS --dados PASTA --originais gamedata --programa X86R --saida JSON`,
`rastreio.py mapa ... --prog X86R` e `conv_tool --mapa` sobre as origens alcançadas.
`sonda_conversor_global.py --trabalho PASTA --dados ROTULO=PASTA --casos CASOS.json` (desde a pós-junção; antes `--dados-latino` e `--dados-br`) reproduz
as 33 sondas sem alterar os dados. Todas as saídas que contêm dados do jogo ficam fora do git.

A extração de Latino e BR foi feita diretamente dos índices ISO/AFS, somente para `~/convglobal/`,
com o inventário do conversor; os executáveis BT4 inglês presentes na ISO também tiveram seus
três hashes conferidos contra o perfil. O 7z não abriu essa ISO por seus metadados UDF; a leitura
ISO9660 dos três arquivos autenticados bastou, sem reparar a origem ou extrair volumes BT4.
O disco C: permaneceu acima de 40 GiB livres; ensaios intermediários descartáveis foram retirados
após a conferência, preservando os resultados úteis e as extrações necessárias.

A build x86 normal tem `.text` SHA1 **94fe2737c0b9f6663ca659685be77a7cd1d36659**,
idêntica à base. `objcopy --strip-debug` e `cmp` compararam 399 objetos, com diferença somente
no carimbo de teste de `x360_passos.o`; o código desse objeto também foi comparado igual.
Controles recusaram cópias de objeto e `.text` adulteradas. A variante x86q é optativa e o
rastreador só compõe a x86r. O produto, as receitas e os arquivos de jogo permanecem intactos.

O relatório final externo contém os commits, a tabela da repetição com builds limpas, controles
negativos e hashes. Não se declara uma implementação global pronta, compatibilidade integral
das dublagens, receita BT4 aprovada, medição de CPU no 360 ou equivalência PPC desta proposta.
Não houve console, XDK, acesso a serviços alheios ou alteração de outra worktree.
