# Provas da 1.2.0, sem publicação

Branch `rel-1.2.0`, versão `1.2.0` em `port/x360/package/versao.env`. Este documento registra as provas feitas no WSL
(emulador e conversores de PC) e o que ainda depende do console. Nenhuma tag, build XDK, envio ao console ou publicação
nesta etapa. O relatório de execução ficou fora do Git, no ambiente de provas do WSL.

As provas A e C rodaram no commit `472aac4c` e a B no `def28c86`. Do primeiro ao segundo só mudaram ferramentas de PC,
documentação e verificadores do pacote (`conv_linux.sh`, `converter_pc.py`, `pacote.py`, `pacote_confere.py`,
`pacote_pc.py`, `teste_pacote.py` e o guia), nada de `src/`, `include/` ou `port/` fora de `port/x360/tools`; então A e C
valem para os dois. Tudo rodou como serviço de usuário, as rodadas do emulador pela vez do WSL (no máximo quatro juntas), com a
estimativa de 4 a 6 h de máquina (a 1.1.0 levou 4h13 com quatro roteiros em paralelo) e o real de cerca de 4h30 de
relógio, mais uma rodada localizada do `f5_duelo`.

## O que entrou

591 commits sobre a `main` (`git log --oneline main..rel-1.2.0`). Em blocos:

- **Upstream v0.1.37 e Tag Team nativo** (`8aca0f99`, `f13fd93f`): incorporados preservando o backend do 360 e as
  conversões, com a licença AGPL-3.0 (decisão 40). Traz as telas novas `port_screen.c` e `port_tbo.c` e mudanças em
  `loading.c`, `gfx.c`, `gfxm_a.c`, `snd.c` e `dialog.c`.
- **BT4 B14 Rev2** (decisão 40): sequência de ramos `bt4-*` consolidada (integração do `dev` de 1.1.0 e depois, câmera
  da pendência 33, pré-carga da seleção, luz dos modelos, GIF por vértices, paleta direta, cópia antes da espera). A
  paleta direta e a cópia antes da espera viram padrão 1 no 360 (`a752edb6`).
- **As cinco receitas de teste do BT4 viram normais** (`71b73e1d`): lista explícita pelo caminho; a imagem da release
  sai sem a marca de teste e sem `environment.txt` (`308dba3e`). O jogador copia só os três arquivos
  (`bt4-x360.000`, `.001` e `.idx`).
- **Conversor de PC** (`030dee28` e os de `25ec0ecf` a `def28c86`): Windows e Linux, com `conv_tool` e `conv_bt4.so`
  pelo zig, e o pacote com `pc-converter/windows` e `pc-converter/linux` no lugar do `pc-tools` da 1.1.0
  (ver `plano/F8/06-publicacao.md`, seção 10).
- **Pendência 40** (`5ca4b0f0`): a seleção de saga do BT4 lê só a seção 33 para as oito sagas (correção em
  `src/menu/menu_b_d.c`, sob `PORT_BIG_ENDIAN`, com teste no host e três mutantes). Só o console prova (ver
  "Pendente no console").
- `versao.env` em 1.2.0 (`eb22df0d`).

## A. A imagem normal do BT4

ISO de entrada: a B14 Rev2 inglesa do próprio usuário. Builds x86, x86r, ppc, x86a e ppca do `472aac4c`, carimbo
`472aac4c diff:da39a3ee5e`, 194 s.

