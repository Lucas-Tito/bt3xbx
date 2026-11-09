<!-- Levantamento feito pelo Claude em 08/11/2026 à noite, com o critério do Lucas da tarefa bt4-etapas34
(resposta à pergunta dos 99 cenários). A conferir no fechamento da parte A; a seção 3 lista o que não foi provado. -->

# Catalogo de arenas alcancaveis no B14 REV2 (levantamento do MIPS)

Levantamento com evidencia, sem alterar arquivos versionados. Executavel: `SLUS_219.78` (vaddr = offset - 0x1000 + 0x100000) e `BIN/DBZP.BIN` (vaddr = offset + 0x334C00). Desmontagem em capstone MIPS64 little-endian (o `objdump` do WSL nao tem MIPS), comparando palavra a palavra com o BT3 (`SLUS_216.78` + `DBZP.BIN`) no mesmo endereco. Dados lidos em `/home/codex/bt4-tagteam-dados/pzs4us1/NNNNN.bin` (arquivo = 1522 + id) e nos pacotes de menu ja extraidos em `/home/codex/bt3xbx-bt4e34/port/build/bt4-etapas34/menus-investigacao/`.

## Resumo

- A unica escrita do id de arena de luta (`rule.stage`, setup+0x1C) e `BattleSetup_SetRule` (SLUS 0x12A058, 6o argumento = `t1`). Ha 11 chamadores (varredura de todos os `jal`/`j` no SLUS e no DBZP; mesma lista no BT3, so o dado muda). `Battle_SetStage` (0x12AC38) e chamado apenas por `BtlLoad_RequestStageReload` (0x128208) e `BtlLoad_RequestStageChange` (0x1282D8); a recarga usa `Battle_GetStartStage`. Nao ha outro escritor do stage.
- 68 ids alcancados por algum seletor: 0..34, 39..42, 44..48, 50..53, 56..61, 65..68, 70, 72..80. Desses, 53, 74 e 77 so aparecem em script de historia (prova indireta, ver secao 3).
- 31 ids nao alcancados: 35 (celula de sorteio, resolvida antes da luta), 36..38 (recusados pelo MIPS), 54 e 69 (nenhum seletor encontrado, ambos sao arquivos reais de cenario), e 25 ids cujo arquivo tem 2048 bytes e nao e cenario: 43, 49, 55, 62, 63, 64, 71, 81..98. 68 + 6 + 25 = 99.
- A troca de arena em luta (byte +0xD do cenario) nao acrescenta nenhum id novo: todos os destinos alcancaveis ja estao na grade do Duelo; o unico destino fora dela (54, vindo do 53) so seria disparado pela luta em 53, que so ocorre em script de historia com `unk10`=0, e isso nao dispara a troca.

## 1. Seletores

Convencao: SLUS e DBZP em vaddr. `SetRule(a0=screenMode, a1=mode, a2=bgm, a3=timeLimit, t0=announcer, t1=stage, t2=unk10)`.

Os 11 chamadores de SetRule (0x12A058):

| # | Modo | Chamador (jal em) | de onde vem o stage (t1) |
|---|---|---|---|
| 1 | Duelo (mode 0) | CharSel_Run, DBZP 0x348BBC | `t1 = s4 = *(*(g+0x554)+0x3C)` (0x348B6C, 0x348BB8): celula escolhida na grade |
| 2 | Equipes/DP | TeamSel_Run, DBZP 0x3519F8 | `t1 = *(*(g+0x9A4)+0x3C)` (0x3519F0): grade, mesma lista |
| 3 | Treino | Train_Leave, DBZP 0x35D348 | `t1 = s4 = lbu 0xC(s1)` (0x35D2AC): registro da licao |
| 4 | Torneio | Bracket_SetupBattle, DBZP 0x36ADF0 | `t1 = s3` por caso do torneio |
| 5 | Cursos Ub (modo 28) | UbzSel_SetupBattle, DBZP 0x3726C0 | `t1 = s3 = lw 0xC(s0)` (0x3725D0), curso = tabela |
| 6 | Ranking Ub (modo 26) | UbRank_SetupBattle, DBZP 0x373BC0 | `t1 = s1`, regra do posto (0x373AC4/0x373AFC) |
| 7 | Missoes (modo 14) | MisSel_SetupBattle, DBZP 0x37A210 | `t1 = s2 = lw 0xC(s3)` (0x37A0D8) |
| 8 | Simulador | SimDay_SetupBattle, DBZP 0x37FA78 | rodada (`SimRound.stage`) |
| 9 | Sobrevivencia (modo 17) | SurvSel_SetupBattle, DBZP 0x388FAC | `SurvCourse.stage` |
| 10 | Demo (atracao) | Demo_SetupBattle, SLUS 0x261994 | `t1 = s1`, constante por caso de tabela |
| 11 | Script de historia/missao | BtlScriptCmd_SetRule, SLUS 0x25B974 | `t1 = s4`, 1o operando do comando 10 do script (0x25B968) |

