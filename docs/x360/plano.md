# Plano do port BT3 para Xbox 360

Consolidação dos três estudos em `docs/x360/pesquisa/`:
- `01-collectionui-hiddriver.md`: o que já sabemos fazer no 360 (toolchain, deploy, depuração).
- `02-ports-referencia.md`: SM64, MK64 (MKart360), Virtua Fighter (wanszai) e ports de PC.
- `03-bt3-ps2-x360.md`: decompilação do BT3, port de PC existente, PS2 vs 360.


## 1 a 4. Ponto de partida, arquitetura, assets e layout

Resumo (texto completo em [plano/base.md](plano/base.md)):

- Base de código: `z3xox/Tenkaichi3Decomp`, o port de PC do mesmo autor da decomp; o 360 vira um terceiro backend da camada `port/`.
- Toolchain XDK 2.0.21256 (`cl`, `link -XEX:NO`, `imagexex`), jogo em C compilado para PowerPC big-endian, gráficos em D3D9, áudio em XAudio2, entrada XInput.
- Assets: nenhum byte do jogo no repositório nem no release; o usuário fornece a ISO USA SLUS-21678 (decisões 18 e 23).
- Layout: `bt3xbx` é um fork do upstream; backend em `port/x360/`, documentação em `docs/x360/`.

## 5. Roadmap

| Fase | Entrega verificável |
|---|---|
| F0 | Spike do compilador com arquivos reais da decomp + hello `.xex` com Title ID e ícone aparecendo no Aurora + medição de memória e reserva de endereços fixos do PS2 num título XDK. |
| F1 | Build headless big-endian no qemu-ppc reproduzindo o replay igual à build x86. |
| F2 | O mesmo replay headless rodando no 360, com tempo de frame medido. |
| F3 | Dados direto da ISO (decisão 18) + boot até a tela de título, com imagem. |
| F4 | Menus e save do console. |
| F5 | Uma luta a 30 fps. |
| F6 | Áudio (ADX e efeitos) e filmes. |
| F7 | Conteúdo completo e split-screen. |
| F8 | Acabamento (opções, 16:9, remapeamento) e release. |
| F9 | BT4 B14 Rev2 e tela dividida local para dois a quatro jogadores, pelas bases Tag Team e BT4decomp, sem online nem voz de rede (decisão 40). |

### Estado e arquivo de cada fase