| # | Prova | Resultado | Tempo |
|---|---|---|---|
| A1 | `imagem_bt4.py` sem `--teste` | sem pendências; `convertido=116673, cru=5` (as cinco da lista convertidas); rodapé com flags 0; JSON da cauda sem `test` nem `test_entries`; 2 partes | 89 s |
| A1b | `imagem_bt4.py --teste` | `convertido=116668, cru=5, teste=5`; flags 2; `test_entries` com as cinco | 78 s |
| A2 | comparador novo normal contra teste | OK: tamanho lógico igual (5917523968); parte `.000` idêntica; na `.001` só 2 setores de 2048 diferem, ambos na cauda (a partir de 5914853376): o `native-disc.json` e o rodapé (flag e CRC); roster e tabelas 0 e 1 iguais | 6 s |
| A3 | `teste_imagem_bt4.py` | `TESTE OK`; negativos recusados (SLUS estragado, ISO truncada, tamanho fora de setores, saída existente, temporário existente, modo normal com pendências com a lista vazia) e 4 mutantes vistos falhando | 252 s |
| A3b | `teste_liberadas_bt4.py` | `TESTE OK`; 3 mutantes vistos falhando (lista aceita qualquer caminho, modo normal sem a lista, passa sem conferir a receita) | <1 s |
| A4a | ensaio do `duelo` com a imagem normal, sem `BT3_IMAGEM_TESTE`, x86 e PPC (sem mapa) | rc=0 nas duas até a luta e o fim do roteiro; rastro igual (39 linhas); 2 de 2 imagens idênticas | 480 s |
| A4b | idem, modo `menu` | rc=0; rastro igual (31 linhas); 2/2 imagens idênticas | 604 s |
| A4c | idem, modo `equipe` (Tag Team, `f9_equipe2`) até a saída limpa | rc=0; rastro igual (11 linhas); 2/2 imagens idênticas | 1030 s |
| A4d | a imagem de **teste** sem `BT3_IMAGEM_TESTE` (modo `menu`) | recusada nas duas (rc=2): `B14 Rev2 recusada: imagem de teste exige BT3_IMAGEM_TESTE=1 no environment.txt` | 506 s |

sha256 da imagem normal do BT4 (`bt4-x360`):

- `.000` (4026531840 bytes): `bfdb041e873ae89480a48e05fd6f1c3c74a03132ffb4b56e1dcf02c583105f52`
- `.001` (1890992128 bytes): `4d018e80cdce6ced4aef605d058fc7c888fd77ac995ed3ccfa4bf2a6d3197804`
- `.idx` (56 bytes): `b78a1465ece0ab47e154133287a1474b50e591214a2996ee6d9aa380157441a4`

Da imagem de teste: `.000` igual à normal; `.001` `fdab16060042a0445e472e0dd5b24495eecc69153fc83dfdd9f76144f32aa891`;
`.idx` igual.

O que A4 não prova: o duelo do roteiro não escolhe as arenas 11 e 46 nem a câmera 02209, então o jogo não usou, na luta,
as cinco entradas liberadas. Elas estão provadas por A2 (convertidas, byte a byte iguais às da imagem de teste, que já
tinha sido aprovada no console).

## B. O conversor de PC no Linux (em `def28c86`)

`conv_tool` do gcc em `port/build/conv_tool` (a árvore exige; sha256 `ffa6b38c...94f3`).

| # | Prova | Resultado | Tempo |
|---|---|---|---|
| B1 | `convert_iso.py` direto com o `conv_tool` do gcc | referência: sha256 `19519bde0282579b09adf05444797b3800036fb190086921b7fd815d94dd0ae2` | 59 s |
| B2 | `converter_pc.py` sobre a árvore (BT3) | `bt3-x360.iso` com o mesmo sha256 do B1 (idêntico byte a byte); `all done`; manda copiar `bt3-x360.iso` | 62 s |
| B3 | `converter_pc.py` sobre a árvore (BT4; `conv_bt4.so` ainda não existia, a biblioteca saiu do gcc) | `.000`, `.001` e `.idx` com os mesmos sha256 da imagem normal de A; nenhum `environment.txt`; mensagem final manda copiar os 3 arquivos | 77 s |
| B4 | `pacote_pc.py --sistema linux` (zig 0.17.1 pelo pip, venv em `local/pc-cache`) | 54 arquivos, 1426150 bytes; zip de 468105 bytes, sha256 `d32b24614d6121394460ecd7349244f37d97bc45012900340f3a4b94c363a734`; `conv_tool` do zig `985c5634...b193`, `conv_bt4.so` `fd81d8a0...6256219` | 29 s |
| B5 | de dentro do pacote, `sh converter.sh` com a ISO do BT3 | `all done`; `bt3-x360.iso` sha256 `beb738b5711046a03f92eba7b71a9d95f16b97d9b670c75376f80d436842f1ee`, que **difere do B1 em exatamente 32 bytes**: os do SHA-256 do `conv_tool` gravado na marca (offsets 4060273 a 4060304). Na ISO do B1 está o do gcc (`ffa6b38c...`), na do pacote o do zig (`985c5634...`). `cmp -l` conta 32 | 62 s |
| B6 | de dentro do pacote, `sh converter.sh` com a ISO do BT4 | `.000`, `.001` e `.idx` com os mesmos sha256 da imagem normal de A (o `conv_bt4.so` do zig dá o mesmo resultado que o do gcc); sem `environment.txt`; mesma mensagem de 3 arquivos | 61 s |