### 1.1 Grade do Duelo e das Equipes (CharSel/TeamSel)
- Lista: secao 39 do pacote de menu `pzs4us1/00448.bin` (a de 66 ids, `/home/codex/bt4-etapas34-grade-cenarios.json`). Origem do ponteiro: o carregador usa `MPACK_AT(res,39)+0x10`, contagem em `MPACK_WORD(res,39)` (decomp `menu_c_e.c:569`, `menu_e_b.c:733`).
- Ids da grade (66): 0..35, 39..42, 44..48, 50..52, 56..61, 65..68, 70, 72, 73, 75, 76, 78, 79, 80. O 35 e a celula de sorteio.
- `StgGrid_IsSelectable` (SLUS 0x25F380): em 0x25F38C `j 0x3BEC3C` com delay `slti v1,v0,0x24`; DBZP 0x3BEC3C `bnez v1`, 0x3BEC44 `slti v1,v0,0x27`, 0x3BEC48 `beqz v1`. Resultado: selecionavel se id < 0x24 ou id >= 0x27; 36, 37 e 38 recusados. O mesmo corte esta nas outras funcoes da grade (SLUS 0x25F3E8, 0x25F440, 0x25F4B0, 0x25F548, 0x25F5E8, remendos em DBZP 0x3BEC5C..0x3BECC8).
- `StgGrid_ApplyUnlocks` (SLUS 0x25FC50): o remendo em 0x25FD38 `j 0x3BF770`; no cofre, se o bit de `stageBits` (0xC28) esta zerado e `id < 0x27` (0x3BF778 `slti v0,a0,0x27`) a celula vira 0x24; id >= 0x27 nunca e travado. Ou seja: 39 e acima sempre disponiveis; 0..34 dependem do desbloqueio do save (continuam oferecidos pela grade).
- Sorteio (celula 35): CharSel_Run, DBZP 0x3489E0 `addiu a1,zero,0x23`, 0x3489F0 `bne a0,a1,...` (so entra se o stage e 35), 0x348A00..0x348A24 `lw a0,0x380c(v0); jal 0x254DE8(rand); addiu a0,a0,-1` e `sw v1,0x3c(a1)`: sorteia o indice 0..count-2 da propria lista (exclui a ultima posicao, que e o 35). Depois 0x348A38 `slti v0,v0,0x23` + `j 0x3BEDF8` (0x3BEDF8: `bnez v0` aceita < 0x23; `slti v0,v0,0x27` e `beqz` aceita >= 0x27; senao volta a 0x348A00 e sorteia de novo). Resultado: o sorteio so devolve ids da grade que nao sejam 35..38. TeamSel_Run igual: 0x3518C8..0x3518F8 e remendo DBZP 0x3BF1A4 (0x3BF1AC `slti v0,v0,0x27`, volta a 0x3518C8).

