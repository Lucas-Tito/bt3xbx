# Releases 1.2.1 e 1.3.1-alpha (02/12/2026)

Só a correção da issue #7 (decisão 52: o ultimate do Goku Ultra Instinct -Sign- congelava o BT4), aplicada sozinha sobre
cada versão publicada, sem o que o `dev` juntou depois. Ramos `rel-1.2.1` (de `rel-1.2.0`) e `rel-1.3.1-alpha` (de
`conv-global`), cada um com a correção (`b6dc46d6` por cherry-pick), o registro da validação na decisão 52, a versão no
`versao.env` e as frases de versão do README do pacote aprovadas pelo mantenedor. Na alpha, o README e as notas dizem,
a pedido do mantenedor, que ela não é recomendada para quem só quer jogar a ISO original do BT3 ou do BT4.

## Provas

- Build do XDK das duas: 360 de 360 fontes sem erro. O `.dat` e o `.swap` saíram idênticos aos das versões publicadas
  (as tabelas não mudaram). A tabela de trocas (`build/x360/f2/elftipos/trocas.tsv`, fora do git) e o catálogo do BT4
  (`port/build/catalogo-bt4.cat`) vieram de cópias conferidas por md5: as das builds anteriores e a do zip da 1.3.0-alpha.
- Xenia (headless, GPU nula, `xenia.py`): 8 de 8 aberturas até o fim, sem linha da guarda do `Mathf_WrapAngle`: os dois
  cenários do save do mantenedor que travavam (Goku 220 contra Gohan 13, arena 23), o `f5_duelo` da USA e o
  `gs-traje0` do BT4, em cada build; carimbo e versão conferidos no diário.
- Console (mantenedor): a build da correção (`b6dc46d6`), depois o `.xex` final de cada versão, com o ultimate contra o
  Gohan até o fim da luta; os diários coletados não têm linha da guarda, de diagnóstico nem de exceção.
- Cada zip difere do publicado da versão anterior só no `default.xex` e no `README.txt`.

## Publicação

A alpha saiu primeiro, como pre-release, e a 1.2.1 logo depois, como Latest (o mesmo padrão da decisão 46).

| Release | Tag (commit) | Zip | SHA256 do zip |
|---|---|---|---|
| BT3 Xbox 360 1.3.1-alpha | `bt3-x360-v1.3.1-alpha` (53c35763, ramo `rel-1.3.1-alpha`) | `bt3-x360-1.3.1-alpha.zip`, 200 arquivos | `57385765af2098d3de0ec4f988fa49a56159a0545e0c50a09c27ec9e32c1e7d3` |
| BT3 Xbox 360 1.2.1 | `bt3-x360-v1.2.1` (73b6b336, ramo `rel-1.2.1`) | `bt3-x360-1.2.1.zip`, 154 arquivos | `e2433462c3330992f508a5c96485aa880d967bcf88fea2ce9941f2944560e746` |

- Cada tag está no commit do README, um depois do commit que gerou o `.xex` (carimbos `5e030f56` e `2d1dccc9`); entre os
  dois só muda o README do pacote. O zip leva o binário testado no console, em vez de uma build nova que só mudaria o
  carimbo.
- Os zips baixados da página pública deram o mesmo SHA256, e os `SHA256SUMS.txt` conferiram (199 e 153 arquivos).