Leitura: a diferença de 32 bytes do B5 é esperada (a marca guarda a identidade do `conv_tool` que converteu,
e o do pacote é outro binário); o console confere só magia, versão, tamanho e origem da marca, não essa identidade.

Verificador visto falhando: a comparação por sha256 e `cmp` aponta a diferença de 32 bytes do B5 e a diferença do
`.001` da imagem de teste contra a normal (A2).

## C. Regressão do BT3 (conferência reduzida, como a 1.1.0)

Builds x86 e PPC (sem mapa) do `472aac4c`; `SEMMAPA=1 IMG=1 SOM=1`, quatro roteiros em paralelo nas quatro vagas, com
`BT3_DOIS=1` no `f7_dividido`. Referências de telas: as que a 1.1.0 usou (`f5_duelo` 69 linhas, `historia` 66, `opcoes` 63)
e a `f7_dividido.telas` ampliada da 1.1.0 (193 linhas, sha256 `048aac5f...`), numa pasta própria para não mexer nas
compartilhadas. A x86 mudou (BT4, Tag Team, merge da v0.1.37), então a rodada foi inteira nos dois lados, sem
`REUSA=x86`.

| Roteiro | Resultado | Tempo |
|---|---|---|
| `opcoes` | `tudo certo`: 63 linhas iguais à referência, 11/11 imagens x86=PPC, memória, som (rede 2 e 4) | 1580 s |
| `historia` | `tudo certo`: 66 linhas, 14/14 imagens, memória, som | 4073 s |
| `f7_dividido` (`BT3_DOIS=1`) | `tudo certo`: 193 linhas, 16/16 imagens, memória, som | 4321 s |
| `f5_duelo` | 1a tentativa: FALHA da PPC sem mapa (`timeout` 124 aos 3371 s, a 13 linhas do `fim`; o `journald` do WSL registra "Time jumped backwards" nessa hora, então o corte veio antes dos 3600 s de TP). Rodada localizada, `REUSA=x86 TP=7200`, só a PPC refeita sobre as saídas da x86: `tudo certo`, 69 linhas, 13/13 imagens, `f5` alcançado (KO no vblank 11478, volta à tela 4), memória em 7 pontos, som (16935 linhas) | PPC 3352 s; rodada localizada 5248 s |
| `save_mc.sh` e `confere_save_mc.py` | `RC_SAVE_MC=0`, o `_new` recuperado é o save de A byte a byte, `tudo certo` | 630 s |
| variante PPC `BT3_TESTE_VU0_NATIVO=1` (build nativa, mesmo commit; x86 da mesma origem, `.text` com o mesmo sha1) no `f5_duelo`, `REUSA=x86 TP=7200` | `tudo certo`: 69 linhas, 13/13 imagens x86=PPC, memória igual nos 7 pontos | 4052 s |

sha1 da `.text` da x86 (`objcopy -O binary --only-section=.text` sobre `port/build/x86/bt3_x86`):
`a64bb75a993cef26c39411b4bc0dbee63b4a759e` (binário `dabe043c818f1cce94f27379a08a180bce40c952`). A da 1.1.0 era
`94fe2737c0b9f6663ca659685be77a7cd1d36659`: mudou, como esperado (BT4, Tag Team, otimizações). A build da variante VU0 tem
o mesmo sha1 (build reprodutível).