### 1.2 Tabelas dos outros modos (valores lidos)
Pacotes de menu = `pzs4us1/00448 + n` (baseFile 448, `gMenuArc3` = 451, `baseFile+0x1B` = 475, `+0x1C` = 476, `+0x1A` = 474, `gMenuArc6` = 461), secoes BPE ja descomprimidas pela ferramenta do Codex (`bt4_censo_formatos.Conversor`).
- Missoes (MisSel_Run(2) em Ub_Main DBZP 0x379B8C; pacote 451 secao 2, membro 10, 100 registros de 0x34, stage em +0xC): 12,4,0,20,0,70,13,5,23,0,26,0,1,9,2,2,2,72,5,1,1,10,10,10,10,13,13,2,8,33,65,65,9,26,28,6,9,9,39,24,22,26,26,4,33,1,34,34,1,18,5,7,1,33,7,65,9,33,11,46,11,32,32,34,30,30,60,48,17,3,3,15,4,48,45,57,57,18,29,1,29,29,56,48,51,22,26,9,51,21,15,26,57,23,59,9,10,29,18,25. Valor 998 (aleatorio) nao aparece. O B14 acrescenta aqui o halfword `+0x1A` = id de script (19 missoes, kind 9, scripts 48..66, via remendo DBZP 0x3BE7A0 `jal SetScript(lhu a0,0x1a(s3))`); nessas missoes o SetRule do script substitui o stage.
- Sobrevivencia (SurvSel_Run(2), DBZP 0x379C3C; 451 secao 2, membro 12, 3 cursos de 0xE0): 19, 2, 18.
- Cursos Ub (UbzSel, modo 28; 476 membro 8, 5 cursos de 0x38): 24, 10, 48, 17, 15. Codigo igual ao BT3: 0x3725E8 `bne s3,s1(0x3E6)` e, se 998, 0x3725F4 `addiu a0,zero,0x23; jal rand` = 0..34 (nenhum curso usa 998).
- Ranking Ub (UbRank, modo 26; 475 membro 8, 100 postos de 0x1C, membro 9 intrusos 38): stages 25,0,11,56,29,18,7,31,30,9,42,15,17,29,29,31,29,29,1,22,3,10,57,48,32,30,26,11,23,65,40,65,8,65,18,19,7,1,9,34,28,9,26,13,39,33,41,7,30,56,33,10,9,34,8,32,24,2,44,22,5,7,1,68,47,14,34,48,51,2,23,2x7,22,1,66,27,50,0,48,34,70,70,24,12,48,4,22,20,0,2,27,5,21,0; intrusos: 1,72,7,29,41,6,65,2,33,30,29,1,70,65,40,13,23,41,4,48,1,34,27,15,57,30,32,60,31,65,56,2,48,73,7,51,65,0; lista de sorteio (membro 12, 28 ids): 0,1,2,6..14,18..26,28..34. O codigo de UbRank_SetupBattle nao tem diferenca contra o BT3, que usa `stageList[Rand_Range(0x1C)]` quando o stage da regra e 998 (nenhuma regra usa 998 nas tabelas lidas).
- Simulador (SimDay; 474 membro 25, registros de 0x1C, 7 rodadas): 73, 28, 60, 7, 58, 16, 16 (os dois registros seguintes sao zeros de preenchimento; ver duvidas).
- Treino (Train_Leave; 461 secao 1, membro 22, registros de 0x10, stage = byte +0xC, so licoes com flag 2): 22 (licao 7) e 1 (licoes 17, 21, 22, 25..28).
- Torneio (DBZP 0x36AD38 `jr` pela tabela 0x3B7290): world (`0x36AD50`): 27 se rodada == 4, senao 4 (`li s3,0x1B`, `movn s3,v1(4)`); BIG (`0x36AD70` -> `jal Bracket_PickStage(0)` 0x36A508): lista em DBZP 0x3B7230 (23 ids: 0,1,5,9,10,11,12,14,15,17,19..26,29..33) filtrada por desbloqueio; CELL (`0x36AD80`): 6 se rodada 4, senao 28; caso 3 (`0x36ADA0 li s3,0x27`): 39 fixo (no BT3 era PickStage(0)); caso 4 (yamcha, `0x36ADB0 j 0x2719B0`, delay `li s3,0x1F`): rodadas 0,1 = 31, 2,3 = 17 (0x2719DC `li s3,0x11`), 4 = 3 (0x2719D8 `li s3,3`). A lista yamcha (0x3B7210) deixou de ser chamada (unico chamador de PickStage e 0x36ADB8).
- Demo (Demo_SetupBattle, SLUS 0x2617F0, tabela de casos 0x2F3370, rand(9) em 0x254DE8): casos 0..8 dao 29, 6, 2, 1, 1, 51, 1, 5, 1 (`addiu s1` em 0x261888, 0x2618A8, 0x2618C8, 0x26195C, 0x261908, 0x26191C, 0x26193C).
- Historia/script (BtlScriptCmd_SetRule, SLUS 0x25B900): scripts em `pzs4us1/00510..00576.bin` (formato GSCF, 67 arquivos; script s = arquivo 509+s, `BTL_FILE_SCRIPT`=0x1FF+s-1). Comando 10, 1o operando = stage (lido do GSDT): scripts 1..67 = 70,23,1,2,2,2,72,1,33,33,28,6,6,0,1,1,1,7,4,53,30,14,11,32,1,30,30,30,26,31,31,31,17,17,3,57,10,29,29,77,19,21,0,20,51,0,9,74,5,13,26,9,2,13,65,65,9,9,1,65,4,21,56,51,1,70,18. Quem chama `SetScript` (0x129F28): ModeMenu_Run DBZP 0x33A328 (id = soma dos capitulos da tabela DBZP 0x3B1310 = 3,4,7,5,16,5,4,4 = 48, mais a entrada, via 0x338020) e o remendo de missoes 0x3BE7A0. Todos os 67 SetRule dos scripts tem `unk10`=0 e `timeLimit`=0.

