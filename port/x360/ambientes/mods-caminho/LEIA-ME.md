# Ambientes para a revisão no console

Sem envio nesta tarefa. Compilar o commit entregue e copiar cada modelo como
`game:\environment.txt`. ISO USA já convertida em `game:\bt3-x360.iso`;
`opcoes.txt`, de `port/x360/roteiros`, na raiz. Todos usam `BT3_NOMOVIE=1`.
Saves inéditos em três pastas próprias, sem reutilizar cartões de outras rodadas.
Nenhuma mudança no perfil BT4.

Os dados privados são gerados por `teste_mods_caminho.py preparar`, fora do git.
A pasta e os tamanhos medidos da rodada final estão no relatório de entrega.

- Controle: não criar `gamedata-mods-controle\mods`. Conferir `mods: nenhum`
  no diário e a chegada a Opções. Carga igual ao piloto, sem tela extra.
- Pacote: copiar somente `pacote\bt3-mods.idx` e `bt3-mods.000` para
  `gamedata-mods-pacote\mods`. São três arquivos lógicos, dois com receita e
  um opaco do piloto, em apenas dois arquivos FATX. Conferir aviso experimental
  aprovado, A, Opções e marca `mods: pacote 3 arquivos (1 sem receita), soltos 0`.
  Reabrir sem apagar `mods-vistos.bin`: não avisa. Para uma entrada inédita,
  usar o conjunto `prova-x86\pacote-novo` da mesma rodada; avisa uma vez.
- Soltos: copiar as três entradas completas de `origens` para
  `gamedata-mods-soltos\mods`, mantendo as subpastas. Conferir letras vermelhas,
  A segurado e B sem confirmar, nova pressão de A, Opções e marca com três soltos.
  Reabrir: não avisa. Acrescentar um arquivo novo, reabrir: avisa uma vez.

A pasta `soltos` de 29 mil entradas é uma sonda de metadados, com amostras
curtas da ISO e 24 mil nomes numa pasta. Não a usar num roteiro que carregue
os conteúdos: as amostras são deliberadamente incompletas. Para medir apenas
esse boot, usar uma cópia separada de `gamedata-mods-soltos`, sem roteiro,
parar na tela e sair antes do jogo. Seus números não representam uma cópia
jogável de um mod comunitário. O FTP desse censo é opcional na revisão;
para conferir a tela e as cargas bastam os três arquivos completos acima.

Negativos em cópias do pacote: truncar índice ou usar outra base deve impedir
o início. Adulterar payload deve provocar a queda ao abrir a entrada, com
`mods: falha de integridade na abertura: CAMINHO` no diário, antes de entregar
o handle ou qualquer byte ao jogo. Conferir um arquivo com receita e um OPACO.
O boot não percorre o payload. Corromper só `mods-vistos.bin` deve reapresentar o
aviso e continuar após A. Nunca alterar a ISO de referência nem os cartões.
O registro está ao lado dos saves, separado deles; deixá-lo entre a primeira
e a segunda abertura. Apagá-lo só para repetir deliberadamente o primeiro aviso.

Recolher `bt3xbx.log` e, se houver queda, `crash.txt`; ambos devem conter a
linha estável dos mods. Os textos de recusa do pacote são propostas descritas
no relatório. Aparência, armazenamento FATX, build XDK e tempo no Xenon ficam
para esta revisão no console.

O ensaio de custo usa `teste_mods_custo.py preparar`, fora do git, com 29 mil
entradas OPACO e 2.152.960.000 bytes de conteúdo, em dois arquivos físicos
(índice de 8.352.160 bytes, total 2.161.312.160 bytes). Não é pacote jogável:
serve só para cronometrar metadados. FTP opcional, separado dos três ambientes
acima. O ensaio compara `Mod_Abrir` anterior e atual; a medida PPC usa `~/vez.sh`.