### Imagens contra a referência da 1.1.0

A x86 da 1.1.0 (carimbo `3a94f911`, `.text` `94fe2737...`) capturou as mesmas imagens nos mesmos quadros. x86 1.2.0 contra
x86 1.1.0 (a PPC é igual à x86 em todas): `opcoes` 11/11 iguais; `historia` 14/14; `f5_duelo` 12/13; `f7_dividido` 15/16.

Diferem exatamente duas imagens, as **`marca_ponto_carga`**: a do `f5_duelo` (quadro 4588, vblank 5142) e a do
`f7_dividido` (quadro 4614, vblank 5168), com 229376 pixels cada (os 512x448 de toda a área da luta). Nas duas o rastro de
telas e os vblanks são idênticos aos da 1.1.0; muda o conteúdo desenhado. Na 1.1.0 o quadro é a entrada da luta (fade
escuro, só o cenário e os lutadores); na 1.2.0 ainda aparece um véu colorido (azul no `f5_duelo`, verde no `f7_dividido`) e
um sprite de tela de carga (o Goku comendo à mesa no `f5_duelo`; flechas e um personagem no `f7_dividido`). Todas as outras
imagens da luta (pontos de pausa, técnica, retorno, resultado) são iguais às da 1.1.0.

Bisseção (x86 construída por commit, a mesma lista de imagens): `f9102467` (antes do merge) gera a imagem igual à da 1.1.0;
`8aca0f99` ("Incorpora a v0.1.37 preservando o backend do 360") gera a da 1.2.0, e as builds `bt4-base` (`14cc68f2`),
`bt4-integracao`, `bt4-etapas34` e `bt4-tagteam` também. A diferença entra com o merge do upstream v0.1.37 (o diff mexe em
`src/sys/loading.c`, `gfx.c`, `gfxm_a.c`, `snd.c` e `dialog.c`), não com as otimizações do Tag Team. A causa exata (que linha
de `loading.c` deixa o véu e o sprite de carga um quadro a mais na tela) **não foi isolada**: é a explicação provável, não
provada. Aguarda o julgamento do mantenedor (ver "Pendente no console", item c).

## Verificadores vistos falhando

- Comparador de imagens do BT4 (A2): quatro cópias estragadas (um byte numa entrada da lista, um byte numa entrada fora da
  lista, um byte no roster da cauda, e a imagem de teste no lugar da normal), todas com saída 1; o par normal contra normal
  passou.
- `teste_imagem_bt4.py`: 4 mutantes. `teste_liberadas_bt4.py`: 3 mutantes. A recusa A4d.
- `confere_save_mc.py`: três cópias estragadas dos arquivos preservados (`teste_mc` da PPC com uma falha, gdb do B2 sem chegar
  ao menu, sequência de estados do B1 com um estado trocado), todas `FALHA` com saída 1.
- B: `cmp` e sha256 apontam os 32 bytes do B5.
- `roteiros.sh`: pegou de verdade a PPC do `f5_duelo` cortada (FALHA, saída 1), e a rodada localizada saiu `tudo certo`.

## Não ficou provado

- Imagem D3D/Xenos, mipmap, VMX128 e desempenho no console (só o console prova; o rasterizador de software não reproduz).
- Sessão longa, filmes, elenco completo, transformações, torneio, evolution, datacenter, shenlong, treino etc.: fora da
  conferência reduzida, como na 1.1.0.
- As cinco entradas liberadas do BT4 em jogo (A4 não passa por elas; só A2).
- `bt4_duelo_pesado` e `tag_q4` não foram rodados; o Tag Team ficou coberto só pelo `equipe` do ensaio (A4c).
- A causa exata das duas imagens `marca_ponto_carga`.
- B só foi feita em Linux x86_64 com o Python do WSL (Ubuntu 24.04); o pacote não foi testado em outra distro, nem o de
  Windows.

## Limpeza e disco