### 1.3 Troca de arena em luta
- Destino: `BtlStage_GetChangeTarget` (SLUS 0x243470): 0x243498 `lw a1,0x14(a0)` e 0x24349C/0x2434A0 `lb v0,0xd(a1)`: devolve o byte com sinal em +0xD do bloco de ambiente do arquivo do cenario (sem limite no MIPS; negativo = nao troca, `stage<0` recusado em `BtlLoad_RequestStageChange`).
- Origem (disparo): `BtlScene_CheckStageChange` (0x12D450, chamado por Battle_Update 0x12B720) so dispara com `Battle_GetRuleUnk10()` (setup+0x18, o ultimo argumento do SetRule) diferente de zero e modo de regra fora de 4..7; o outro chamador, `BtlFacade_RequestStageChange` (0x12C868), so e chamado pelo subcomando 3 do comando 8 de script (0x25B640) e nenhum dos 67 scripts usa o subcomando 3.
- Byte +0xD por id (arquivo 1522+id; env lido via palavra +8 + ponteiro em +0x14): 0, 9..14, 19, 20, 22..25, 29, 30, 33, 44..47, 56, 58, 59, 61, 65..70 -> 15; 1->50; 2->72; 17->3; 26->50; 28->6; 31->17; 53->54; 54->16; 60->50; 72->73; 74->75; 75->76; 77->78; 78->50; 79->76; 80->50; os demais -1. Destinos: 15, 50, 72, 3, 6, 17, 16, 54, 73, 75, 76, 78. Todos, menos o 54, ja estao na grade do Duelo.

### 1.4 Nao encontrado
- Tag Team do port (`port/` do Codex, `tag_lobby.c` fixa stage 24 em BT4) nao e MIPS; fora deste levantamento.
- Modo Evolution Z do B14 (EvoZ_*, DBZP 0x393xxx..0x39ex): nao ha chamada de SetRule/Finish nele (a lista dos 11 chamadores acima e completa, por varredura de todos os `jal`/`j` 0x12A058 do SLUS e do DBZP). Se ele inicia luta, usa um dos caminhos acima.
- Replay (`McFlow_UpdateReplayLoad`) restaura o setup do cartao; nao escolhe arena.

## 2. Tabela 0..98

