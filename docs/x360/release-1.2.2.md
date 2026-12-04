# Releases 1.2.2 e 1.3.2-alpha (03/12/2026)

Só as quatro correções da decisão 53 (divisões de float por zero que o 360 resolve diferente do PS2 e que mudam o jogo),
aplicadas sozinhas sobre cada versão publicada, sem o que o `dev` juntou depois. Ramos `rel-1.2.2` (de `rel-1.2.1`) e
`rel-1.3.2-alpha` (de `rel-1.3.1-alpha`), cada um com a correção (`26baa949` por cherry-pick), o registro da validação
na decisão 53, a versão no `versao.env` e as frases de versão do README do pacote aprovadas pelo mantenedor. O processo
é o da [1.2.1](release-1.2.1.md).

## Provas

- Build do XDK das duas sem erro. O `.dat` e o `.swap` saíram idênticos aos das versões 1.2.1 e 1.3.1-alpha (as
  tabelas não mudaram). A tabela de trocas e o catálogo do BT4 vieram das mesmas cópias conferidas por md5 da 1.2.1.
- Xenia (headless, GPU nula, `xenia.py`): em cada build, os dois cenários do save do mantenedor da decisão 52, o
  `f5_duelo` da USA e o `gs-traje0` do BT4 foram até o fim sem linha da guarda nem de exceção, com carimbo e versão
  conferidos no diário; na alpha, também o `f7_elenco_05` (na 1.2.2 esse roteiro não se aplica).
- Console (mantenedor): a build do `dev` com as quatro correções, em luta em time com derrotas e especiais (decisão 53),
  depois o `.xex` final de cada versão, jogado à mão sem problema.
- Cada zip difere do publicado da versão anterior só no `default.xex` e no `README.txt`.

## Publicação

A alpha saiu primeiro, como pre-release, e a 1.2.2 logo depois, como Latest (o mesmo padrão da decisão 46).

| Release | Tag (commit) | Zip | SHA256 do zip |
|---|---|---|---|
| BT3 Xbox 360 1.3.2-alpha | `bt3-x360-v1.3.2-alpha` (88876aaa, ramo `rel-1.3.2-alpha`) | `bt3-x360-1.3.2-alpha.zip`, 200 arquivos | `a8ee81abc6127e000e31c6988b0ba8f6208187f379f59b6998ae1e94119a3e6c` |
| BT3 Xbox 360 1.2.2 | `bt3-x360-v1.2.2` (33a11c33, ramo `rel-1.2.2`) | `bt3-x360-1.2.2.zip`, 154 arquivos | `5ca7e72b21d8870ce2552526acc16f86db62735f37ef77314570e6ccc251fb1c` |

- Cada tag está no commit do README, um depois do commit que gerou o `.xex` (carimbos `432dae5b` e `949edb54`); entre os
  dois só muda o README do pacote. O zip leva o binário testado no console.
- Os zips baixados da página pública deram o mesmo SHA256, e os `SHA256SUMS.txt` conferiram (199 e 153 arquivos).
