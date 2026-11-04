# ISOs modificadas: dublagens em investigação

Medições locais de 4/11/2026, somente com imagens do usuário em `/srv/bt3/dados/iso/`. Executáveis USA intactos
não garantem compatibilidade de todos os pacotes. O [censo de recusas](dublagens-recusas.tsv) registra os motivos
individuais; o [contrato da conversão](03-conversao-console.md) descreve os limites e os ensaios.

| ISO | Tamanho | Diferenças AFS1 / AFS2 contra a USA | Onde foi testada e resultado |
|---|---:|---:|---|
| Latino, volume `DBZBT3VL_SIN_MODS` | 4.382.982.144 | 1.256 / 18.799 | PC e adaptador real no host: primeira recusa inicial 00004; 86 recusas no censo; pacote 00004 ampliado e conferido; recusa explícita do arquivo acima de 4 GiB no console; execução crua/PPC pendente |
| BR BETA2, volume `DBZBT3FULL4K` | 4.191.682.560 | 1.527 / 18.711 | PC e adaptador real no host: inventário inicial recusado por 3.400 entradas AFS1; índice extra aceito e limitado, sem id global; agora recusa 00450; 156 recusas individuais; execução crua/PPC pendente |

Nenhuma das duas está aprovada nesta fase. Não foram restauradas entradas da USA nem corrigidos dados da origem.