| id | recurso (normal) | seletores que oferecem, ou motivo |
|---|---|---|
| 0 | pzs4us1/01522.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Historia(script) |
| 1 | pzs4us1/01523.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbRank, Treino, Torneio, Demo, Historia(script) |
| 2 | pzs4us1/01524.bin | Duelo, Equipes, Missoes(def), Missoes(script), Sobrev, UbRank, Demo, Historia(script) |
| 3 | pzs4us1/01525.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Historia(script), troca de arena (destino de 17) |
| 4 | pzs4us1/01526.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbRank, Torneio, Historia(script) |
| 5 | pzs4us1/01527.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbRank, Torneio, Demo |
| 6 | pzs4us1/01528.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Demo, Historia(script), troca de arena (destino de 28) |
| 7 | pzs4us1/01529.bin | Duelo, Equipes, Missoes(def), UbRank, Simul, Historia(script) |
| 8 | pzs4us1/01530.bin | Duelo, Equipes, Missoes(def), UbRank |
| 9 | pzs4us1/01531.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbRank, Torneio, Historia(script) |
| 10 | pzs4us1/01532.bin | Duelo, Equipes, Missoes(def), UbCursos, UbRank, Torneio, Historia(script) |
| 11 | pzs4us1/01533.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Historia(script) |
| 12 | pzs4us1/01534.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio |
| 13 | pzs4us1/01535.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbRank |
| 14 | pzs4us1/01536.bin | Duelo, Equipes, UbRank, Torneio, Historia(script) |
| 15 | pzs4us1/01537.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbCursos, UbRank, Torneio, troca de arena (destino de 2,9..14,19,20,22..25,29,30,33,44..47,56,58,59,61,65..70 (kind 15)) |
| 16 | pzs4us1/01538.bin | Duelo, Equipes, Simul |
| 17 | pzs4us1/01539.bin | Duelo, Equipes, Missoes(def), UbCursos, UbRank, Torneio, Historia(script), troca de arena (destino de 31) |
| 18 | pzs4us1/01540.bin | Duelo, Equipes, Missoes(def), Missoes(script), Sobrev, UbRank, script67(sem chamador) |
| 19 | pzs4us1/01541.bin | Duelo, Equipes, Sobrev, UbRank, Torneio, Historia(script) |
| 20 | pzs4us1/01542.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Historia(script) |
| 21 | pzs4us1/01543.bin | Duelo, Equipes, Missoes(script), UbRank, Torneio, Historia(script) |
| 22 | pzs4us1/01544.bin | Duelo, Equipes, Missoes(def), UbRank, Treino, Torneio |
| 23 | pzs4us1/01545.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Historia(script) |
| 24 | pzs4us1/01546.bin | Duelo, Equipes, Missoes(def), UbCursos, UbRank, Torneio |
| 25 | pzs4us1/01547.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio |
| 26 | pzs4us1/01548.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbRank, Torneio, Historia(script) |
| 27 | pzs4us1/01549.bin | Duelo, Equipes, UbRank, Torneio |
| 28 | pzs4us1/01550.bin | Duelo, Equipes, Missoes(def), UbRank, Simul, Torneio, Historia(script) |
| 29 | pzs4us1/01551.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Demo, Historia(script) |
| 30 | pzs4us1/01552.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Historia(script) |
| 31 | pzs4us1/01553.bin | Duelo, Equipes, UbRank, Torneio, Historia(script) |
| 32 | pzs4us1/01554.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Historia(script) |
| 33 | pzs4us1/01555.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio, Historia(script) |
| 34 | pzs4us1/01556.bin | Duelo, Equipes, Missoes(def), UbRank |
| 35 | pzs4us1/01557.bin | NAO: resolvido para outro antes da luta (35 e a celula de sorteio da grade) |
| 36 | pzs4us1/01558.bin | NAO: recusado pelo MIPS (id 0x24..0x26 nao selecionavel, nenhuma tabela os contem) |
| 37 | pzs4us1/01559.bin | NAO: recusado pelo MIPS (id 0x24..0x26 nao selecionavel, nenhuma tabela os contem) |
| 38 | pzs4us1/01560.bin | NAO: recusado pelo MIPS (id 0x24..0x26 nao selecionavel, nenhuma tabela os contem) |
| 39 | pzs4us1/01561.bin | Duelo, Equipes, Missoes(def), UbRank, Torneio |
| 40 | pzs4us1/01562.bin | Duelo, Equipes, UbRank |
| 41 | pzs4us1/01563.bin | Duelo, Equipes, UbRank |
| 42 | pzs4us1/01564.bin | Duelo, Equipes, UbRank |
| 43 | pzs4us1/01565.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 44 | pzs4us1/01566.bin | Duelo, Equipes, UbRank |
| 45 | pzs4us1/01567.bin | Duelo, Equipes, Missoes(def) |
| 46 | pzs4us1/01568.bin | Duelo, Equipes, Missoes(def) |
| 47 | pzs4us1/01569.bin | Duelo, Equipes, UbRank |
| 48 | pzs4us1/01570.bin | Duelo, Equipes, Missoes(def), UbCursos, UbRank |
| 49 | pzs4us1/01571.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 50 | pzs4us1/01572.bin | Duelo, Equipes, UbRank, troca de arena (destino de 1,26,60,78,80) |
| 51 | pzs4us1/01573.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbRank, Demo, Historia(script) |
| 52 | pzs4us1/01574.bin | Duelo, Equipes |
| 53 | pzs4us1/01575.bin | Historia(script) |
| 54 | pzs4us1/01576.bin | NAO: nenhum seletor encontrado (ver secao 3) |
| 55 | pzs4us1/01577.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 56 | pzs4us1/01578.bin | Duelo, Equipes, Missoes(script), UbRank |
| 57 | pzs4us1/01579.bin | Duelo, Equipes, Missoes(def), UbRank, Historia(script) |
| 58 | pzs4us1/01580.bin | Duelo, Equipes, Simul |
| 59 | pzs4us1/01581.bin | Duelo, Equipes, Missoes(def) |
| 60 | pzs4us1/01582.bin | Duelo, Equipes, Missoes(def), UbRank, Simul |
| 61 | pzs4us1/01583.bin | Duelo, Equipes |
| 62 | pzs4us1/01584.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 63 | pzs4us1/01585.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 64 | pzs4us1/01586.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 65 | pzs4us1/01587.bin | Duelo, Equipes, Missoes(script), UbRank |
| 66 | pzs4us1/01588.bin | Duelo, Equipes, UbRank |
| 67 | pzs4us1/01589.bin | Duelo, Equipes |
| 68 | pzs4us1/01590.bin | Duelo, Equipes, UbRank |
| 69 | pzs4us1/01591.bin | NAO: nenhum seletor encontrado (ver secao 3) |
| 70 | pzs4us1/01592.bin | Duelo, Equipes, Missoes(def), Missoes(script), UbRank, Historia(script) |
| 71 | pzs4us1/01593.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 72 | pzs4us1/01594.bin | Duelo, Equipes, Missoes(def), UbRank, Historia(script), troca de arena (destino de 2) |
| 73 | pzs4us1/01595.bin | Duelo, Equipes, UbRank, Simul, troca de arena (destino de 72) |
| 74 | pzs4us1/01596.bin | Historia(script) |
| 75 | pzs4us1/01597.bin | Duelo, Equipes, troca de arena (destino de 74) |
| 76 | pzs4us1/01598.bin | Duelo, Equipes, troca de arena (destino de 75,79) |
| 77 | pzs4us1/01599.bin | Historia(script) |
| 78 | pzs4us1/01600.bin | Duelo, Equipes, troca de arena (destino de 77) |
| 79 | pzs4us1/01601.bin | Duelo, Equipes |
| 80 | pzs4us1/01602.bin | Duelo, Equipes |
| 81 | pzs4us1/01603.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 82 | pzs4us1/01604.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 83 | pzs4us1/01605.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 84 | pzs4us1/01606.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 85 | pzs4us1/01607.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 86 | pzs4us1/01608.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 87 | pzs4us1/01609.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 88 | pzs4us1/01610.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 89 | pzs4us1/01611.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 90 | pzs4us1/01612.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 91 | pzs4us1/01613.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 92 | pzs4us1/01614.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 93 | pzs4us1/01615.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 94 | pzs4us1/01616.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 95 | pzs4us1/01617.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 96 | pzs4us1/01618.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 97 | pzs4us1/01619.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |
| 98 | pzs4us1/01620.bin | NAO: aponta para recurso que nao e cenario (arquivo de 2048 bytes) |