Antes, 665 GB livres no disco do WSL; as rodadas ocuparam cerca de 47 GB. Apagadas as imagens, ISOs convertidas, rastros,
mapas, gravações e memórias das rodadas julgadas; ficam os logs, as tabelas e as imagens PPM pequenas (47 GB para 840 MB).
As worktrees auxiliares foram removidas. Livre depois da limpeza: 661 GB.

## Pendente no console

Tudo depende do console ou do mantenedor. Correção de 23/11: o pacote que o tester jogou (sem defeitos achados) foi
enviado em 15/11 por volta das 8h, antes do `030dee28` (12:04), do `308dba3e` (12:06) e da build do `.xex` da release
(12:09). Era a prévia: o conversor de Windows de 13/11 (imagem do BT4 com `--teste` e `environment.txt` com
`BT3_IMAGEM_TESTE=1`). O código do jogo do `bt4-consolidado9` para a ponta só muda o número da versão, o literal partido
de `bt4_fluxos.c` e o `mkdir` do `conv_tool.c` no Windows; o caminho da imagem normal sem `environment.txt` continua sem
prova.

- [x] **(a) Tag Team no BT3** com a ISO convertida da release (a conversão pelo conversor de PC desta versão): feito pelo
  mantenedor no console em 29/11, build 472aac4c (o mesmo código desta ponta), "tá ótimo".
- [x] **(b) BT4 sem `environment.txt`**: abrir direto no BT4, com save novo em `saves\bt4`; conferir o desbloqueio inicial,
  o Dragon History e a primeira saga. É a prova da pendência 40 (correção em `src/menu/menu_b_d.c`, commit `5ca4b0f0`),
  que no WSL só tem o teste no host. Feito pelo mantenedor no console em 29/11 (build 472aac4c, sem `environment.txt`,
  `saves\bt4` novo, USA e BT4 na pasta): abriu direto no BT4, desbloqueio inicial, Dragon History e primeira saga, "tudo ok".
- [x] **(c) A diferença de `marca_ponto_carga` contra a 1.1.0** vem do upstream (`src/sys/loading.c`,
  `Port_GsMarker(PORT_2D_LOADING)`): aprovada pelo mantenedor em 20/11.

## Publicação (29/11/2026)

Pela decisão 46, a alpha saiu primeiro, como pre-release, e a 1.2.0 logo depois, como Latest.

| Release | Tag (commit) | Zip | SHA256 do zip |
|---|---|---|---|
| BT3 Xbox 360 1.3.0-alpha | `bt3-x360-v1.3.0-alpha` (19eeba82, ramo `conv-global`) | `bt3-x360-1.3.0-alpha.zip`, 200 arquivos | `a82ddcaf587680a3c057388d8dfa34ac7489379d9d1a4fc95a9c3317ebc7e636` |
| BT3 Xbox 360 1.2.0 | `bt3-x360-v1.2.0` (f3d92353, ramo `rel-1.2.0`) | `bt3-x360-1.2.0.zip`, 154 arquivos | `361194451dcba353dc2e38f3260c928e41d77089187e6c7da3a223a2db4c8bab` |

- Os dois `default.xex` finais abriram no console até a primeira luta (mantenedor, 29/11). O da 1.2.0 tem o código do
  472aac4c testado; o dump do `imagexex` só muda no carimbo e nos checksums.
- O conversor de PC de dentro de cada zip (Linux) converteu no WSL: BT4 igual nas duas versões e igual ao do console;
  USA igual, menos os 64 bytes da identificação do conversor na marca; Latino e BR da alpha iguais às imagens que
  rodaram no console.
- Os zips baixados da página pública deram o mesmo SHA256, e os `SHA256SUMS.txt` conferiram (153 e 199 arquivos).
- Uma linha do plano F9 com o IP do WSL na rede de casa e o apelido do ssh ficou no histórico dos dois ramos (IP
  privado, sem alcance de fora); o mantenedor preferiu publicar assim a reescrever as releases, e a linha saiu da ponta
  num commit logo depois das tags.
