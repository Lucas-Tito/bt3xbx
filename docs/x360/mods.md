# Caminho dos mods

Desenho de 07/11/2026, antes da implementação. O pacote é a opção recomendada.
Mods que substituem o executável exigem perfil próprio; BT4 não participa deste formato.

## Pacote v1

O conversor recebe a ISO base original e uma pasta no formato PC, com caminhos
`pzs3us0|1|2/NNNNN.bin` ou `disc/DATA/...`. Os nomes de `disc/DATA` são canônicos em maiúsculas. Não recebe executáveis, índices AFS
inteiros, caminhos absolutos, atalhos nem componentes `..`. A saída é uma pasta
nova, copiada para `gamedata/mods/`: `bt3-mods.idx` e `bt3-mods.000` a
`bt3-mods.031`. Cada parte tem no máximo 0xfff00000 bytes, abaixo de 4 GiB.
Não há um arquivo por entrada no FATX.

Inteiros são LE, lidos byte a byte. Cabeçalho de 160 bytes: assinatura de 16,
versão (16), tamanho do registro (20), quantidade (24), partes (28), limite
(32), versão numérica da receita (36), tamanho lógico u64 (40), SHA256 da ISO original (48),
versão da receita pelo SHA256 do catálogo (80), SHA256 do índice (112),
reservados (144). O hash do índice usa seu próprio campo zerado.
Registros de 288 bytes, ordenados pelo caminho: caminho ASCII terminado em
zero em 128 bytes; descritor semântico do piloto de 112 bytes em 128;
SHA256 dos primeiros 240 bytes, com a posição lógica zerada, em 240; reservados em 272. O descritor guarda
posição lógica, tamanho, estado, nome da receita e hashes da saída e origem.
O hash de entrada é a identidade persistente do pacote. Excluir uma entrada
não muda a identidade das seguintes quando suas posições são recalculadas.

Arquivo com receita usa `IsoConv_Entrada`, inclusive recompressão e ícones.
Falha de receita recusa o pacote inteiro. Sem receita, preserva os bytes como
OPACO, igual ao piloto; o consumidor tipado continua sujeito às guardas do
piloto. Isso não aprova famílias experimentais novas. No boot o leitor confere
cabeçalho, base, catálogo, hash do índice, hashes dos descritores, ordem,
limites das entradas e tamanhos de todas as partes, sem ler seu conteúdo.
Não faz `Conv_Arquivo` na abertura. Entradas já convertidas aceitam leituras
parciais; a restrição do piloto a cargas inteiras permanece nos recursos crus. A ISO base é autenticada pelo conversor;
o console compara sua identidade original com a do pacote. Outra base recusa
com mensagem antes de iniciar o jogo, sem cair silenciosamente na pasta solta.

Na abertura, uma entrada com receita é lida inteira no buffer já existente e
conferida por `Hb_ConferirEntrada` antes de devolver o handle. Uma entrada
OPACO tem SHA256 calculado em blocos de 64 KiB antes da primeira abertura;
um byte por entrada guarda sucesso ou falha até o fim da sessão, sob a mesma
trava das leituras. Reabrir a entrada OPACO não recalcula o hash. Falha de
leitura, memória ou hash produz `mods: falha de integridade na abertura: CAMINHO`
no diário e chama a queda existente, sem devolver o handle nem bytes ao jogo.
A conferência de OPACO pressupõe o armazenamento estável após esse ponto,
como os demais arquivos do título; não permite trocar o pacote durante a sessão.
O registro persistente de avisos nunca dispensa essa conferência por sessão.

## Escolha e avisos

Sem a pasta `mods`, permanece apenas a consulta existente de `mods_no_boot`.
Com ela, uma auxiliar de boot inventaria os arquivos antes da thread do jogo,
enquanto a main apresenta quadros. Por caminho, a prioridade conservadora é
pacote, arquivo solto, ISO base. Ambos são contados e avisados se coexistirem.
Um pacote inválido bloqueia o início, mesmo com arquivos soltos disponíveis.

O pacote usa exatamente `ISO_CONV_HIBRIDO`. A pasta solta conserva a conversão
na abertura e o restante cru, com o aviso aprovado em vermelho e confirmação
somente por uma nova pressão de A. A tela antecede qualquer carga de mod.

`mods-vistos.bin` fica em `BT3_SAVES`, separado dos cartões. Contém versão,
quantidade, identidades SHA256 ordenadas e checksum do conjunto. Soltos usam
SHA256 do caminho relativo canônico e tamanho u64, com domínio próprio;
pacote usa domínio próprio e o hash da entrada. O conjunto é cumulativo:
tirar arquivos não avisa, nem esquece os já confirmados. Corromper ou truncar
o registro equivale a nenhum visto. Só confirma depois de A; grava temporário,
sincroniza e publica. Falha de gravação deixa o aviso para o próximo boot.
Não usa relógio. A consulta usa ordenação e busca binária, sem custo quadrático.

## Diagnóstico e prova

Linha estável, inclusive em `crash.txt`: `mods: pacote N arquivos (M sem receita), soltos K`.
Sem arquivos: `mods: nenhum`. Publicada antes de iniciar o jogo, independente
de diagnóstico habilitado. A medição dirigida usa 29 mil entradas, inclui
enumeração, identidades e registro, e separa tempo PPC de estimativa Xenon.
FATX e armazenamento reais continuam pendentes do console.

Os textos novos de recusa são propostas para auditoria, não textos aprovados.
Ambientes e resultados medidos constam do relatório da tarefa.

## Geração no PC

Com destino ainda inexistente:

```
conversor-bt3 --mods BASE.iso PASTA_MODS DESTINO
conv_tool --mods BASE.iso PASTA_MODS DESTINO
```

Copiar o conteúdo de DESTINO para a pasta `mods` sob `BT3_DATA`. O relatório
lista a receita por caminho ou `global/experimental (OPACO do piloto)` e os
totais. A chamada normal de conversão da ISO conserva os argumentos e a
receita anteriores. A versão `MOD_RECEITA` precisa subir quando mudar a
representação produzida; o catálogo sozinho não identifica mudanças de código.