Legenda: Duelo/Equipes = grade (secao 1.1); Missoes(def) = tabela de 100 missoes; Missoes(script) = stage vindo dos scripts 48..66 (substitui o da missao) mais as missoes de script; Sobrev, UbCursos, UbRank, Simul, Treino, Torneio, Demo = secao 1.2; Historia(script) = scripts 1..48. Os ids vindos de sorteio (Rand_Range(0x23)) nas tabelas de Missoes/Sobrev/UbCursos/Simul so ocorreriam com stage 998 na tabela, que nao existe nos dados lidos; esse sorteio cobriria 0..34 de qualquer forma.

## 3. O que NAO foi provado

1. **54**: so e destino da troca do 53 (byte +0xD do 53 = 54). O 53 so aparece como stage de script de historia (script 20). A luta no 53 nao dispara a troca (unk10 do script = 0, nenhum script usa o subcomando 3). Marquei como "nenhum seletor encontrado", mas e dependente de duas premissas: (a) que `Battle_GetRuleUnk10()` e mesmo o ultimo argumento do SetRule (vem da decomp/simbolos, 0x12ACD0), e (b) que nao existe outro caminho para o 53 em luta com unk10 != 0. Tratar como **alcancavel-nao-provado** se o denominador for conservador.
2. **69**: arquivo real (7.053.312 bytes, mesmo tamanho do 2, byte +0xD = 15), nao esta em grade, tabela, script nem troca. Nenhum seletor encontrado. Possivel que um seletor que nao varri use (ver item 4); tratar como alcancavel-nao-provado se quiser ser conservador.
3. **53, 74, 77**: so em script de historia. A ligacao script -> modo (scripts 1..48 pela soma 3+4+7+5+16+5+4+4=48 em DBZP 0x3B1310 e `ModeMenu_Run`; 48..66 pelas missoes de script) foi lida no MIPS, mas a tabela de nomes de capitulo/entrada (qual entrada de menu leva a qual script) nao foi enumerada entrada por entrada. O script 67 (stage 18) nao tem chamador achado, mas o 18 ja esta na grade.
4. **Modos novos do B14**: nao achei um seletor que nao passe por um dos 11 SetRule, mas modos como Evolution Z (EvoZ_*) so foram checados por ausencia de chamada a SetRule/Finish, nao por leitura completa. Se algum deles preparar o setup sem SetRule (copiando de outro modo), nao o vi.
5. **Simulador**: li 7 rodadas (as demais 2 entradas sao zeros). Se houver mais de 7 rodadas, o stage 0 de preenchimento nao muda nada (0 ja e alcancavel).
6. **Tabela de Missoes**: o pacote 451 secao 2 membro 10 foi decodificado como 100 registros de 0x34 (o B14 reaproveita o campo `kind` como u16 + o u16 de script em +0x1A; os stages em +0xC batem com os do BT3 para as missoes comuns). Nao validei se as missoes marcadas com script usam o stage da definicao ou so o do script.
7. **Grade**: usei a lista de 66 ids que o Codex extraiu de `00448` secao 39 (conferi o carregador, nao refiz a extracao). A condicao de desbloqueio dos ids < 39 (save) nao foi explorada: contei todos como oferecidos.
8. **Variante dividida** (1622+id) e banco (1424+id) usam o mesmo id; nao refiz a prova do mapeamento de arquivo (Codex: SLUS 0x127340..0x127384).
9. Stage 35: o sorteio nunca devolve 35..38 pela grade, mas o `rand(count-1)` exclui a ultima posicao da grade (o proprio 35); nao ha id exclusivo do sorteio.

