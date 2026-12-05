# Releases 1.2.3 e 1.3.3-alpha (05/12/2026)

As decisões 54 a 56 no Tag Team do 360, aplicadas sozinhas sobre cada versão publicada: as opções ficam salvas, a pausa
dos especiais segue a câmera (padrão novo), a luta começa sem limite de tempo e a seleção do team setup e da escolha de
dificuldade da CPU fica legível. Ramos `rel-1.2.3` (de `rel-1.2.2`) e `rel-1.3.3-alpha` (de `rel-1.3.2-alpha`), cada um
com os seis commits do `dev` por cherry-pick (decisões 54, 55 e 56, a correção do tempo em `sessao_local.c`, o guia e o
registro da validação), a versão no `versao.env` e as frases de versão e do Tag Team no README do pacote, aprovadas
pelo mantenedor. O processo é o da [1.2.1](release-1.2.1.md).

## Provas

- Build do XDK das duas sem erro. O `.dat` e o `.swap` saíram idênticos aos das versões 1.2.2 e 1.3.2-alpha (as tabelas
  não mudaram). A tabela de trocas e o catálogo do BT4 vieram das mesmas cópias conferidas por md5 da 1.2.1.
- Console (mantenedor): a build do `dev` com as três decisões, jogada no Tag Team (opções salvas entre aberturas, pausa
  seguindo a câmera, luta sem limite, seleção legível), depois o `.xex` final da 1.2.3, que ficou no console. A
  1.3.3-alpha não foi ao console, por escolha do mantenedor: o código do Tag Team é o mesmo nas duas linhas.
- Sem rodada no Xenia: a mudança é só de opções e menus do Tag Team, que o mantenedor jogou à mão.
- Cada zip difere do publicado da versão anterior só no `default.xex`, no `README.txt` e no `SHA256SUMS.txt`.
- O `pacote_confere.py` recusou a primeira redação do README, que citava o nome do arquivo de opções (o padrão de texto
  de diagnóstico pega `BT3_` sem distinguir maiúscula). O README e as notas passaram a dizer só "a pasta de saves".

## Publicação

A alpha saiu primeiro, como pre-release, e a 1.2.3 logo depois, como Latest (o mesmo padrão da decisão 46).

| Release | Tag (commit) | Zip | SHA256 do zip |
|---|---|---|---|
| BT3 Xbox 360 1.3.3-alpha | `bt3-x360-v1.3.3-alpha` (2cef65c8, ramo `rel-1.3.3-alpha`) | `bt3-x360-1.3.3-alpha.zip`, 200 arquivos | `f97616a0d9b5f5fb55eb610d0ba54d464bffd40b92b114fbe5161ecf498ea108` |
| BT3 Xbox 360 1.2.3 | `bt3-x360-v1.2.3` (d3ef7038, ramo `rel-1.2.3`) | `bt3-x360-1.2.3.zip`, 154 arquivos | `9da0acf29be2a357c9f435a955f704acf6382d96792076ab4d9ba2b473a4946e` |

- Cada tag está no commit do README, um depois do commit que gerou o `.xex` (carimbos `0821ede6` e `5794b132`); entre os
  dois só muda o README do pacote. O zip leva o binário testado no console.
- Os zips baixados da página pública deram o mesmo SHA256, e os `SHA256SUMS.txt` conferiram (199 e 153 arquivos).