| Fase | Estado | Arquivo |
|---|---|---|
| F0 | concluída | entrega descrita acima; medições em `medicoes/` e decisões em `decisoes.md` |
| F1 | concluída | idem |
| F2 | concluída | idem |
| F3 | concluída | [plano/F3.md](plano/F3.md) |
| F4 | concluída (16/10/2026): rodada completa no WSL e sessão no console com o mantenedor | [plano/F4/00-escopo.md](plano/F4/00-escopo.md) |
| F5 | em andamento: etapas 1 a 7 concluídas; a 8 (desempenho), decisões 29 e 32: ap35a2810 confirma o 7170 restaurado (F da main 15,9 a 16,1 ms) e o ganho repetido do alfa no 6929, ainda condicionado à prova de imagem/jogo da variante de compilação para virar padrão ([seção 37](plano/F5/08-gravacao.md#37-rodada-ap35a2810-7170-restaurado-e-alfa-repetido-o-6960-ainda-exige-os-prefixos-28102026)). `rl37a2810` e `li37a2810` analisadas: relógio do Xenon e controles dão teto C de 13,81 a 14,10 ms no 6960, acima da meta 11,5; com alfa, folga ideal 3,82 a 3,84 ms. Primeira parte do `BT3_GS_LOTES` com imagem igual nos 22 quadros dos quatro pares, recursos íntegros; vale fazer o envio durante a gravação, ainda não feito, sem ganho real integrado e desligado por padrão ([seção 39](plano/F5/08-gravacao.md#39-rodadas-rl37a2810-e-li37a2810-o-teto-medido-sustenta-o-envio-durante-a-gravação-com-imagem-igual-29102026)). Segunda parte experimental implementada sob `BT3_GS_LOTES`, uma faixa CPU por vez com GPU assíncrona e barreira conservadora de DATE; provas, restrições e rodadas preparadas em [40](plano/F5/08-gravacao.md#40-segunda-parte-dos-lotes-uma-faixa-cpu-por-vez-e-a-gpu-durante-a-gravação-29102026), sem imagem D3D ou ganho real medidos. Build normal com a desmontagem da main `c3dcc4d` nos 348 objetos ([38](plano/F5/08-gravacao.md#38-o-relógio-da-gravação-no-xenon-e-a-primeira-parte-do-bt3_gs_lotes-28102026)); o zero continua reprovado, a exceção E não foi aprovada. Permanecem os limites da seção 34; a 9 concluída no console, com o preto de Namek no fechamento de gaps ([F8/pendencias](plano/F8/pendencias.md)); a 10 preparada no WSL, sem rodar ([10](plano/F5/10.md)); aceite continua zero longas no combate Rodada `le40a2910`/`im40a2910` (30/10): a build com o `BT3_GS_LOTES` atrasa imagens mesmo com as duas partes desligadas e, com o envio, metade delas; os lotes ficam fora da primeira release. O alfa (`BT3_ALFA_ORIGEM`) empatou no tempo com a normal e deu as 22 capturas iguais: vira o padrão de compilação. | [plano/F5/00-escopo.md](plano/F5/00-escopo.md), [08-threads](plano/F5/08-threads.md), [08-degrau2](plano/F5/08-degrau2.md), [08-gravacao](plano/F5/08-gravacao.md) |
| F6 | concluída no WSL (29/10/2026): etapas 1 a 6 provadas no console (o estado do som, as redes de teste, a camada do XAudio2, os efeitos, o ADX em blocos sem esperar o disco e o filme direto à textura); a 7 (o filme com som, [07](plano/F6/07.md)) e a 8 (a Guide no som e a deriva, [08](plano/F6/08.md)) feitas no WSL, com as capturas e o boot passando no console em 28/10 e o resto das provas de filme e escuta fora do plano por decisão do mantenedor ([F8](plano/F8/pendencias.md) item 10); a 9, depois do ensaio de 28/10, teve as oito lacunas de ferramental corrigidas e os 15 casos refeitos com saída 0 em 29/10, e o `mpeg2test` dispensado pela decisão 31 ([09, seção 7](plano/F6/09.md#7-lacunas-da-rodada-a989c9b5-2810)); da lista de console da 9 só ficam a sessão longa e a saída pela Guide, na sessão final do fechamento ([F8](plano/F8/pendencias.md) item 11) | [plano/F6/00-escopo.md](plano/F6/00-escopo.md) |
| F7 | escopo aprovado (decisão 28); etapa 1 com manifesto, denominadores e verificador; pilotos medidos no Deck em 29/10: Missão 0, marco 29/30 e Episódio 0 aprovados; transformação executada, reprovada na memória; rejulgada sem emulador com as quatro regras do verificador (29/10, noite): os sete pontos aprovados nos dumps preservados, aceite pelo `roteiros.sh` pendente. Reserva revista: 360 a 500 h de máquina serializada; cenário Deck + WSL com 20% serial: 216 a 300 h de parede, velocidade relativa ainda sem medida; etapa 2 (receitas de cartão nativo e verificador de save) provada na x86 e na PPC em 11 marcos ([02](plano/F7/02.md)); etapa 4 (29/10): plano por famílias, censo de carga do elenco em 35 casos (x86 35/35, 349 pares), lote retomável pronto e desarmado: as etapas 4, 5 e 6 ficam para depois da primeira release, com a PPC por amostra (decisão 35) ([04](plano/F7/04.md)) | [plano/F7/00-escopo.md](plano/F7/00-escopo.md), [01](plano/F7/01.md), [02-pilotos](plano/F7/02-pilotos.md) |
| F8 | escopo aprovado em 29/10/2026 (decisão 33): sete etapas, da integração do que está em branch (queda, logs, nomes em inglês, conversão no console, ISO versão 3) à publicação; a abertura do repositório só listada. Feitos na main: avisos da ISO, ícones do 360 e 16:9 por padrão. Etapa 5 (pacote, verificador, README do usuário e regras das issues) pronta em branch, esperando a auditoria do mantenedor. **Publicadas:** 1.0.0 e 1.0.1 (01/11), 1.0.2 (03/11) e 1.1.0 (09/11). Em 11/11 no console: pendência 20 aprovada; mods com controle e pacote aprovados e os soltos em subpasta recusados (pendência 22, build corrigida pronta) | [plano/F8/00-escopo.md](plano/F8/00-escopo.md), [pendências](plano/F8/pendencias.md), [16:9](plano/F8/16x9.md), [brilho](plano/F8/05-brilho.md), [escala](plano/F8/09-escala.md), [publicação](plano/F8/06-publicacao.md), [diagnóstico do desfoque](plano/F8/14-desfoque.md) |
| F9 | em andamento (11/11/2026): etapa 1 (base v0.1.37) e etapa 2 (Tag Team nativo no BT3, sem online, 08/11) entregues; etapa 4 (o BT4 no console, parte A) em andamento: imagem completa do B14 com os ícones do Xbox, banco de carga aprovado (1.935 casos, 68 arenas alcançáveis), leitor do 360 e pilotos menu, duelo e equipe com x86 igual à PPC, e os cinco controles do BT3 pelo leitor aprovados; faltam o complemento de save do BT4, os ambientes de console, o tamanho do pacote e a conferência de fechamento. Etapa 3 (lacunas do combate, parte B) depois da 4. O branch `bt4-integracao` (12/11) reúne o `dev` (1.1.0) e a `bt4-etapas34` (pendência 26 do `dev`), e é a base dos próximos testes de console do BT4. As cinco recusas (arenas 11 e 46, câmera 02209) viraram normais na 1.2.0 (decisão 40, nota de 15/11); segura a primeira release com BT4 a decisão sobre as mudanças novas do Tag Team e do BT4decomp ([pesquisa 08](pesquisa/08-upstream-tag-team.md)) | [plano/F9/](plano/F9/) e decisão 40 |

### F4, etapas (13/10/2026)

Escopo, as quatro redes de cobertura e o critério da F4 em [plano/F4/00-escopo.md](plano/F4/00-escopo.md). Cada
etapa tem o seu arquivo; um agente que trabalha numa etapa lê este índice e o arquivo dela.

| # | Onde | O que | Critério | Estado | Arquivo |
|---|---|---|---|---|---|
| 1 | WSL | Inventário das 77 chamadas (id, seção, formato, leitores), censo do `--disco` por faixa, verificador `unpacks.py`, uma tabela de formatos só em `conv.c` | toda chamada com formato proposto; `unpacks.py` lista as pendentes | concluída | [01-02](plano/F4/01-02.md) |
| 2 | WSL | Guarda em `sprite.c` (`PORT_BIG_ENDIAN`); Dragon Net Battle escondido no 360 e nos roteiros | a PPC sem mapa para com "sem conversor em MainMenu_Init"; a `.text` da x86 inalterada | concluída | [01-02](plano/F4/01-02.md) |
| 3 | console | Save em `game:\saves` robusto: gravação em temporário e troca de nome, `fclose` conferido | salvar, sair e abrir de novo: o título tem Continue e a opção volta como estava | concluída | [03](plano/F4/03.md) |
| 4 | WSL | Roteiros de controle em texto, ancorados na troca de tela; desbloqueio de tudo no headless; um roteiro por modo | cada roteiro repete na x86 as telas de referência; o "sem conversor" do `--mapa` é igual ao inventário | concluída | [04](plano/F4/04.md) |
| 5 | WSL | Especificações e conversores do caminho essencial: menu principal, submenu do Duelo (`DuelMenu`), Duelo (personagem, time, estágio), Treino, Opções com o save delas | `--disco` 100% nessas faixas; `--mapa` sem divergência; PPC sem mapa igual à x86 em cada roteiro | concluída | [05](plano/F4/05.md) |
| 6 | WSL | Rasterizador x86 e PPC nas telas essenciais | PPM idênticos | concluída | [06](plano/F4/06.md) |
| 7 | console | Caminho essencial no console, pelos roteiros (`BT3_ROTEIRO`) | mesmas telas da x86; capturas no patamar da F3; nenhuma queda | concluída | [07](plano/F4/07.md) |
| 8 | WSL e console | Save entre builds (PPC e 360) | os dois sentidos carregam; save de PC cai no fluxo de "dados danificados" do jogo, sem queda | concluída | [08](plano/F4/08.md) |
| 9 | WSL | Os outros modos pela mesma linha de produção (9a História, 9b Ultimate Battle e 9c os demais) | `unpacks.py` sem pendência; `--disco` 100% em todas as faixas de menu | concluída no WSL, até a 9c-4; limites de execução e imagens nas notas; rodada completa no fim da F4 | [09a](plano/F4/09a.md), [09b](plano/F4/09b.md), [09c](plano/F4/09c.md) |
| 10 | console | Sessão de 30 min com o mantenedor pelos modos | o critério da F4 sem queda | concluída | [10](plano/F4/10.md) |

### F9, BT4 e tela dividida (decisão 40)

| Etapa | Entrega | Estado |
|---|---|---|
| 1 | Merge da v0.1.37, licença AGPL-3.0, preservação do 360 e comparação com a 1.0.2 | aprovada no WSL em 05/11/2026; XDK e console pela revisão, [01-base](plano/F9/01-base.md) |
| 2 | Merge do Tag Team nativo, BT3 e BT4 por perfil e tela dividida local, sem online nem voz de rede no 360 | aprovada no escopo fechado em 08/11/2026: integração local e regressão BT3; pendências BT4 na bt4-etapas34, [02-tagteam](plano/F9/02-tagteam.md) |
| 3 | Lacunas BT4 e quatro pacotes a partir do BT4decomp | por fazer |
| 4 | Conversão do BT4 no PC, partes de até 4 GiB e escolha pelos dados num único default.xex | por fazer |
| 5 | Medidas de uma a quatro vistas no console e cortes guiados pelo custo, sem mudar a luta | por fazer |

## 6. Riscos principais

1. **Desempenho no Xenon.** No PC, softfloat e interpretador de VU1 dominam o frame. F2 existe para medir isso antes de investir em gráficos.
2. **Endianness.** Arquivos usados como structs, cerca de 210 KB de tabelas do ELF, 167 bitfields, 60 unions.
3. **Compilador.** Se nenhum candidato do F0 servir, reescrever partes para C89 é caro.
4. **Upstream instável.** O mantenedor é um só e muda o código rápido. Por isso o merge do upstream é manual e de propósito, nunca automático.
5. **Toolchain.** O wine da imagem vem do master sem tag. Fazer backup da imagem antes de qualquer rebuild.