## 4. Tempo e ferramentas

- Tempo: cerca de duas horas de relogio.
- Acesso: `ssh -o LogLevel=ERROR -o HostName=192.168.0.2 bt3win "wsl -d Ubuntu-24.04 -u root bash -s"` com heredoc.
- Desmontador: `capstone` 5.x instalado em `/tmp/cap` no WSL (`pip install --target`), modo MIPS64 little-endian (mnemonicos do R5900 como `daddu`, `movz`, `ldl/ldr` saem corretos; MMI nao apareceu nos trechos lidos). `mips-linux-gnu-objdump` e `objdump -m mips` nao existem no WSL. Scripts temporarios em `/tmp/mx.py` (leitor de imagem SLUS+DBZP, `callers()` varre `jal`/`j`, `dis()`), `/tmp/gsc.py` (leitor GSCF), `/tmp/uni.py` (uniao dos stages), `/tmp/gen.py` (tabela). Nada versionado foi alterado.
- Conferencias rapidas: `callers(B,0x12A058)` lista os 11 chamadores; `dis(B,0x25F380,...)` e `dis(B,0x3BEC10,...)` mostram o corte 0x24/0x27; `dis(B,0x243470,...)` mostra `lb v0,0xd(a1)`; leitura de `pzs4us1/01522..01620.bin`: env = `a + u32(a+0x14)` com `a = u32(arq+8)`, `env.id` confere com o id original do BT3.
