# F8: conversão inicial da ISO no console

[Índice](../../plano.md) | [Pendência 2](pendencias.md) | [Decisões 23 e 30](../../decisoes.md)

## Contrato e igualdade

Nota de revisão de 5/11/2026: a decisão das ISOs modificadas passa a **41**,
reservando 40 para BT4/F9. A busca automática conserva a recusa e o caminho
do manifesto quando o arquivo único seguinte está ausente. O ensaio
`dublagens-r8/avisos-antes.log` reproduziu a falha antiga, de não suportada
para ausente; `avisos-final-preliminar.log` aprovou partes recusadas sem ISO
única, partes compatíveis e o mutante que restaura a sobrescrita. O leitor
também volta a distinguir marca zerada de bytes desconhecidos no log e
informa versão esperada 5 para modificadas, mantendo 4 na USA. Os quatro
diagnósticos e cópias com linhas adulteradas foram conferidos.

Novo texto proposto em uso para a falha de conversão, sem depender do log
público desativado: `This ISO contains unsupported or damaged data. Check
your source ISO and storage, then try again.` O Lucas revisará a frase.
`teste_iso_avisos.py` viu falhar a cópia que restaura a orientação antiga.

`conv/iso_conv.c` usa o mesmo `Conv_Arquivo`, a cobertura integral por byte e `Conv_Icones360` do PC. Não recompõe
BPE nem muda tabelas ou posições. São 3.327 entradas, incluindo as duas transições da versão 3. O inventário C
percorre DATA e os três AFS com limites conferidos antes da autenticação. A identidade SHA256 dos
3.020.816.384 bytes da USA original é calculada na mesma passagem da cópia/conversão e precisa bater antes
da publicação. O leitor não aceita ISOs arbitrárias ou modificadas. O SHA256 é C89, com inteiros u32, leituras por byte e vetores conferidos com hashlib.

A marca versão 3 contém também o hash do executável **PC**, que depende do compilador. Trocar esse campo pelo
hash do `.xex` impediria igualdade literal e alteraria o contrato. Por isso `preparar_iso_console.py` compila a
ferramenta PC no host e chama a função `marca` do instalador existente. Gera, sem dados do jogo,
`build/x360/iso/iso_selo.h`, `selo.bin` e `conv_tool`. `build_f2.sh` faz isso antes de chamar o XDK e embute o selo
no console. Os arquivos gerados ficam fora do git. Não se mudou a versão nem a interpretação de qualquer campo.

Para reproduzir **todos os bytes**, inclusive a procedência na marca, conservar a ferramenta dessa build:

```sh
python3 port/x360/tools/preparar_iso_console.py
python3 port/x360/tools/convert_iso.py /caminho/bt3.iso ~/bt3-x360.iso \
  --conv-tool build/x360/iso/conv_tool
```

Usar outra ferramenta compilada de fontes ou compilador diferentes pode produzir a mesma conversão com os
64 bytes de procedência distintos, como já acontecia entre duas instalações PC. Não se promete igualdade entre
instaladores diferentes. O ensaio nativo usa o mesmo selo e a mesma ferramenta da build em ambos os caminhos.

## Segurança e fluxo

- `iso360.c` mantém a busca preferindo uma convertida compatível. Sem ela, a original identificada leva ao novo
  fluxo. Uma imagem de outra região ou ilegível mantém o aviso existente. Uma convertida antiga não serve como
  origem: a autenticação integral recusa e pede a original intacta.
- A instalação e o SHA256 da original rodam na thread de hardware 2, antes de criar jogo/áudio.
  A leitora usa a 3; o SHA256 da saída e a escritora usam a 1. As threads 4 e 5 nunca recebem E/S.
  A main só apresenta, lê os dois contadores por operações interlocked e usa caixas assíncronas com buffers
  estáticos. A tela de progresso tem texto e barra, sem arquivo de fonte nem shader novo.
- A caixa pergunta se deve converter e seleciona Cancel por padrão. As frases em inglês foram **aprovadas pelo
  o mantenedor em 29/10/2026** e ficam num único arquivo `iso_avisos.h`. Não há nomes de chaves ou `ambiente.txt`.
- Antes da pergunta, uma thread apaga apenas `game:\bt3-x360.tmp`, o nome reservado para a instalação interrompida.
  Não há retomada parcial. Falha em removê-lo recusa a operação; cancelamento também descarta o parcial anterior.
- A origem abre somente para leitura, compartilhando somente leitura. Exige 3 GiB livres no volume de destino,
  além da original. `CREATE_NEW` cria exclusivamente o temporário, de 3.020.816.384 bytes, abaixo do limite FATX de
  4 GiB; os nomes têm menos de 42 caracteres. Não há pastas com milhares de entradas.
- Lê cada byte da original uma vez, converte entradas e insere o selo antes de escrever em ordem. O hash da
  original é atualizado antes de alterar o buffer, e o da saída antes de cada escrita. Identidade incorreta
  no fim descarta o temporário. `WriteFile`, sincronização, fechamento, reabertura e tamanho continuam conferidos.
- A reabertura relê os 3.020.816.384 bytes gravados e exige o mesmo SHA256 calculado na gravação. Compara também,
  literalmente, todos os índices antecipados (incluindo a tabela inteira do AFS2) e o selo.
- Só então fecha o temporário e usa `MoveFile`, sem substituição, para `bt3-x360.iso`. Um destino preexistente ou
  que apareça durante a conversão é preservado. Falhas tratadas removem o temporário criado pela operação.
- Se a própria original estiver nomeada `bt3-x360.iso`, recusa sobrescrevê-la e orienta usar `bt3.iso` para a
  original. Uma convertida antiga que ocupe o destino também exige liberar esse nome. Não renomeia nem apaga
  arquivos do usuário por conta própria. Essa é a opção conservadora para a colisão entre origem e destino.
- Depois do sucesso, fecha a interface, libera D3D e relança `game:\default.xex` pela thread de saída existente.
  Isso preserva a ordem do arranque: o heap fixo do PS2 precisa ser reservado antes das alocações do D3D.
  Cancelamento ou falha levam ao dashboard. A abertura seguinte prefere a convertida publicada.

## Textos aprovados pelo mantenedor (29/10/2026)

| Uso | Texto literal |
|---|---|
| Título da pergunta | `Convert ISO` |
| Pergunta | `Convert your original USA ISO for Xbox 360? It needs 3 GB of free space. Your original will be kept.` |
| Botões da pergunta | `Convert` / `Cancel` (padrão) |
| Progresso | `Checking ISO...`, `Copying ISO...`, `Converting ISO...`, `Verifying ISO...`, `Finishing...` |
| Orientação do progresso | `Please wait. Do not turn off the console.` |
| Título de sucesso | `ISO ready` |
| Sucesso | `Conversion complete. The game will restart.` |
| Título sem espaço | `Not enough space` |
| Sem espaço | `Free at least 3 GB in the game drive and try again.` |
| Título de falha e nome ocupado | `Conversion failed` |
| Falha | `The ISO could not be converted. Check your original USA disc image and storage, then try again.` |
| Nome ocupado | `Rename your original ISO to bt3.iso and try again. The name bt3-x360.iso is reserved for the converted ISO.` |
| Botão dos avisos | `OK` |

Só mudaram o título e o corpo da pergunta, o corpo da falha e a orientação para nome ocupado. Os demais textos
e Cancel como padrão foram mantidos. Em 29/10 à noite o mantenedor tirou o prazo da pergunta: ela só pede 3 GB
livres e garante a original.

## Otimização pedida em 29/10/2026

O caminho anterior lia `5T + S` e escrevia `T + S`, com T = 3.020.816.384 e S = 1.395.101.552 bytes.
O novo caminho lê T da original e escreve T da saída, sem remendar entradas após a cópia. O inventário antecipa
552.004 bytes de metadados e os conserva em cache imutável. Na passagem, cada lote vem inteiro da original
num `ReadFile` só, com começo e tamanho múltiplos de 2048 e destino no início de um buffer alinhado a 128, e o
cache é comparado com os bytes do lote (relê os 552.004 bytes; nada é emendado por `memcpy` num buffer que
recebe DMA). O ensaio exige T bytes lidos além dos índices, nenhuma outra sobreposição e o contrato do DMA na
leitora. O SHA256 da origem é conferido a cada 64 MiB contra `conv/iso_marcos.h`; o primeiro marco errado para
a passagem e o log diz a janela e o lote. Motivo: a primeira passagem no console (29/10 à noite) recusou a ISO
íntegra, com lotes em posições fora do setor e índices emendados no meio do buffer.

Há três buffers de 8 MiB + 1, com início alinhado a 128 bytes, e uma cobertura reutilizada de 8 MiB + 1.
As lacunas são divididas em peças de até 4 MiB; peças consecutivas são agrupadas em lotes normalmente
de 4 a 8 MiB para evitar uma chamada FATX por arquivo pequeno. Uma entrada com conversor cabe inteira num buffer
(a maior da USA tem 8.374.016 bytes). A thread 3 adianta a próxima leitura enquanto a 2 autentica/converte o
lote atual e a 1 calcula o hash e grava o anterior. Assim os hashes usam núcleos físicos diferentes:
a 1 divide o núcleo com a main (0), e a 3 divide o outro com a conversão (2). Cada pedido possui eventos de início e término;
um buffer só volta à leitora depois de terminar a escrita que o usou. Falhas drenam ambos os pedidos antes de
soltar buffers, fechar ou apagar o temporário. Falta de eventos, threads ou memória recusa sem publicar.
O total de trabalho reservado fica perto de 34 MiB, antes da memória do jogo.

A sobreposição usa `ReadFile` e `WriteFile` síncronos em threads e handles distintos, com E/S simultaneamente
pendente. Não depende de `FILE_FLAG_OVERLAPPED` nem de APIs desktop novas. Não usa E/S sem cache: início dos
buffers é alinhado, mas posições e comprimentos seguem exatamente as entradas do jogo. Não se presume que um
HD físico execute duas transferências em paralelo ou dobre a taxa por causa das threads. A main continua apenas
apresentando; o teste com pthreads registra pedidos de leitura e escrita sobrepostos e recusa afinidade 4.

### O que a reabertura confere (desde o pedido das 14h de 29/10/2026)

1. Sincronização, fechamento, reabertura e tamanho exato, como antes.
2. **Releitura integral**: os 3.020.816.384 bytes do temporário reaberto, em blocos de 8 MiB, com SHA256 em fluxo.
   O digest tem de ser igual ao SHA256 que a escritora calculou sobre cada buffer imediatamente antes do
   `WriteFile`. Qualquer byte que o disco tenha guardado diferente muda o digest e a conversão é recusada
   (código 5), com o temporário descartado. A thread 3 lê o próximo bloco enquanto a 2 calcula o hash do atual.
3. Comparação literal dos 552.004 bytes de índices antecipados, com seu cache autenticado da original.
4. Comparação literal dos 512 bytes do selo.

Saíram as amostras com CRC32 (primeiros e últimos 64 KiB das lacunas grandes): a releitura integral as cobre.
Relidos: 3.021.368.900 bytes (a ISO inteira, os índices e o selo). Tráfego total: **9.063.001.668 bytes**
(T lidos da original, T gravados e a releitura), 1.569.974.448 a mais que a versão amostrada e ainda
**56,67%** abaixo dos 20.915.101.408 do primeiro caminho. Não há mais limite deliberado: o byte estragado no
deslocamento 2 MiB, no meio da parte copiada sem conversão, que a amostragem deixava passar, agora é recusado,
assim como um byte no meio da ISO.

**Releitura sobreposta à gravação: não vale.** Pelo XDK, `WriteFile` grava direto no disco (página de
`FlushFileBuffers`) e o cache do sistema de arquivos guarda metadados, 64 KB por padrão e no máximo 4 MB
(`XSetFileCacheSize`). A releitura no fim, depois de sincronizar, fechar e reabrir, lê portanto da mídia; no
máximo a cauda pode sair do cache interno do próprio HD ou da ponte USB. Relendo cada bloco logo depois de
gravá-lo, a resposta viria justamente desse cache interno, o que enfraquece a garantia, e forçá-la a sair da
mídia exigiria um flush por bloco. Também não ganharia tempo: leitura e gravação passam pelo mesmo disco, os bytes
totais são os mesmos e a alternância entre as duas posições acrescenta buscas da cabeça. O hash da releitura já
fica escondido atrás da E/S pela leitora antecipada. A releitura continua no fim.

### Porcentagem única

O núcleo informa o progresso do processo inteiro em KiB lidos ou gravados: a passagem única lê e grava a ISO
(2 partes de 3, de 0% a 66%) e a releitura a lê de novo (1 parte, de 66% a 100%). Identificação e publicação
movem menos de 1 MB e não alteram o número. O nome da etapa continua acima da barra (Checking, Converting,
Verifying, Finishing) e a porcentagem nunca volta. As caixas do sistema mostram por trás o último estado
(antes, `Checking ISO... 0%` depois do 100%). Sem estimativa de tempo e sem texto novo.

### Tempo e como medir no Xenon

Modelo de planejamento, **sem medição no console**, em MB decimais: leitura FATX a 15 a 40 MB/s e escrita a
10 a 30 MB/s. Para HD compartilhado, somar `6041,633 / R + 3020,816 / W` segundos de E/S, cerca de 252 a 705 s
(a releitura integral acrescenta `1569,974 / R`, de 39 a 105 s, à versão amostrada); a sobreposição esconde
CPU/latências, sem somar artificialmente as taxas do mesmo disco. Supor SHA256 escalar a **6 a 20 ms/MB por
fluxo**, de 18 a 60 s para cada passagem de 3 GB: a origem na thread 2 e a saída na 1 durante a gravação, e a
releitura na 2 enquanto a 3 lê, escondida pela leitura (75 a 201 s de E/S). Para os conversores com cobertura,
reservar 30 a 80 ms/MB de 1395,102 MB, de 42 a 112 s, mais pequenas transferências, movimento de cabeças e flush.
As faixas são hipóteses, não benchmark Xenon; o custo de 264 ms para converter 6,7 MB medido na decisão 18 serve
apenas de ordem de grandeza. Estimativa nova: **6 a 17 minutos** em HD/USB saudável, com possibilidade de exceder
em mídia lenta. A primeira passagem no console (29/10) levou 193 s até a recusa em 66%; a pergunta não cita prazo.

Medir do botão Convert à caixa de sucesso, com mídia, espaço livre, abertura fria/repetida e Guide anotados.
O diário registra, por conversão:

- `conversão: etapa identificar|converter|verificar|publicar em N ms`: tempo de parede de cada etapa;
- `conversão: leitura da original B bytes em N ms, X MB/s`, `gravação ... , X MB/s, hash saída N ms` e
  `releitura ... , X MB/s`: bytes e tempo acumulado dentro de `ReadFile`/`WriteFile`, sem os hashes, isto é, a
  taxa medida do disco do mantenedor (MB de 10^6 bytes);
- `hash origem`, `conversores` e `hash releitura` em ms, o SHA256 da saída, bytes relidos e o total.

Leitura e gravação da passagem estão sobrepostas: as duas taxas não se somam ao tempo da etapa `converter`.
Com R e W medidos, o tempo previsto é `6041,633 / R + 3020,816 / W` segundos mais o que sobrar de CPU; dividir os
tempos de hash por 3020,816 e o de conversores por 1395,102 para obter ms/MB.
Confirmar Guide responsiva, reinício e desligamento durante cópia; próxima abertura deve limpar e começar do zero.

## Conferências sem emulador

Os comandos devem rodar sobre o commit final, com logs em `~/`. Não há qemu, save, FTP ou execução no console:

```sh
set -o pipefail
python3 port/x360/tools/teste_iso_console.py /srv/bt3/dados/iso/bt3.iso \
  --trabalho ~/conv-console/rel-final 2>&1 | tee ~/conv-console/final.log
python3 port/x360/tools/teste_iso_tela.py 2>&1 | tee ~/conv-console/tela-final.log
python3 port/x360/tools/teste_iso_avisos.py 2>&1 | tee ~/conv-console/avisos-final.log
port/x360/tools/teste_som360.sh 2>&1 | tee ~/conv-console/som-final.log
port/x360/tools/teste_iso.sh ~/conv-console/rel-final/bt3-x360.iso 2>&1 | tee ~/conv-console/leitor-final.log
python3 port/x360/tools/headless.py --alvo x86 2>&1 | tee ~/conv-console/x86-final.log
```

`teste_iso_console.py` compila **iso_instalar.c real**, o mesmo núcleo C e conversores, substituindo só as APIs
FATX pelas POSIX/pthreads. Exige uma leitura de cada intervalo da origem, uma escrita por byte, releitura de pelo
menos a ISO inteira, pedidos de E/S sobrepostos, SHA256 de saída em fluxo igual à hashlib, os tempos das quatro
etapas, bytes e MB/s de leitura, gravação e releitura, e a porcentagem. A simulação observa cada publicação dos
contadores (não amostras por tempo) e exige os 101 valores de 0 a 100, fase final de publicação e nenhum
retrocesso. Verificadores de métricas, digest e progresso rejeitam cópias adulteradas de um registro real
(inclusive a releitura amostrada antiga e um retrocesso); cópias compiladas com afinidade 4 ou buffer desalinhado
devem falhar em execução, e um núcleo mutante com a porcentagem por etapa converte mas tem o registro recusado.
Compara cada byte C contra a receita Python por `convert_iso.py --conferir --dados`, incluindo todos os intervalos
preservados e a arte. Em seguida apaga a C, executa a produção real Python e compara tamanho, MD5 e SHA256.
**Só uma ISO de teste é mantida por vez**; não cria `pc.iso` ao lado da C. Temporários de entradas do Python são
limpos pelo próprio contexto e as imagens inválidas/parciais são removidas após cada caso.

A original permanece somente leitura e seus hashes são conferidos antes/depois. A conferência Python integral
é vista recusando um byte alterado no meio da cópia. Provoca identidade inválida descoberta no fim, índices ruins,
leitura/escrita curtas, espaço insuficiente, falta de alocação/eventos/threads, sincronização/fechamento/reabertura
ruins, truncamento, destino concorrente, bytes alterados em onze posições, saída existente, reconversão e
encerramento real durante a cópia. Inclui o meio da tabela do AFS2, o byte preservado em 2 MiB (que a amostragem
antiga aceitava) e o meio da ISO. A próxima abertura limpa o parcial e recomeça. Não se roda um segundo produtor
de ISO ao mesmo tempo.

`teste_iso_tela.py` compila o fluxo C++ real sobre uma UI e fila de threads simuladas. Verifica cancelamento,
falhas, sucesso, espera pela Guide e apresentação contínua. Mutantes compilados têm de falhar em execução:
afinidade 4, espera bloqueante, confirmação como padrão e limpeza omitida. Não prova a aparência ou a Guide real.

`teste_iso_avisos.py` também compara literalmente todas as frases aprovadas da instalação, incluindo os botões
e as cinco fases em ordem. Compila cópias do cabeçalho adulteradas nos quatro textos alterados e exige saída 1
em execução de cada uma. Para o ajuste de textos, a rodada final repete esse teste e `teste_iso_tela.py` sobre
o commit final; as provas de conversão da implementação anterior permanecem registradas no relatório externo.

A regressão do áudio achou a imagem sintética ainda com marca versão 2. Agora ela usa `ISO_MARCA_VERSAO` do leitor;
o script inclui esse cabeçalho também na compilação do teste. Nenhum comportamento do som mudou.

### Correção após a recusa do XDK (29/10/2026)

O XDK recusou `INVALID_FILE_ATTRIBUTES`, que a simulação oferecia indevidamente. O adaptador agora compara
`GetFileAttributes` com `(DWORD)-1`, seguindo `f2/posix360.c`; a simulação retorna esse valor e deixa de definir
a constante. Antes da correção, compilar o adaptador real com esse cabeçalho reduzido reproduziu o erro.

A revisão das adições encontrou `GetFileAttributes` e `GetDiskFreeSpaceEx`, ambos presentes na camada de teste;
não há chamada nova a `GetFileAttributesEx` ou `MoveFileEx`, nem uso de flags `MOVEFILE_*`. A publicação usa
`MoveFile`, já usado no port, sem substituir o destino. As demais flags e constantes de arquivo usadas estão
declaradas na simulação. Os headers de `~/Documentos/CollectionUI/sdk/XDK` não estão acessíveis neste WSL:
essa revisão não comprova disponibilidade ou contrato das APIs no XDK. A compilação nativa e os testes do
adaptador usam agora o cabeçalho sem a constante; logs e escopo da rodada ficam no relatório externo.

A tabela da rodada final, os hashes, commits e o SHA1 da `.text` ficam no relatório externo
`~/entrega-conv-console.md`. Build XDK, contratos efetivos das APIs FATX, aparência das caixas/barra, reinício,
interrupção elétrica, desempenho Xenon e Guide real continuam para a revisão do mantenedor. As simulações não os aprovam.

## Tela de conversão em estilo de terminal (31/10/2026)

Motivo: a barra pesada só por bytes ficava perto de 10% por muitos minutos nos 690 pacotes de menu (recompressão
BPE) e parecia travada. A tela agora é um terminal, cinza-claro no preto, fonte 5x7 na escala 3, ainda só com
`Clear` de retângulos (sem shader nem arquivo). Linhas: conferência da ISO, uma por categoria com `feitos/total`,
a verificação, a barra do processo inteiro e o tempo decorrido (`GetTickCount` da thread que desenha). OK em
verde; na falha, a linha da etapa em andamento termina em `FAILED` vermelho e a caixa de falha segue igual.

- **Categorias** (`conv/iso_contas.c`, aritmética pura): `characters` (personagem, personagem_anim,
  personagem_efeitos, rosto), `stages` (cenario), `menus` (todo `menu_*`), `sounds` (som) e `battle data` (o resto).
  O total sai do inventário, no planejamento; os feitos, do laço. O adaptador publica por Interlocked os feitos, os
  totais, a categoria em conversão e as **batidas** (uma por entrada convertida).
- **Giro** `| / - \` no fim da linha da etapa em andamento (conferência, categoria, cópia ou verificação): anda pelo
  relógio da tela, oito posições por segundo, a cada quadro (28/11/2026). Antes andava por batida ou lote gravado, e no
  caminho híbrido, que não conta nenhum dos dois, ficava parado em pé o tempo todo. Quem diz se o conversor avança é a
  barra, que no híbrido é pelos bytes: conferir a origem, copiar e converter, reler (um terço cada, `Hb_Progresso`).
- **Barra pesada pelo trabalho**: unidades em KiB como antes (3 x ISO) mais `IC_PESO_MENU` (12, provisório até a
  calibração pela medida no console de 31/10) por KiB de cada entrada `menu_*`. O progresso é publicado a cada peça
  convertida, não só a cada lote, e continua monótono de 0 a 100 com a fase final de publicação.
- Textos novos em `iso_avisos.h` (`ISO_CONV_T_*`), **pendentes de aprovação do mantenedor**; o prazo de 30 minutos é
  provisório até a medida. A versão vem de `package/versao.env` (o `build_f2.sh` passa `-D BT3_VERSAO_NUM`).
- O desenho mora em `src/f2/iso_tela_desenho.h`, para a prova host compilar o mesmo código.

Prova local, sem console nem WSL:

```sh
python3 port/x360/tools/prova_tela.py --png DIR   # desenho real num D3D falso: giro, cores, falha, limites; 6 PNGs
python3 port/x360/tools/teste_iso_contas.py        # contas e peso com inventário sintético (sem bytes do jogo)
python3 port/x360/tools/teste_iso_tela.py          # fluxo C++ das caixas
python3 port/x360/tools/teste_progresso_hibrido.py # a porcentagem do híbrido (origem sintética), com mutantes
```

Os dois primeiros veem cópias estragadas falharem com saída 1 (giro por batida, giro parado, conferência sem giro, giro em toda linha, FAILED
sem vermelho, OK antes da conferência, sem peso de menu, total sem o extra, contagem que não fecha, batida que não
avança, categoria errada, verificação que retrocede). `teste_iso_console.py` (WSL, com a ISO) passou a exigir que as
categorias fechem em 3.366 entradas, com uma batida por entrada.

## A recompressão dos menus mais rápida (31/10/2026)

A primeira conversão da ISO versão 4 no console pareceu travada em 9%: o temporário parou em 447.186.944 bytes, o
começo de `pzs3us1/00442.bin`, no lote que leva os primeiros pacotes de menu. No WSL nenhum arquivo do trecho trava
(x86 e PowerPC emulado dão os mesmos bytes), mas os 690 pacotes de menu (`menu_pacote` e `menu_bpe`, entre uns 447 e
500 MB da ISO) custavam 65 s de x86 só na recompressão BPE, e a barra, pesada por bytes, fica parada enquanto isso.

Duas mudanças em `menus_iso.c`, com a saída idêntica:

1. `comprimir` zerava a tabela de pares inteira (256 KB) a cada código novo, até umas 200 vezes por bloco e três
   tentativas por bloco; agora a tabela nasce zerada e só os pares do bloco voltam a zero depois de cada contagem.
2. A programação dinâmica de `preservar` testava os 256 códigos em cada posição; agora testa só os códigos cujo
   primeiro byte casa, na mesma ordem crescente, de modo que os empates saem iguais.

**Prova** (WSL, `~/menus_rapido`, os 690 pacotes tirados da ISO do mantenedor, só md5 e tempos voltam): `conv_tool --saida`
com o código antigo e o novo, md5 de cada arquivo gravado.

| Build | Arquivos | Tempo | Diferentes do antigo |
|---|---:|---:|---:|
| x86 antigo | 690 | 59,9 s | |
| x86 novo | 690 | 15,3 s | 0 |
| mutante: candidatos em ordem decrescente | 690 | 15,0 s | 213 |
| mutante: o primeiro par do bloco não volta a zero | 681 (saída 1) | 18,9 s | 675 |
| PowerPC emulado antigo, os 30 maiores | 30 | 359,6 s | |
| PowerPC emulado novo, os 30 maiores | 30 | 58,4 s | 0 (e 0 contra o x86 antigo) |

Ganho de 3,9 vezes no x86 e 6,2 no PowerPC emulado, que tem cache e memória mais parecidos com o 360. A ISO
convertida não muda: nenhuma versão nova da marca.

## Pergunta própria no lugar das caixas do sistema (1/11/2026)

Um tester num Xbox 360 com Bad Avatar (exploit de software, sem DashLaunch), abrindo pela Aurora, via a pergunta de
conversão (`XShowMessageBoxUI`) aparecer e fechar sozinha; o jogo a tratava como Cancel e voltava ao painel. Esperar os
controles soltarem antes da caixa não resolveu, então a suspeita é a própria caixa do sistema. `iso_tela.cpp` agora
desenha a pergunta e as caixas de sucesso, falha, espaço e destino na tela de terminal (fonte 5x7, `telaPergunta` em
`iso_tela_desenho.h`) e lê o XInput das quatro portas a cada quadro: esquerda e direita trocam o botão, A confirma, B
cancela, e um botão só vale depois de visto solto (um A já apertado ao abrir nunca confirma). Cancel abre selecionado.
A caixa de ISO recusada da `main360.cpp` continua do sistema. A prova mora em `teste_iso_tela.py` e `prova_tela.py`.

## ISOs modificadas e conversão em partes (4/11/2026)

Implementação no branch `conversor-mods`, conferida no WSL e ainda dependente do XDK e do console. A identidade de uma origem
modificada passa por `SLUS_216.78` e `BIN/DBZP.BIN`, com tamanho e SHA256 da USA, pelo volume ISO 9660 e pelos três
AFS inteiros. O nome do volume pode mudar, como `DBZBT3BANDAI`. As duas ordens dos campos ISO, limites, contagens,
intervalos e sobreposições das entradas AFS são conferidos, inclusive nos arquivos que serão copiados crus.
Não basta renomear outra região. A tabela `conv/iso_originais.h` contém só os tamanhos e SHA256 das 3.366 entradas
com conversor, gerados da ISO do usuário por `gerar_iso_originais.py`.

A classificação usa uma leitura SHA256 antes da passagem, para distinguir também uma modificada com o tamanho e
layout originais. A passagem calcula novamente o hash e exige a mesma origem antes da publicação. Isso acrescenta
uma leitura integral ao custo de instalação, além de cerca de 2,7 MB para autenticar os executáveis. A releitura
integral da saída e a comparação literal dos índices continuam. O prazo antigo de quinze minutos não é mais uma
promessa: o texto proposto informa que depende do tamanho e do armazenamento.

### A USA conserva todos os bytes

Para a USA exata, a receita é a v4 anterior à tarefa: o selo numérico `iso_receita_usa.h` conserva a identidade da
receita em `3fc17e59`, compilada com o gcc deste WSL. Não leva conteúdo do jogo. Os campos de fontes e ferramenta
nessa v4 passam a identificar essa receita histórica, em vez de variar com o programa que a reproduziu. O teste
recompila o conversor de `9c69c4ba`, reproduz seu selo e usa seu verificador para comparar **todos** os bytes da
saída nova, incluindo áreas preservadas e selo. A prova não se limita ao hash dos arquivos convertidos.

Uma modificada recebe v5 no offset 80, somente se o setor de sistema inteiro, de 2048 bytes, estiver zerado.
Esse lugar fica fora dos AFS, sem depender da posição deles. O selo conserva os campos da v4, com tamanho de
64 bits, SHA256 da origem efetiva, MD5 zerado (não calculado), e `modificada\0` em 144. Os campos em 80 e 112 **dentro
do selo** identificam os fontes e o `conv_tool` do host dessa build. `iso360.c` aceita v4 e v5 em seus lugares
respectivos, confere tamanho e procedência e registra a origem no diário. Uma imagem já marcada não é uma nova origem.

### As onze recusas medidas na PT-BR

Conferidos: os executáveis são iguais aos da USA; AFS1 com 63 entradas diferentes, AFS2 com 16.095, e 61 entradas
alteradas com conversor. O arquivo tem 3.730.440.192 bytes, com 64 KiB depois do volume ISO declarado. Essa cauda é
preservada, e os limites dos arquivos continuam sendo os do volume declarado.

| Entrada no AFS1 | Constatação | Comportamento |
|---|---|---|
| 00005 | fim declarado 0xAB5A0, tamanho 0xAB800, 608 zeros de cauda | converter e marcar a cauda como bytes |
| 00452 | fim 0x34E680, tamanho 0x34E690, 16 zeros | idem |
| 00461 | fim 0x36FFC0, tamanho 0x36FFD0, 16 zeros | idem |
| 00453 | seção de Opções com 27 entradas, esperadas 38 | recusar a ISO, com nome e motivo |
| 03358 | tabela de duas entradas no lugar de file[0] | recusar |
| 03359 | idem | recusar |
| 03368 | idem | recusar |
| 03369 | idem | recusar |
| 03370 | idem | recusar |
| 03377 | idem | recusar |
| 03383 | idem | recusar |

A tolerância da `Conv_Tabela` é limitada a zeros depois do fim declarado, que o PS2 não usa para delimitar as seções
(`MPACK_AT`). Um byte não nulo na cauda é erro. Não se alarga uma seção para englobar conteúdo desconhecido.

As oito entradas recusadas contêm o mesmo pacote de 3.023.136 bytes, MD5 `176976160773ea1ff81706025f6b4b0f`.
O executável USA é o mesmo, mas `Option_Init` (`src/menu/menu_x_c.c`) acessa as seções 30, 34 e 35 a 38; não há uma
correspondência segura com as 27 presentes. Para personagem, os leitores de modelo, câmera, texto e lábio usam a
estrutura de file[0], até 0xFC (`formatos/personagem.md`), não um pacote de duas entradas. Converter como bytes ou
como outro menu apenas adiaria uma falha. Não há prova de que essas oito entradas sejam usadas legitimamente assim
no PS2. A opção conservadora autorizada na tarefa é recusar a ISO inteira, com remoção do temporário. A caixa mostra
o nome da entrada recusada, e o diário registra o erro completo. **A PT-BR fornecida ainda não é aceita.**

O controle positivo de desenvolvimento é uma **cópia privada** da PT-BR com essas oito entradas restauradas a partir
da USA do usuário, sem mudar o tamanho externo da ISO. Não é um reparador do produto, não se distribui e não prova
a PT-BR intacta. Serve para conferir as outras 53 modificações com conversor, a cópia das vozes, v5, tamanhos
variáveis e igualdade C/Python/PPC. A prova positiva de menu e luta da PT-BR intacta fica pendente dessa incompatibilidade.

### Partes e programa C para o PC

`iso_partes.c` define o arquivo lógico com tamanho e posições de 64 bits, até 32 partes de `0xFFF00000` bytes
(4 GiB menos 1 MiB). Nomes FATX curtos: `bt3-x360.000`, `.001` etc. O manifesto `bt3-x360.idx` tem 512 bytes,
assinatura `BT3X360-PARTES`, versão 1, tamanho total em 24, limite em 32, quantidade em 36 e SHA256 lógico em 40.
Campos reservados devem ser zero. (Etapa 2b do conversor global: esse manifesto de 512 bytes virou a v2 do índice
único `BT3X360-PARTES`, a v1 com o SHA256 lógico no fim; ver `formatos/iso-partes.md`.) Não há caminhos fornecidos pelo manifesto nem índice acrescentado no cabeçalho AFS.
O inventário de conversão fica em memória separada (`IsoImagem`), com posições de 64 bits. O inventário BT3 ainda
exige os três pacotes conhecidos; novos pacotes e formatos do BT4 exigirão outra tarefa, sem redesenhar a E/S.

`IsoConjunto` serve a leitura do jogo e a escrita dos dois instaladores. Confere todos os tamanhos na abertura e
atravessa fronteiras numa só leitura lógica. O jogo prefere o manifesto público, depois a ISO única e a busca
anterior. A thread de áudio tem seu próprio conjunto de handles e trava, como antes.

O instalador conserva a saída única da USA quando ela cabe. Para teste, `BT3_TESTE_PARTE_MIB=128` força partes de
128 MiB. A saída em partes é criada exclusivamente em `.t00` etc., sincronizada e reaberta para a releitura inteira;
as partes são renomeadas sem substituição e o manifesto é publicado por último. Colisões preservam o destino.
Uma queda durante a publicação pode deixar partes finais órfãs: são recusadas na próxima tentativa, sem apagá-las
como se fossem arquivos temporários de propriedade conhecida. Isso exige liberar os nomes reservados manualmente.

O programa `pc/conversor.c` usa o mesmo núcleo C e as mesmas fontes do `conv_tool`, sem Python em execução.
Recebe caminhos como argumentos ou os pergunta no terminal. A pasta de destino precisa existir. O programa de PC
sempre publica o conjunto de partes e o manifesto, inclusive quando só há uma parte.

```sh
port/x360/tools/construir_conversor_pc.sh
build/x360/pc/conversor-bt3 /caminho/bt3.iso /pasta/do/pendrive
port/x360/tools/construir_conversor_pc.sh --windows
```

Python e gcc do host só são usados na build para preparar a ferramenta de referência e o selo; distribui-se apenas
o executável C. O cruzador Windows é `x86_64-w64-mingw32-gcc`, pacote Ubuntu `gcc-mingw-w64-x86-64`, instalado em 4/11. A compilação cruzada
passou com `-Werror`, produzindo PE32+ x86-64, com dependências somente de KERNEL32.dll e msvcrt.dll. A execução
Windows não foi feita: não há Wine e o acesso aos executáveis do Windows em `/mnt/c/Windows` é negado neste
ambiente. A compilação cruzada não aprova a execução Windows, o XDK ou o console.

### Provas reproduzíveis e limites

```sh
python3 port/x360/tools/teste_iso_conjunto.py
python3 port/x360/tools/teste_conversor_mods.py --trabalho ~/convmods/rodada-mods
~/vez.sh python3 port/x360/tools/teste_conversor_mods.py --trabalho ~/convmods/rodada-mods --ppc
```

O primeiro usa imagem esparsa sintética de 5.914.853.376 bytes, lê seis posições, inclusive fronteiras e posições
acima de 4 GiB, e recusa cinco manifestos adulterados, parte ausente e parte truncada. O segundo confere o censo,
as onze entradas individualmente, caudas com byte não nulo, recusa integral da PT-BR em C e Python, um controle
positivo privado, igualdade byte a byte dos instaladores, corrupção numa parte, USA contra a receita histórica e
USA com partes pequenas. A etapa `--ppc` compila o adaptador real estaticamente para PowerPC, usa qemu e compara todos
os bytes do controle com a saída Python. A ferramenta do selo continua sendo compilada no host (`HOST_CC`).

`roteiros.sh` aceita `DADOS=/pasta/dados-crus` para as provas de uma modificada, sem escrever na árvore de dados
compartilhada. O padrão permanece `gamedata`. A PPC usa sempre `SEMMAPA=1`. Um controle privado bem-sucedido não
substitui a prova exigida com a PT-BR intacta. Tabela da rodada final, comandos, mutantes, hashes e pendências em
`~/entrega-conversor-mods.md`. Se houver espera longa, o marcador da fila é `~/espera/conversor-mods`.

### Escopo revisto pelo Lucas e identificação do jogo (4/11/2026)

A sonda e o leitor exFAT foram retirados por decisão do Lucas. Os commits `3fc17e59` e `7bb9ae42` foram
revertidos com `git revert`; o pedido externo da sonda foi apagado. Não há espera por log físico nem envio da ISO
pela rede. Para uma origem acima do limite de arquivo do FATX/FAT32, a conversão é feita no PC e somente as partes
convertidas são levadas ao 360. O BT3 dentro do limite continua convertendo no console.

O identificador do jogo já é a assinatura `BT3X360-ISO` nas marcas v4 e v5, e `BT3X360-PARTES` no manifesto.
Essas assinaturas significam BT3; `modificada` identifica a origem, não outro jogo. A USA mantém o selo antigo sem
byte novo. O futuro `default.xex` único poderá distinguir BT3 e BT4 pelas assinaturas dos dados; a saída futura
do BT4 terá identidade própria, sem reutilizar uma assinatura BT3. A seleção e os conversores do BT4 ficam para
a tarefa seguinte. Os três AFS atuais são uma regra do inventário BT3, não um limite do arquivo lógico em partes.

### Julgamento da rodada final no WSL

A rodada `~/convmods/final-r1`, no commit `f0b195f4`, terminou com `falhas=0`. Foram julgados os registros
dos ensaios, não apenas o código final do serviço. A etapa de emulador adiantada, autorizada na tarefa e executada
pelo `~/vez.sh`, vale como resultado: conversão PPC integral igual ao PC; Duelo e Opções do controle privado
chegaram ao fim na x86 e na PPC com `SEMMAPA=1`, rastros, memória e saves conformes. Os 122 quadros de luta
comparados deram zero diferenças. A rodada também aprovou a USA contra a receita antiga, as partes pequenas,
os negativos de identidade, o instalador com suas sabotagens, os avisos, a tela, as contas, o áudio e os objetos
x86 sem depuração. A compilação Windows foi completada depois da instalação do cruzador.

O complemento de leitura usa as referências privadas do controle, por exemplo:

```sh
DADOS=~/convmods/final-r1/mods/dados-controle \
  bash port/x360/tools/teste_iso.sh ~/convmods/final-r1/mods/controle-pc.iso
DADOS=~/convmods/final-r1/mods/dados-controle \
  bash port/x360/tools/teste_iso.sh ~/convmods/final-r1/mods/controle-c-pc/bt3-x360.idx
```

O teste converte suas próprias referências e compara todos os arquivos pela implementação real de `iso360.c`.
Cópias privadas com byte de áudio e procedência da marca alterados devem fazê-lo falhar. A tabela final e os logs
ficam no relatório externo. As reversões da sonda e a extensão do ensaio não alteram as fontes de conversão,
do leitor, do programa C nem dos roteiros aprovados na rodada. A PT-BR intacta permanece recusada em 00453;
o controle privado não cumpre a prova positiva dessa imagem. XDK, execução Windows e hardware seguem sem prova.

O tamanho externo de cada AFS é unsigned de 32 bits no leitor, inclusive acima de 2 GiB; somente suas entradas
individuais entram na interface `long` do jogo e são limitadas a 2 GiB menos 1. O inventário recusa uma entrada
individual maior antes de produzir uma convertida que o jogo não poderia abrir. O limite físico das partes
continua perto de 4 GiB. O manifesto temporário também é sincronizado, reaberto e comparado literalmente antes de
ser publicado. O arranque limpa os nomes temporários reservados `.tmp`, `.t00` a `.t31` e `.itmp`, sem remover
partes finais órfãs. No PC, temporários deixados por encerramento forçado exigem limpeza manual na pasta de destino.

A limpeza recebe o caminho da origem e recusa um nome de temporário reservado, inclusive com caixa diferente,
antes de removê-lo. Isso protege uma ISO apontada explicitamente por `BT3_ISO`, mesmo se o usuário tiver escolhido
um nome reservado. A interface copia esse caminho antes da thread de limpeza; os ensaios cobrem `.tmp` e `.T31`.
Os avisos de origem, versão não suportada e ausência agora propõem o programa C `conversor-bt3` e orientam copiar
**todos** os arquivos produzidos, em vez de ensinar só o nome da ISO única. São textos propostos, ainda sem revisão.

### Investigação da PT-BR intacta, tarefa conversor-ptbr (4/11/2026)

O pedido seguinte revogou a escolha de simplesmente encerrar na recusa: o objetivo passou a ser aceitar a PT-BR
inteira, depois de demonstrar como o PS2 a lê. A execução da imagem fornecida encontrou um bloqueio anterior à
conversão: **a x86 com os dados crus cai ao inicializar Opções**. O mesmo acontece na x86 com rastreio. Não há
comportamento funcional dessa tela já demonstrado para reproduzir no 360. A tarefa continua sem cumprir o aceite;
não se deve interpretar esta investigação como entrega da conversão solicitada.

`ptbr.iso` tem 3.730.440.192 bytes. Seus dois executáveis foram relidos e comparados com os dados USA: iguais,
SHA256 `811188ba9b416500d921cd4d9514df0cbf42f3a41a99cf5aac5a3da37171bf99` (SLUS) e
`30f61f9c78c3859e5dd4fcfd8df6753b0f2d2c64beb924b92da5b2eaaa5e09cc` (DBZP). A extração pelo inventário ISO9660
produziu 68.630 arquivos em `~/convmods/ptbr-dados`, fora do repositório, sem substituir entradas. O SHA256 de
todo o AFS1 coincide entre UDF (`7z x -so ... data/pzs3us1.afs`) e ISO9660:
`bc3abc07a3e9b078bda1ce37f015dbf8078b217004a7666e58e7a155cd5adc69`. Não é uma seleção errada entre duas cópias do AFS.

#### O leitor de Opções

`Progress_Init` (`src/battle/view_a_e.c`) põe 0x1C1 no campo +4 (`baseFile` na visão dos menus).
`OptMode_Main` (`menu_x_b.c`) lê `baseFile + 5`, id 454. `File_OpenById` subtrai 1, portanto abre 00453.
`Option_Run(1)` chama `Option_Init(1)`, que descomprime a seção 1 com `Sprite_Unpack`. `MPACK_AT` lê índices fixos
u32, sem consultar a contagem. O arquivo externo da PT-BR tem duas entradas; a tela descomprimida tem 27.

`Option_Init` pede texturas nas seções 1..6, 9..30 e 34; Flash na 8; mensagens, ícones, texto e diálogo em
31..33, 35..38. A 37 fornece a contagem e os ids de música, também u32/s32. Não existe ramo baseado em 27 que
pule essas solicitações. Na execução crua, a função já cai no `OPT_RES(14)` (linha 114), dentro da faixa declarada:
`Res_RelocateOffsets` recebeu conteúdo que começa como Flash, não um `TexFile`, e caiu ao ler `TexEntry.pixOfs`.
Logo, o problema também é de formato das seções presentes. Trocar apenas a contagem esperada não o resolve.

O rastro chegou a `tela 62`, vblank 2988, quadro 2982, e registrou a leitura de 00453; não chegou ao fim de
`Option_Init` nem ao fim do roteiro. A x86r repetiu a queda na mesma chamada e conservou o rastreio, por saída
forçada pelo depurador depois do sinal. Os 27 índices declarados não demonstram 27 páginas de Opções usáveis.
Não se provou a mesma queda no PS2: seu resultado pode depender da memória e do caminho executado. A afirmação
de que o mod é jogado no PS2 não prova essa tela específica. Falta conferir a mesma revisão da ISO nesse caminho.

#### Os sete modelos extras

Correção da descrição anterior: esses sete arquivos **não são vagas de personagens selecionáveis**. As 161 vagas
acabam antes dessa faixa. `sFaixas` em `conv.c` a associa a modelos extras de golpes e a atores de Shenlong.
`BtlLoad_StepObject` (`battle_load.c`) lê `job->chara + BTL_FILE_OBJECT`, com `BTL_FILE_OBJECT = 0xC1C`, quando o
id do objeto é pelo menos 0x100; abaixo disso, usa a fórmula do elenco e do traje. Pedidos do tipo 1 chegam por
`BtlLoad_PollObjectRequest` / `BtlChange_RequestObject`; `ShenScene_StepLoad` tem sua própria lista de atores.

| AFS1 | Id do arquivo | Id do objeto pela fórmula | Resultado do leitor real na entrada 3 |
|---|---|---|---|
| 03358 | 0xD1F | 0x103 | ponteiro ao fim do arquivo |
| 03359 | 0xD20 | 0x104 | idem |
| 03368 | 0xD29 | 0x10D | idem |
| 03369 | 0xD2A | 0x10E | idem |
| 03370 | 0xD2B | 0x10F | idem |
| 03377 | 0xD32 | 0x116 | idem |
| 03383 | 0xD38 | 0x11C | idem |

`BtlRes_Request(0, id, -1, -1)` lê o modelo para o heap. Depois da carga, `BtlObj_Create` chama o vínculo do modelo;
`BtlObj_BindTables` pede a entrada 3 (modelo), 12 (texturas), 2 (corpo), boca, olhos, câmeras, parâmetros e a faixa
de lábio. `BObjFile_GetEntry` compara `buf[n+1]` e `buf[n]`, ambos u32, e devolve `base + (buf[n] >> 2 << 2)` quando
diferem, sem consultar N. O idioma seleciona a faixa 0x35..0x98 ou 0x99..0xFC pelo bit 0 de `gSaveData->flags`;
os outros vínculos não ficam condicionados a existir uma tabela de 0xFC entradas.

Nos sete arquivos, N=2, `buf[3]=0x2E2120` (o fim), `buf[4]=0`. Portanto o pedido inicial da entrada 3 devolve
`base + tamanho`, fora do conteúdo válido. A sonda usa a função real do executável x86, com um `BObjFile` de
0x10 bytes e o arquivo intacto em memória; não é uma reimplementação do cálculo. Não cria o objeto nem prova
que todas as técnicas podem chegar a pedi-lo. Na USA os mesmos pedidos devolvem ponteiros dentro dos arquivos.

As oito entradas continuam iguais entre si: 3.023.136 bytes, MD5 `176976160773ea1ff81706025f6b4b0f`; há outras duas
cópias, em 00479 e 00484. A tabela de nomes do AFS chama 00453 de `Duelo(1).unk`. O conversor `menu_duelo` aceitou a seção 1 descomprimida com cobertura integral (3.391.808 bytes),
confirmando um formato conhecido sob o nome errado. Esses fatos não autorizam tratar automaticamente um arquivo de Opções ou um modelo como menu do Duelo: o leitor continua sendo outro.

Para repetir a sonda, sem escrever nos dados:

```sh
BT3_SONDA_DADOS=~/convmods/ptbr-dados ~/vez.sh \
  gdb -batch -nx -x port/x360/tools/sondar_tabela_modelo.gdb --args port/build/x86/bt3_x86
BT3_SONDA_DADOS="$PWD/gamedata" ~/vez.sh \
  gdb -batch -nx -x port/x360/tools/sondar_tabela_modelo.gdb --args port/build/x86/bt3_x86
```

#### Limite para continuar a conversão

A recusa atual é consequência dos formatos encontrados, não uma nova decisão de escopo que substitua o pedido.
O objetivo de aceitar a PT-BR permanece pendente. Nenhum conversor foi afrouxado e a receita USA permanece igual.
Não se publicou uma ISO reparada com dados da USA como se fosse a PT-BR intacta. Antes de implementar, é preciso
explicar a divergência entre a imagem fornecida e a execução funcional esperada: confirmar Opções nessa revisão
no PS2, obter uma revisão que funcione ou demonstrar um caminho do PS2 ausente no port. O relatório externo
`~/entrega-conversor-ptbr.md` registra comandos, resultados, negativos e tudo que ainda não foi provado.

#### Julgamento da rodada final da investigação (4/11/2026)

A rodada `~/convmods/ptbr-final` terminou no commit `2dc4f922`, sem diferença fora de commit, nas três builds.
O serviço terminou com sucesso; o `resultado=0` do invólucro significa investigação encerrada, **não aceite da
PT-BR**. A tabela por etapa registra duas recusas de instalação e a reprovação de Opções:

| Ensaio | Saída | Resultado julgado |
|---|---:|---|
| Builds x86, x86r e PPC | 0 | 398, 399 e 425 objetos; PPC com 1.965 estruturas iguais |
| Objetos x86 sem depuração | 0 | 399 comparados; só `x360_passos.o` difere; `.text` idêntica à base |
| Sonda USA / PT-BR | 0 / 0 | sete ponteiros internos / sete ao fim; saída da sonda não aprova os dados |
| Instalador real no host / qemu | 4 / 4 | ambos recusam 00453 com 27 seções; destinos vazios após limpeza |
| `SEMMAPA=1 IMG=1 roteiros.sh duelo` | 0 | 39 linhas, 46 leituras, 122 quadros de luta e 9 imagens iguais |
| `SEMMAPA=1 roteiros.sh opcoes` | 1 | duas x86 saem com 139; gdb confirma SIGSEGV em `Res_RelocateOffsets` |
| `save_mc.sh` | 0 | regressão USA: 35 casos por arquitetura, gravação e recuperação conferidas |

O Duelo passou com os dados privados intactos e conversão dos recursos para a PPC, mas **não leu nenhuma das
oito entradas** desta tarefa, conforme `duelo/lidos.txt`. Não prova o uso nem a ausência de uso dos sete modelos
nas demais técnicas. Em Opções, o rastreio não foi descarregado após o sinal; o roteiro acusou essa ausência e
parou antes da PPC. Não existe resultado PPC de Opções nessa rodada. `save_mc.sh` usa a USA padrão, sem a
variável privada `DADOS`; não é prova de save da PT-BR. Os saves do Duelo PT-BR foram comparados pelo próprio roteiro.

SHA1 medido da `.text` x86: `94fe2737c0b9f6663ca659685be77a7cd1d36659`. O comparador recusou uma cópia de objeto
adulterada. Mantêm-se os negativos anteriores de contagem e deslocamento, sem novo verificador de aceite.
O fechamento acrescenta somente este julgamento e a atualização da decisão; não altera a conversão nem declara
cumpridos os critérios positivos da tarefa. Sem novo emulador armado enquanto a divergência da origem permanece
sem explicação. O relatório externo conserva a tabela completa, tempos, comandos e próximos passos.

## Dublagens Latino e BR BETA2, investigação de 4/11/2026

Ainda sem aceite das duas imagens. O censo individual inicial está em
[dublagens-recusas.tsv](dublagens-recusas.tsv): todos os 3.366 arquivos com conversor foram examinados em cada ISO,
sem parar na primeira recusa. Latino: 3.280 aceitos individualmente e 86 recusados. BR BETA2: 3.210 aceitos e
156 recusados. Esses números não aprovam os conteúdos que o roteiro não alcançou.

A Latino tem 4.382.982.144 bytes. O adaptador `iso_instalar.c`, cuja origem é um arquivo único, agora devolve
`IC_ORIGEM_GRANDE` antes de criar threads de E/S, calcular hashes ou criar o destino. O núcleo e o programa C de
PC conservam posições de 64 bits. A interface apresenta a proposta, pendente da revisão do Lucas:

> This source ISO exceeds the console file size limit. Convert it on your PC with conversor-bt3, then copy all converted parts and bt3-x360.idx next to default.xex.

É o único texto inglês novo. A simulação precisa testar a recusa mesmo que o host permita abrir esse tamanho.
No FATX, a origem inteira nem pode ser transportada como arquivo único. O caminho de entrega previsto é o PC,
o manifesto e todas as partes no pendrive. Essa orientação não afirma que os formatos da Latino já passaram.

A BR BETA2 tem 3.400 entradas AFS1. `File_OpenById` e `File_StartAdxById` (`src/sys/file.c`) usam exclusivamente
ids 1..0xD47 para AFS1; o id 0xD48 começa AFS2, conforme `FILE_PT2_FIRST_ID` em `include/sys/file.h`.
Esses são os únicos chamadores de `ADXF_OpenAfs` e `ADXT_StartAfs` no código do jogo. Assim, AFS1/03399 não tem id
global no executável USA. O inventário C e o Python aceitam exatamente 3.399 ou 3.400 nessa partição, validam
limites e sobreposição de todas as entradas e preservam a extra sem conversão. Não se desloca o início do AFS2.
Isso remove a recusa do inventário; ainda não aceita os 156 recursos incompatíveis.

A primeira recusa da Latino, `00004`, é uma variante legítima do pacote de partida: 23 entradas, com as fontes
nas posições 1 e 2, os ícones na 8 e os três avisos existentes em 9..11. As entradas 12..23 são avisos de quatro
outros idiomas, em u16. `Common_LoadBoot`, `Font_InitEx`, `FontIcon_Init` e `PadWatch_DrawMessage` continuam usando
as posições antigas; nenhum deles usa 12..23. O conversor admite exatamente 11 ou 23 entradas, converte os avisos
pelo mesmo formato e mantém a validação da folha de ícones. O controle positivo confere cobertura integral, os
ícones e cada byte dos avisos extras. Contagem 22 e deslocamento dentro da tabela são recusados em cópias.
Não se alterou o código do jogo para contornar as demais recusas.

Reprodução do censo, com extração privada ou conferência da extração já existente:

```sh
python3 port/x360/tools/teste_dublagens.py /srv/bt3/dados/iso/latino.iso \
  --dados ~/convmods/dublagens-inicio/latino/dados \
  --conv-tool ~/convmods/dublagens-comum4/selo/conv_tool \
  --saida ~/convmods/latino-censo-novo.json
python3 port/x360/tools/teste_dublagens_limites.py \
  --trabalho ~/convmods/dublagens-limites-novo \
  --dados-latino ~/convmods/dublagens-inicio/latino/dados
```

`teste_dublagens_limites.py` roda os inventários reais C/Python, recusa a contagem 3.401, uma entrada extra fora
do AFS e uma sobreposta ao cabeçalho, sempre em cópia esparsa privada. Executa o adaptador real com as duas
origens; a Latino deve sair com 7 e a BR deve avançar até a recusa de formato em 00450. O mutante sem guarda de
tamanho tem de falhar no mesmo verificador. O censo precisa recusar uma extração com byte alterado.
`teste_iso_tela.py` inclui o caso de tamanho e exige o desenho da orientação correta; uma cópia que encaminha
a falha genérica em seu lugar reprova em execução.

A execução crua das duas imagens e o adaptador PPC foram separados da investigação nativa para respeitar
`~/vez.sh`. Os resultados ainda precisam ser julgados antes da aprovação. A rodada oficial, a igualdade da USA,
a PPC, as imagens, o som e os saves não podem ser substituídos por este censo.

### Conferência nativa antes da rodada do emulador

Fontes de conversão do commit `d5103aa4`, sem outra alteração de produto após os ensaios. O segundo censo
confirmou 3.281 aceitos e 85 recusados na Latino; a BR conserva 3.210 aceitos e 156 recusados. Os detalhes
iniciais do TSV continuam identificando a recusa 00004 como resolvida.

A USA produzida pelo programa C anterior e pelo novo foi comparada por `cmp`: manifesto e todos os bytes da
parte única iguais. SHA256 da ISO lógica: `99f06e6b773785041438ce3f30fe3ee252ee327f233b70fec126242dad325384`,
o mesmo da receita histórica. `iso360.c` real leu o manifesto: 68.611 arquivos iguais, zero diferentes ou
faltando. Linux e Windows cruzado compilaram com `-Werror`; a execução Windows continua sem prova.
Registros em `~/convmods/dublagens-inicio/usa.log` e `~/convmods/dublagens-usa/`.

O ensaio completo de limites e avisos multilíngues terminou com saída 0 em
`~/convmods/dublagens-inicio/limites-r2.log`. O teste de tela também terminou com saída 0, incluindo o mutante
que encaminha a mensagem genérica no lugar da orientação de tamanho. Não são provas de navegação das ISOs.

A comparação inicial conferiu 399 objetos por `objcopy --strip-debug` e `cmp`, permitindo só
`obj/x360_passos.o`. A seção `.text` manteve SHA1 `94fe2737c0b9f6663ca659685be77a7cd1d36659`.
A rodada do serviço recompila os três alvos e repete essa conferência no commit final.


### Julgamento da primeira rodada e formatos da Latino (4/11/2026, noite)

A rodada de `9ff4d650`, em `~/convmods/dublagens-rodada/`, terminou. O resultado do serviço era apenas o fim
da investigação: os dois `roteiros.sh` saíram com 1. As quatro execuções cruas sob gdb terminaram normalmente,
com o fim de Duelo e Opções, nas duas dublagens. Não há evidência de queda da x86 nesses caminhos.

| Critério | Resultado julgado nessa rodada |
|---|---|
| USA C PC contra receita anterior | manifesto e ISO lógica iguais por `cmp`; leitor real: 68.611 iguais |
| Adaptador PPC Latino anterior / atual | recusa 00004 / recusa de tamanho, código 7 sem ler a origem |
| C PC e adaptador PPC BR atual | mesma recusa em 00450, células da seleção do Torneio; nenhum destino publicado |
| BR, Duelo x86/PPC | rastro de 39 linhas e 46 leituras iguais; 122 quadros de luta iguais; som, mixer e saves iguais; 9/9 imagens iguais; memória final e telas 38/39 conformes |
| BR, Opções x86/PPC | fim, rastro de 63 linhas, 17 leituras, memória, som, mixer, saves e 11/11 imagens iguais |
| BR, verificadores ainda vermelhos | `confere` lia a USA em vez de DADOS; Duelo também acusa ambiguidade e ausência dos retratos dos marcadores 00923/00921 |
| Latino PPC | bloqueada nos formatos; nenhuma imagem PPC nessa rodada |
| Objetos e saves USA | 399 objetos sem depuração; `.text` SHA1 `94fe2737c0b9f6663ca659685be77a7cd1d36659`; `save_mc.sh` saiu com 0 |

O `roteiros.sh` agora passa `--dados "$DADOS"` tanto ao `confere` quanto ao julgamento da memória por tela.
Sobre os registros preservados de Opções da BR, o `confere` sai com 0 usando seus dados e com 1 usando a USA.
Isso corrige a identificação das seções, sem dispensar nenhuma leitura ou regra de memória. O problema dos
retratos de Duelo continua aberto: a grade de uma modificada pode mudar o que os mesmos botões selecionam.
Não se retirou a exigência de conteúdo vivo para esconder essa falha.

Novos formatos demonstrados pela decomp e conferidos nativamente com os dados intactos da Latino:

- `MPACK_AT` (`include/menu/menu_a.h`) usa o deslocamento do índice pedido. Admite-se a tabela compacta,
  com a entrada 1 exatamente após os N índices, sem sentinela. Isso atende 00452, 00473 e o subpacote da
  seção 33 de Opções. A regra vale somente para leitores MPACK; `BObjFile_GetEntry`, que compara os dois
  índices vizinhos, conserva a tabela estrita e sua sentinela.
- `Bpe_Decode` (`src/sys/bpe.c`) reserva rawSize, mas termina por packSize. Na primeira seção de 00452 e
  00473, rawSize coincide com o fim externo e a reserva é maior que a expansão real. A hipótese de
  sobrescrita pelo montador não é necessária para a conversão nem foi demonstrada. O conversor
  conserva a reserva, limita a expansão a ela, valida o formato somente nos bytes produzidos e recomprime
  esses mesmos bytes. O leitor independente compara todos eles. `Conv_BpeAbrir` continua exigindo tamanho
  exato para seus outros chamadores; a decodificação limitada é interna à conversão dos menus.
- `DuelMenu_Init` e `TourMenu_Init` usam 1..27. Seus pacotes declaram 30, mas o fim continua no índice 28 e
  os três índices seguintes são zero. Aceita-se somente essa variante completa, com início 0x80 e fim exato,
  preservando a contagem 30; índice extra não nulo, fim errado ou qualquer outra contagem continua recusado.
- `CharSel_Init` e `TeamSel_Init` passam toda a lista de músicas por `BgmList_ApplyUnlocks`, retiram quatro
  posições e sobrescrevem a quinta com RANDOM. Na Latino, os ids 26..29 estão nesse final. Ali basta que
  caibam na máscara u32 consultada pelo leitor; as posições que podem chegar ao desenho/som mantêm o teto 25.
  Não se ampliou a lista das músicas realmente selecionáveis.
- Os cenários 00387, 00399 e 00400 têm 24 entradas e início 0x70. `BtlStage` não lê a entrada 25, vazia na USA
  (especificação `cenario.md`, seção 11). Convertem-se as 24 entradas pelo formato existente, sem deslocá-las.

`teste_dublagens_formatos.py` confere os pacotes completos de Torneio, Evolution, Opções e abertura por um
leitor BPE independente, com todos os conteúdos iguais aos conversores individuais. Confere ainda os três
cenários, Duelo e a seleção. Foi visto recusando cópias com índice sobreposto, índice fora do arquivo,
reserva BPE insuficiente, fim errado, índice extra não vazio, contagem de cenário 23 e ids de música fora da
faixa. O próprio verificador independente foi visto falhando com um índice alterado na saída convertida.
Registros em `~/convmods/dublagens-r2/formatos.log` e `ganchos.log`.

O novo censo nativo da Latino tem **3.290 aceitas e 76 recusadas** de 3.366. São nove recusas adicionais
resolvidas; as demais continuam no TSV, sem classificá-las como corrupção. As provas dinâmicas PPC das novas
variantes e a nova igualdade integral USA precisam da segunda rodada. As duas ISOs continuam sem aceite
integral, e ainda não existe uma Latino publicada para conferir em partes pelo leitor real.

### Segunda rodada interrompida no verificador de memória dos menus

A rodada de `ac78f209`, em `~/convmods/dublagens-r2/`, parou antes da igualdade integral USA, dos
instaladores e dos roteiros. As cinco builds, os 399 objetos sem depuração, os formatos da Latino e
os limites passaram. A `.text` manteve SHA1 `94fe2737c0b9f6663ca659685be77a7cd1d36659`.

O ensaio de menus conferiu 690 arquivos USA e 709 conteúdos antecipados iguais por leitor independente,
mas abortou na etapa seguinte: a chamada posicional de `memdiff.pelo_formato` passou os bytes de
`original` no argumento `de`, causando TypeError. A correção passa `original` e `convertido` por nome,
como o próprio comparador já faz. Não se alterou o comparador, o conversor ou o jogo para esse ajuste.
O aprendizado está no guia. O restante da rodada precisa ser executado e julgado; as 76 recusas da Latino
e 156 da BR, as provas integrais e a memória dos retratos continuam pendentes.

A repetição completa em `menus-usa-corrigido.log` saiu com 0: os mesmos 690 arquivos e 709 conteúdos,
memória íntegra conforme, cópias crua e com byte alterado reprovadas tanto na equivalência quanto na memória,
e contêineres truncado e com fluxo inválido recusados pelo C. A continuação em `~/convmods/dublagens-r3/`
recompila as cinco builds para carimbar o commit e confere que as fontes de produto continuam iguais a
`ac78f209` antes de reutilizar formatos e limites da r2. Retoma em tela, avisos e partes, depois executa
USA integral, instaladores, caminhos crus adicionais, roteiros das dublagens e saves. O resultado do serviço
continua sem substituir o julgamento de cada linha da tabela.


### Terceira rodada julgada e lacunas dos modelos (retomada de 4/11)

A continuação `~/convmods/dublagens-r3/` terminou no commit `0c5e6ab4`. O serviço saiu com 0,
mas **os dois roteiros saíram com 1**. As cinco builds, os 399 objetos sem depuração, as mensagens,
as partes sintéticas, a USA integral, as recusas dos instaladores e o cartão USA passaram.
USA: manifesto e ISO lógica iguais por `cmp`, SHA256
`99f06e6b773785041438ce3f30fe3ee252ee327f233b70fec126242dad325384`;
`iso360.c` real leu 68.611 arquivos iguais. A `.text` x86 conserva SHA1
`94fe2737c0b9f6663ca659685be77a7cd1d36659`. Não é aprovação das dublagens.

Nas duas, Duelo terminou com 39 linhas de rastro, leituras e 122 quadros de luta iguais, som,
mixer, saves e 9/9 imagens iguais. Opções passou, incluindo memória por tela e 11/11 imagens.
As únicas reprovações de cada `roteiros.sh` foram os marcadores 00923/00921 do Duelo. As seis
x86 cruas adicionais, Torneio, Evolution e Referência nas duas ISOs, terminaram normalmente.
O `No stack` posterior à saída normal do gdb não indica queda do jogo.

A grade USA tem CUSTOM na célula 98 e RANDOM na 97. A Latino tem 112 células, CUSTOM na 109,
RANDOM na 97. A BR tem 102, CUSTOM na 101 e RANDOM na 100. `ChrGrid_MoveUp` dá a volta e
procura uma célula selecionável, portanto os mesmos botões não alcançam os mesmos marcadores.
Os novos roteiros `duelo_latino` e `duelo_br_beta2` percorrem essas grades e conservam as duas
marcas obrigatórias. Não se alterou o julgamento de memória nem se dispensou a ambiguidade.
A execução crua dos percursos termina; a prova PPC dos blocos vivos continua pendente.

Correções adicionais fundamentadas nos consumidores:

- `ObjSeam_Transform` e `ObjSeam_Draw` (`src/sys/gfxm_d_c.c`) usam `modelo + seamOfs`.
  O fim do último registro de malha não precisa coincidir com a costura. Preserva-se a lacuna
  em bytes, exigindo início alinhado, depois das malhas e dentro da entrada; os vetores são
  limitados por divisão, evitando estouro no cálculo de tamanho de uma entrada malformada.
  Os campos da costura continuam convertidos em suas larguras originais. Isso resolve integralmente
  oito arquivos Latino e dez BR. Outros sete casos que antes paravam na costura continuam recusados
  por conteúdo posterior; não se estendeu a classificação de bytes a esse conteúdo.
- `ChrGrid_Build` (`src/battle/view_a_e.c`) e `DcPass_IsListed` param na contagem. A seleção do
  Torneio BR tem 98 células declaradas e uma célula CUSTOM fora da contagem. A cauda é conservada
  em bytes; a contagem, o tamanho máximo, os ids e as formas das células usadas continuam validados.
- `Shen_Main` só pede `Shen_Run(2)` e `ShenSave_Run(2)`. A seção 1 de 00472 continua sem leitor;
  admite-se também sua extensão medida de 555.776 bytes, sem interpretar números. As outras
  extensões seguem recusadas. O conteúdo efetivo da seção 2 passa pelo conversor de Shenlong.
- `CharRefMode_Main` (`src/menu/menu_h_c.c`) só chama `CharRef_Run(1)`, e `CharRef_Init`
  (`menu_h_b.c`) usa esse índice por MPACK. O 00463 Latino declara 28, mas tem só uma seção,
  início 0x80, fim no índice 2 e índices 3..31 zerados. Essa variante exata é reconhecida nos
  dois passos, cabeçalhos e conteúdo antecipado. Preservam-se a contagem e todos os índices;
  não se altera a tabela estrita usada pelos modelos. O fim deve caber e a cauda externa ser zero.

`teste_dublagens_lacunas.py` compara os 18 modelos completos e seus campos de costura por leitura
independente, preserva a lacuna, confere os quatro pacotes de menu completos por descompressão
independente e verifica a cauda não nula das células. Foi visto recusando início de costura
sobreposto ou fora da entrada, contagem de vértices 0xFFFFFFFF, índices extras ou fim inválido
na Referência, contagem errada, extensão inativa desconhecida e número excessivo de células/formas.
O próprio verificador recusou saídas com um byte da lacuna e um campo da costura alterados.
Registro: `~/convmods/dublagens-r4/lacunas.log`, terminou com tudo certo.

O censo completo desta retomada, conferindo de novo as extrações contra as ISOs e os 3.366
conversores individualmente, dá **Latino 3.300 aceitas / 66 recusadas; BR 3.222 / 144**.
Primeiras recusas: Latino 00523, conflito de tipos do GSDT; BR 00451, DP 4 da Missão 100.
O TSV conserva os motivos iniciais e acrescenta o motivo atual de cada caso. As **210 recusas**
não foram demonstradas como corrupção. Ainda não há dublagem integral publicada, igualdade
positiva PC/PPC nem leitura das partes reais da Latino. A próxima rodada precisa recompilar o
commit final, repetir as regressões e executar os novos percursos e os menus corrigidos na PPC.

### Quarta rodada julgada e consumidores GSDT/Ultimate Battle (5/11/2026)

`~/convmods/dublagens-r4/` terminou no commit `03ed97c4`, com resultado 1 e quatro
falhas funcionais. As cinco builds, objetos, formatos, limites, menus USA, mensagens,
partes sintéticas, instaladores e `save_mc.sh` passaram. A USA continua com manifesto
e ISO lógica iguais por `cmp`, e 68.611 arquivos iguais pelo `iso360.c` real. A `.text`
x86 mantém SHA1 `94fe2737c0b9f6663ca659685be77a7cd1d36659`, com 399 objetos sem
depuração comparados e o mutante recusado.

| Roteiro | Latino | BR BETA2 |
|---|---|---|
| Duelo específico da grade | passou, incluindo 00923/00921 vivos e conformes; 9/9 imagens | passou com as duas marcas; 9/9 imagens |
| Opções | passou, 11/11 imagens | passou, 11/11 imagens |
| Torneio | passou | passou |
| Evolution | reprovou na memória da tela 48, 7.247 palavras na reserva além da expansão marcada | passou |
| Referência | passou | reprovou nas telas 60/600, buffer 0x20800 fora das telas permitidas |
| Shenlong | sete posições com largura 8/4 fora da exceção USA | mesmo motivo |

Nas quatro reprovações também houve fim dos roteiros, imagens, som e saves iguais.
Isso não dispensa as falhas: Evolution Latino tem 17/17 imagens, Referência BR 9/9,
e Shenlong 7/7 por ISO. As doze execuções x86 cruas sob gdb terminaram normalmente.
Os 22 arquivos corrigidos na etapa anterior deram saídas nativas/PPC iguais por byte;
o comparador recusou a cópia alterada. Não constitui conversão integral das ISOs.

Novos casos demonstrados pelos consumidores e testes nesta retomada:

- O GSC ignora o tipo no acesso ao GSDT. Inteiro e float compartilham palavras nas duas
  ISOs e precisam da mesma troca u32. Permite-se essa combinação, com conflito entre
  número e cadeia ainda recusado. Palavras sem operando conservam os bytes mesmo se
  não forem zero. `teste_dublagens_gsc.py` conferiu os 100 arquivos, 67 valores com
  tipos compartilhados e 134 palavras não nulas sem leitor. O leitor independente
  compara todos os bytes. A sonda liga `src/sys/gsc.c` real: origens cruas na x86 e
  saídas convertidas na PPC deram os mesmos endereços relativos e valores para todos
  os operandos. O comparador foi visto falhando com um valor lido adulterado. Essa
  prova de leitores não inicia os episódios nem todos os handlers.
- `MisSel_Draw` usa a linha `0x156 + dp`; o switch de `UbTeamSel_Init` só habilita o
  limite nos casos 1..3. A BR usa DP 4 em sete missões e tem a linha 346 entre as 350
  disponíveis. O conversor valida a linha, inclusive evitando soma com estouro.
  A x86 crua de `missao_br_beta2` terminou: a sonda viu missão 22/DP 4, seleção com
  flags/dpMax/dpLevel zero, vitória e gravação do byte da missão em save +0x394.
- `DiscFusion_Init` usa `MPACK_AT(res, 12)`, só o início da última seção. A BR
  acrescentou 1.888 bytes de textos sem atualizar o fim externo. Converter a seção
  até o fim efetivamente expandido, preservando o sentinela, permite validar os
  índices e todos os textos. Esses bytes não são cauda descartável. A variante vale
  para a tabela de 12 entradas com início 0x40; a tabela estrita dos modelos não mudou.

`teste_dublagens_ub.py` passou: os seis conteúdos de 00451 em cada ISO por
descompressão independente, todos os campos das 100 missões e os textos ampliados
conformes. Foi visto recusando DP sem linha, DP 0xFFFFFFFF, fim externo maior que a
expansão, índice sobreposto e conteúdo truncado. Os próprios comparadores recusaram
DP e byte da extensão adulterados nas saídas. O teste GSDT também recusa tipo 3,
índice fora do pool, conflito com cadeia e cadeia sem NUL.

História crua nas duas ISOs e Disc Fusion cru na BR também terminaram normalmente
sob gdb nesta retomada. Os logs estão em `dublagens-r5/preliminar-*/x86.log`; usam
a x86 de `03ed97c4`, cujo código de jogo não foi alterado pelas correções do conversor.

O censo novamente conferido contra as ISOs dá **Latino 3.301 aceitas / 65 recusadas;
BR 3.244 / 122**, de 3.366 entradas com conversor. São 23 recusas adicionais resolvidas
nativamente. Primeiras recusas atuais: Latino 01474 (cauda do lábio), BR 00681 (índice
da boca de uma fala). Os motivos iniciais e atuais permanecem no [TSV](dublagens-recusas.tsv).
As 187 recusas restantes ainda não foram demonstradas como corrupção.

As fontes novas precisam da rodada do commit final: repetir igualdade USA, compilação
dos instaladores, equivalência PC/PPC das entradas e critérios funcionais, incluindo
Missão 22 e Disc Fusion BR. As quatro falhas da r4 continuam abertas e não foram
dispensadas. Ainda faltam dublagens integralmente aceitas, igualdade positiva dos
instaladores e partes reais da Latino lidas pelo `iso360.c`.

## Dublagens, r5 interrompida e bocas BR compartilhadas (5/11/2026)

A r5 usou `80644c85`, árvore limpa, e terminou em 05/11 às 03:57:19 -03:00
com saída 1. Sua tabela completa está em `~/convmods/dublagens-r5/tabela.tsv`:

| Etapa | Saída | Tempo (s) |
|---|---:|---:|
| build-x86 | 0 | 17 |
| build-x86r | 0 | 22 |
| build-ppc | 0 | 44 |
| build-x86a | 0 | 21 |
| build-ppca | 0 | 45 |
| objetos | 0 | 1 |
| GSDT e leitores reais | 0 | 5 |
| Ultimate Battle | 0 | 28 |
| formatos | 0 | 25 |
| lacunas | 0 | 13 |
| menus USA | 0 | 149 |
| limites | 1 | 38 |

O teste de limites esperava a primeira recusa BR antiga, 00451. O adaptador deu
o retorno correto 4 e recusou 00681 por índice fora de ordem. A expectativa
desatualizada parou a rodada antes de repetir USA integral, instaladores PPC,
roteiros ou saves. Os 399 objetos sem depuração e `.text` passaram por `cmp`
contra a base; SHA1 da `.text`: `94fe2737c0b9f6663ca659685be77a7cd1d36659`.
Não houve novo aceite funcional da r5, nem solução das quatro falhas da r4.

O consumidor de 00681/00731, `BtlScript_GetFile8Entry`, lê só o início da fala,
arredondado a quatro bytes. As entradas 81..300 compartilham a faixa de 0x500;
o leitor não exige ordem crescente. `Conv_LabioLuta` agora conserva essa tabela
e os ids, convertendo uma vez cada faixa física distinta, com limites dados
por uma cópia ordenada dos inícios. Exige as mesmas 300 entradas, cabeçalho
completo, alinhamento, fim válido e chaves que caibam antes da próxima faixa.
As tabelas dos modelos continuam estritas. Ver [formato](../../formatos/historia-luta.md).

Ensaio preliminar `dublagens-r6/bocas-preliminar.log`, pela vez do emulador:
**300 arquivos completos**, 100 de cada ISO, sem diferenças de bytes contra o
leitor independente; os 300 ponteiros por arquivo, contagens e todas as chaves
crus na x86 iguais aos convertidos PPC. A sonda liga o leitor real da decomp;
não inicia o episódio 21. Comparadores recusaram índice, chave e byte opaco
adulterados; o leitor real também acusou a chave alterada. Tabela truncada,
contagem, fim, início, alinhamento, sobreposição e chaves inválidos recusados.
O primeiro mutante de sobreposição reprovou na faixa anterior, por falta de
espaço para cinco chaves, antes de chegar à faixa sobreposta: o ensaio exige
essa causa, sem contar apenas a saída negativa.

O teste de limites corrigido passou inteiro e viu o mutante sem guarda FATX
falhar. BR foi recusada em 00791 por recompressão sem espaço, com destino vazio;
Latino continua recusada antes da conversão por exceder FATX. O censo preliminar
conferiu novamente as extrações contra as duas ISOs: Latino **3.301/65**;
BR **3.246/120**, aceitas/recusadas de 3.366. Só 00681 e 00731 mudaram de estado.
As 185 recusas restantes não são corrupção demonstrada. A primeira Latino,
01474, tem 20 zeros antes da assinatura do lábio; conservar a recusa até
seguir esse caso no consumidor real, sem deslocar os dados.

A r6 repete os critérios com builds do commit final, inclusive USA integral,
104 saídas do núcleo nativo/PPC, censo e primeiras recusas, os novos leitores,
História nas duas ISOs, Missão 22 e Disc Fusion BR. A execução prolongada fica
no serviço próprio e no marcador da fila, conforme o relatório. Mesmo saída
zero dessa rodada não aprova as recusas integrais nem as quatro falhas da r4.
Ainda não há dublagem instalada integralmente, igualdade positiva PC/console,
partes reais Latino ou prova de XDK/console.


## Dublagens: r6 julgada, compressão e caudas dos bancos (5/11/2026)

R6, commit `aba4bda0`, terminou às 07:53:44 -03:00 com resultado 1. As
31 etapas e comandos estão em `~/convmods/dublagens-r6/`; os cinco builds e
399 objetos passaram, `.text` x86 igual à base, SHA1
`94fe2737c0b9f6663ca659685be77a7cd1d36659`. A USA lógica e seu manifesto
repetiram o `cmp` histórico; 68.611 arquivos iguais pelo `iso360.c`. Passaram
GSDT, bocas, UB, formatos, lacunas, 690 menus USA, limites, tela, avisos,
partes sintéticas, 104 saídas PC/PPC, censo, recusas dos instaladores e save.

Duelo específico e Opções passaram nas duas ISOs, incluindo os dois retratos
vivos. História crua terminou nas duas; Missão 22/DP 4 e Disc Fusion crus
terminaram na BR. Isso não aprova seus correspondentes PPC:

| Roteiro | Julgamento r6 |
|---|---|
| História Latino | 14/14 imagens, rastro e 724 quadros de luta iguais; mapa com uma leitura de largura 4 sobre bytes do Flash e memória da tela 10 reprovados |
| História BR | 14/14 imagens, rastro e 674 quadros iguais; mesmas classes de falha |
| Missão 22 BR | PPC para na carga; recusas 02241/02242/02953 e largura do cenário 00382; só 7/12 imagens |
| Disc Fusion BR | PPC para na carga; bancos 03283/03284 recusados; só 21/26 imagens |

A tela 10 tem associação ambígua entre os conteúdos semelhantes 460 s4 e
473 s2, de tamanhos diferentes. Não se dispensou a memória nem se escolheu
referência por maior semelhança. As quatro falhas anteriores da r4 também
continuam abertas. ELFs/mapas das duas rodadas foram conservados com os dumps.

Duas classes de recusa recebem tratamento novo nesta retomada:

- Os cinco BPE BR 00791/00795/00838/00839/00858 têm formato válido e cabem em
  suas entradas originais com alternativas de divisão dos blocos e número
  de códigos reservados. Só são tentadas depois das receitas antigas. A
  saída ainda é expandida inteira e comparada antes de publicar o fluxo.
  `teste_dublagens_recompressao.py` confere tamanho, reserva, expansão e
  cauda por descompressor independente e recusa cópias adulteradas.
- Oito bancos em cada ISO têm cauda depois de `endOfs`, que nenhum dos dois
  leitores inclui na sequência. O conversor preserva todos esses bytes e
  mantém os índices originais. Sonda `Snd_SetupBank` real x86/PPC e teste
  independente dos **1.083 bancos completos** passaram preliminarmente,
  incluindo limites, flags de laço e negativos. Ver o
  [formato de som](../../formatos/som-e-sprites.md).

A primeira recusa Latino continua 01474, sem prova de corrupção. Não se
moveu sua assinatura de lábio. O censo preliminar passou novamente pelas extrações e pelos 3.366 conversores
de cada ISO: **Latino 3.309 aceitas / 57 recusadas; BR 3.259 / 107**. São 21
recusas resolvidas, sem novas recusas. A primeira BR agora é 01483, cauda da
tabela de modelo, ainda sem prova de corrupção. O censo e os instaladores
precisam ser repetidos no commit final; não há ISO integral aceita. A rodada
seguinte deve repetir USA, censo, saídas nativas/PPC e instaladores, além de
Disc Fusion, cujo bloqueio de bancos foi corrigido. Não repetir os quatro
caminhos r4 sem hipótese e correção novas. Partes reais da Latino, igualdade
positiva dos instaladores, XDK e console continuam sem prova.

## Dublagens: r7 julgada e movimentos na r8 (5/11/2026)

A r7 terminou no commit `4d82d285`, árvore limpa, resultado 0, em 5/11 às
11:18:06 -03:00. Foram 30 etapas, todas com saída 0, registradas em
`~/convmods/dublagens-r7/tabela.tsv`. Passaram cinco builds, 399 objetos
sem depuração contra a base e `.text`, GSDT/bocas, recompressão dos cinco
BPE BR, 1.083 bancos com leitores reais, UB/formatos/lacunas/menus USA,
limites/tela/avisos/partes sintéticas, USA integral, 125 saídas nativas/PPC,
censo, recusas dos instaladores, quatro execuções cruas, cinco roteiros,
`save_mc.sh` e árvore final. Não se atribuíram testes novos à r6.

| Caminho r7 | Latino | BR BETA2 |
|---|---|---|
| Duelo específico | 39 linhas, 122 quadros de luta, som/mixer/save, memória e 9/9 imagens iguais; 00923/00921 vivos | mesmos critérios aprovados |
| Opções | 63 linhas, som/mixer/save, memória e 11/11 imagens iguais | mesmos critérios aprovados |
| Disc Fusion | não repetido | **aprovado**, 71 linhas, som/mixer/save, memória nas oito telas e 26/26 imagens iguais |

A USA permanece idêntica por `cmp` do manifesto e da ISO lógica à receita
histórica; o `iso360.c` real conferiu 68.611 arquivos iguais. SHA1 da `.text`
x86: `94fe2737c0b9f6663ca659685be77a7cd1d36659`. Os negativos foram
repetidos. Esses resultados são da r7; não aprovam as dublagens inteiras.
História/Missão 22 r6 e Evolution/Referência/Shenlong r4 continuam abertos.
Os executáveis das provas foram preservados antes de outra build.

Esta retomada corrigiu mais três classes, pelos leitores de `bobj_a.c`:

- Lábios: conservar bytes após as chaves. Count zero ainda precisa da
  leitura u16 em +0x0C, por `keys[count-1].frame`, antes do repouso.
  Não se deslocam assinaturas. Resolve 01498 Latino e 02756/02760 BR.
  Os demais lábios com contagem fora do limite continuam recusados.
- Animações internas: após validar eventos, volumes e 71 trilhas,
  conservar lacunas e caudas não lidas. Resolve doze modelos Latino
  e catorze BR, com 78 conteúdos comparados inteiros independentemente.
- File[1] BR 02241: a tabela delimita cada BPE; o decodificador não lê os
  2.113 bytes após o sentinela. Conservar a cauda externa sem alterar
  packSize. A sonda exerceu 414 cargas reais, inclusive BPE vazios.

`teste_dublagens_movimentos.py` exige cobertura integral dos 30 arquivos,
confere todos os bytes dos recursos envolvidos e compara os leitores reais
de lábios, carga de animação e consultas de eventos. Seus comparadores
nativos recusaram reserva/índice, número, duração e bytes sem leitor
adulterados; as guardas recusaram cabeçalho curto, contagem de chaves,
trilha e packSize fora do recurso. A etapa PPC e os negativos próprios
dos leitores precisam passar na r8 do commit final. As primeiras sondas
incompletas foram corrigidas e não contam como prova.

O censo preliminar r8 reconferiu todas as extrações contra as ISOs e os
3.366 conversores individualmente: **Latino 3.322 aceitas / 44 recusadas;
BR 3.276 / 90**. Nenhuma recusa nova. Primeiras recusas ainda 01474 e
01483; em 01474 o diagnóstico agora alcança 164 chaves fora da entrada 60.
As **134 recusas** restantes não foram demonstradas como corrupção.
Mantém-se a recusa integral. A r8 repetirá as regressões e os cinco
roteiros aprovados, sem repetir caminhos reprovados sem correção nova.
Ainda faltam conversão integral positiva PC/PPC, jogo com a ISO inteira
instalada e Latino única/partes reais pelo leitor do console.


## Dublagens: r8 julgada e índices de lábios na r9 (5/11/2026)

A r8 terminou em 5/11 às 16:21:38 -03:00, commit `89ca2bd2`, árvore limpa,
resultado 0. As **31 etapas** de `~/convmods/dublagens-r8/tabela.tsv`
passaram: cinco builds, objetos, GSDT/bocas/movimentos, recompressão/bancos,
UB/formatos/lacunas/menus USA, limites/tela/avisos/partes, USA integral,
155 saídas nativas/PPC, censo, instaladores, quatro cruas, cinco roteiros,
save e árvore. Os leitores reais confirmaram as 78 animações internas,
414 cargas BPE e lábios vazios, inclusive os negativos de leitura.
A revisão dos diagnósticos passou, com o mutante que sobrescreve a recusa
do manifesto acusado. Os executáveis e objetos r8 foram conservados em
`dublagens-r8/builds` antes de outra build.

| Roteiro r8 | Latino | BR BETA2 |
|---|---|---|
| Duelo específico | 39 linhas, 122 quadros de luta, memória/retratos, som/mixer/save, 9/9 imagens | mesmos critérios aprovados |
| Opções | 63 linhas, memória/som/mixer/save, 11/11 imagens | mesmos critérios aprovados |
| Disc Fusion | não repetido | 71 linhas, oito telas de memória, som/mixer/save, 26/26 imagens |

A USA lógica e o manifesto repetiram o `cmp` à receita histórica;
`iso360.c` conferiu 68.611 arquivos iguais. Foram comparados 399 objetos
sem depuração contra a base; só o diagnóstico permitido difere. SHA1 da
`.text`: `94fe2737c0b9f6663ca659685be77a7cd1d36659`. Censo r8: Latino
3.322/44 e BR 3.276/90, aceitas/recusadas; os instaladores recusaram as
origens e deixaram os destinos vazios. R8 não aprova as ISOs inteiras,
História/Missão 22 r6 nem Evolution/Referência/Shenlong r4.

Nesta retomada, os consumidores demonstraram mais dois casos:

- A tabela externa dos slots não inclui os bytes após seu sentinela.
  Validar até esse fim e preservar a cauda, como já se fazia no file[1].
  As tabelas internas dos efeitos continuam estritas. A BR 02242 alcança
  outra recusa de câmera e continua recusada, sem aprovar a Missão 22.
- `BObjFile_GetEntry` só usa o próximo índice para reconhecer NULL. As
  chaves de um lábio seguem count e podem atravessar outro início dentro
  da área de lábios. Guardar as contagens antes de trocar a união de
  campos u16 uma vez. Arredondar os inícios para baixo a quatro bytes,
  como o leitor. Isso também evita 13 recusas novas por alinhamento,
  encontradas e corrigidas no primeiro censo da retomada.

`teste_dublagens_slots.py` compara a área inteira de lábios por leitor
independente, caudas intactas e os recursos anteriores à saída r8 de uma
cópia sem lábios/cauda. Compara também índices pelos três leitores reais e
200 índices de lábio por modelo, mapas de bytes/bits e controles alterados.
São 27 recusas antigas resolvidas mais 13 controles com índices arredondados
e dois controles USA com cauda artificial. Isso não é comparação independente
dos demais formatos nem prova de todas as falas em jogo.

As provas nativas ficam em `dublagens-r9/slots-nativo3.log`. A rodada r9
repete no commit final os leitores PPC, censo, igualdade USA/objetos,
195 saídas nativas/PPC, recusas dos instaladores e os cinco roteiros já
aprovados. Os caminhos reprovados não foram repetidos sem correção nova.
O relatório externo registra os resultados do censo preliminar, o commit e
a armação da espera longa. Nenhuma dublagem tem conversão integral positiva,
igualdade positiva PC/console ou partes Latino reais aprovadas no leitor.

Censo preliminar r9, após corrigir o arredondamento: **Latino 3.338 aceitas /
28 recusadas; BR 3.287 / 79**, de 3.366 conversores. São 16 e 11 recusas
resolvidas, sem novas recusas. As primeiras agora são Latino 01514 e BR
01490, cujo fim externo ultrapassa os bytes presentes. Isso ainda não
prova queda da ISO crua, especialmente com os buffers fixos de slot.
As 107 recusas restantes continuam em investigação. O censo final r9 e a
igualdade dos instaladores precisam repetir estes resultados no commit final.

## Dublagens: r9 julgada e cauda da última chave de câmera (5/11/2026)

A r9 terminou em 5/11 às 19:09:59 -03:00, commit `203d7307`, árvore limpa,
resultado 0. As **32 etapas** de `~/convmods/dublagens-r9/tabela.tsv`
passaram, incluindo os 42 slots e a chave compartilhada adulterada, 195
saídas nativas/PPC iguais por byte, cinco roteiros, quatro cruas e save.
O julgamento também recusou uma tabela com a etapa slots adulterada para
saída 1. Executáveis, mapas e dados de memória da r9 foram preservados.

| Prova r9 | Resultado |
|---|---|
| USA integral | ISO lógica e manifesto iguais por `cmp` à receita histórica; `iso360.c`: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 por `objcopy --strip-debug` e `cmp`; só diagnóstico permitido difere; `.text` igual, SHA1 `94fe2737c0b9f6663ca659685be77a7cd1d36659` |
| Duelo nas duas | 39 linhas de rastro, 122 quadros de luta, memória/retratos, som/mixer/save e 9/9 imagens |
| Opções nas duas | 63 linhas, memória/som/mixer/save e 11/11 imagens |
| Disc Fusion BR | 71 linhas, memória nas oito telas, som/mixer/save e 26/26 imagens |
| Censo oficial | Latino 3.338/28; BR 3.287/79, aceitas/recusadas de 3.366 |
| Instaladores | PC recusa Latino 01514 e BR 01490; adaptador PPC recusa Latino por FATX e BR no mesmo arquivo; destinos vazios |

Nenhuma dublagem passou integralmente. História/Missão 22 r6 e
Evolution/Referência/Shenlong r4 continuam abertos. Os cinco roteiros
usam conversão dos arquivos lidos, não uma ISO integral instalada.

Nesta retomada, a x86 crua demonstrou o leitor de duas câmeras BR, em
02172/02242: só falta a cauda opaca da última chave. O conversor agora
exige os três campos lidos, mantendo o passo 0x20 e todos os offsets e
contagens. A receita das chaves completas continua igual. Ver o
[formato](../../formatos/personagem.md#512-entradas-0x292b-e-0x250x28-animação-de-câmera-democamanim).

O ensaio nativo novo comparou **seis arquivos e oito câmeras**, com
interpretação independente da câmera inteira, mapas de bytes/bits,
leitores reais e guarda após cada recurso. Os demais recursos foram
comparados à ferramenta r9 numa cópia com câmeras vazias. Contagem,
valor de chave e byte opaco adulterados foram recusados; limites de
canais/pose/chaves, cabeçalho curto e último valor incompleto também.
A versão anterior recusou os dois arquivos originais. A primeira execução
do ensaio escolheu um controle Latino ainda recusado por outro formato;
a prova nativa completa foi refeita com um controle aceito.

Censo preliminar r10: **Latino 3.338/28, BR 3.289/77**, duas recusas
resolvidas e nenhuma nova. As **105 restantes** não foram demonstradas
como corrupção. Nos primeiros slots, já faltam cabeçalhos de lábios,
e o efeito da reserva maior precisa ser investigado. A câmera resolvida
não aprova a Missão 22, ainda bloqueada por outros recursos.

A r10 repete as regressões no commit final, acrescentando a prova PPC
das câmeras e duas saídas completas ao comparador nativo/PPC (197 no
total). Censo final e instaladores repetem as primeiras recusas. Não se
repetem caminhos reprovados sem uma hipótese que remova seus bloqueios.
O relatório externo e o marcador da fila registram a armação. Ainda
faltam conversão integral positiva, igualdade positiva PC/console e
Latino única/partes reais lidas pelo `iso360.c`. Sem XDK ou console.


## Dublagens: r10 julgada e enchimento final ausente na r11 (5/11/2026)

A r10 terminou às 22:21:11 -03:00, commit `90bcc8d0`, árvore limpa,
resultado 0. As **33 etapas** de `~/convmods/dublagens-r10/tabela.tsv`
passaram. A prova PPC das oito câmeras em seis arquivos confirmou o leitor
real, o valor da última chave adulterado e a guarda da chave ausente nas
duas arquiteturas. Os executáveis, mapas e memórias foram preservados em
`dublagens-r10/builds`. O julgamento também recusou uma tabela que trocava
a saída da etapa câmeras por 1.

| Prova oficial r10 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 sem depuração por objcopy/cmp; só diagnóstico permitido difere; .text igual à base, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659 |
| Conversores nativo/PPC | 197 saídas iguais por byte, 100 Latino e 97 BR, com negativos |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save, 9/9 imagens |
| Opções nas duas | 63 linhas, memória/som/mixer/save, 11/11 imagens |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save, 26/26 imagens |
| Censo final | Latino 3.338/28, BR 3.289/77, aceitas/recusadas |
| Instaladores | PC recusa Latino 01514 e BR 01490; adaptador PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

A r10 não aprova as dublagens inteiras. Continuam os bloqueios funcionais
r4/r6. Os cinco roteiros convertem só os arquivos lidos, sem uma ISO
integral instalada. Nenhuma recusa restante foi classificada como corrupção.

Nesta retomada, o leitor mostrou que doze modelos só perdem enchimento
após o último lábio. O sentinela externo é preservado mesmo além do tamanho
físico; todos os inícios e campos lidos precisam caber nos bytes presentes.
A regra vale só para o file[0] completo de 252 entradas. Não modifica
contagens, índices ou tamanhos, não cria zeros e não estende limites de
outros formatos. Ver o [formato](../../formatos/personagem.md#22-enchimento-final-ausente-no-modelo-completo-5112026-r11).

O novo ensaio passou nativamente em **14 arquivos**, incluindo os doze
antes recusados e dois controles USA. Compara independentemente a área
inteira de lábios, a referência r10 dos demais recursos, mapas de bytes e
bits, e os 200 lábios nos leitores reais com guarda. O comparador recusou
sentinela, chave e byte opaco adulterados; a função real recebeu SIGSEGV
na cópia sem a última chave. Guardas do conversor recusaram início fora,
ordem, cabeçalho/chaves ausentes e tabela curta. A prova PPC fica na r11.

Os primeiros ensaios escolheram um controle USA de efeitos, incompatível
com o escopo de modelos, e um candidato BR ainda recusado por VIF. Também
corrigiram a expectativa de um negativo cujo cabeçalho falta, sem início
fora do arquivo. Pararam sem aprovação; a execução inteira válida é
`dublagens-r11/fins-nativo4.log`. Nove dos 21 candidatos com lábios
presentes mantêm recusas em outros formatos, conferidas individualmente.
O ensaio anterior dos 42 slots foi repetido nativamente e passou.

A r11 armada acrescenta os novos leitores PPC e doze saídas completas
ao comparador nativo/PPC, além de repetir censo, instaladores, USA,
objetos, cinco roteiros e save no commit final. Os caminhos r4/r6 não são
repetidos sem correção dos bloqueios. Ainda faltam conversões integrais
positivas, igualdade positiva dos instaladores e Latino única/partes reais
pelo iso360.c. Sem XDK, console ou FTP.


Censo preliminar r11, com todas as extrações reconferidas contra as ISOs:
**Latino 3.340 aceitas / 26 recusadas; BR 3.299 / 67**, de 3.366 entradas
com conversor em cada uma. Duas e dez recusas resolvidas, nenhuma nova.
As **93 restantes** não são corrupção demonstrada. Primeiras recusas:
Latino 01514 e BR 01490, agora com diagnóstico de início fora dos bytes
presentes. O TSV preserva os motivos iniciais e registra os atuais.

## Dublagens: r11 julgada e tabelas compactas dos efeitos (6/11/2026)

A r11 terminou às 00:50:58 -03:00, commit `c3227bc2`, árvore limpa,
resultado 0. As **34 etapas** de `~/convmods/dublagens-r11/tabela.tsv`
passaram. O julgamento conferiu cada código e os logs, incluindo os 14
modelos com fins curtos na x86/PPC, a guarda da última chave e a chave
adulterada. Uma cópia da tabela com a etapa fins alterada para saída 1
foi recusada. Builds e mapas foram preservados antes da próxima rodada.

| Prova oficial r11 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 sem depuração por objcopy/cmp; só diagnóstico permitido difere; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659 |
| Conversores nativo/PPC | 209 saídas iguais por byte, 102 Latino e 107 BR, com negativos |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save, 9/9 imagens |
| Opções nas duas | 63 linhas, memória/som/mixer/save, 11/11 imagens |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save, 26/26 imagens |
| Censo final | Latino 3.340/26, BR 3.299/67, aceitas/recusadas |
| Instaladores | PC recusa Latino 01514 e BR 01490; adaptador PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

R11 não aprova as dublagens inteiras. Os roteiros convertem os arquivos
lidos, sem ISO integral instalada. Continuam os bloqueios r4/r6 e não
se demonstrou corrupção nas recusas restantes.

Nesta retomada, sete arquivos passaram após seguir a tabela compacta da
entrada 6 dos efeitos: Latino 02012/02022/02212/02242/02532/02922 e BR
02142. A regra exige os oito recursos presentes em ordem, bits 7..9
desligados e bloco de bits apontando para si. Conserva índices e caudas,
sem estender recursos internos. O [formato](../../formatos/personagem.md#variante-compacta-das-dublagens-6112026-r12)
registra os consumidores e o limite da exceção.

O ensaio nativo completo passou em nove arquivos, com dois controles USA,
mapas de bytes/bits, índices/bits/caudas independentes e recursos anteriores
conferidos à referência r11 normalizada. A sonda exerceu os leitores reais
e a seleção dos gerenciadores em quatro combinações de rajada. Índices,
bits, recursos e caudas adulterados foram acusados. Nove candidatos
continuam recusados por outra tabela interna, conferida no ensaio.

Censo preliminar r12: **Latino 3.346/20; BR 3.300/66**, aceitas/recusadas
de 3.366. São sete recusas resolvidas, sem novas; as **86 restantes**
continuam em investigação. Primeiras recusas permanecem 01514 e 01490.
A r12 repete os critérios no commit final, acrescentando os leitores PPC
dos pacotes e sete saídas completas, 216 no total. Ainda faltam conversões
integrais positivas, igualdade positiva PC/console e Latino única/partes
reais pelo iso360.c. Sem XDK, console ou FTP.


## Dublagens: r12 julgada e três pares das câmeras BR (6/11/2026)

A r12 terminou às 03:22:57 -03:00, commit `31522368`, árvore limpa,
resultado 0. As **35 etapas** passaram. O julgamento conferiu tabela,
logs e os nove pares de saídas dos leitores reais de pacotes x86/PPC.
Uma cópia da tabela com a etapa pacotes alterada para saída 1 foi
recusada. Builds, objetos, mapas e memórias foram preservados em r12/builds.

| Prova oficial r12 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 sem depuração por objcopy/cmp; só diagnóstico permitido difere; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659 |
| Conversores nativo/PPC | 216 saídas iguais por byte, 108 de cada ISO, com negativos |
| Pacotes de efeitos | nove arquivos, incluindo sete recusas resolvidas, índices/bits/gerenciadores x86/PPC e negativos |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save, 9/9 imagens |
| Opções nas duas | 63 linhas, memória/som/mixer/save, 11/11 imagens |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save, 26/26 imagens |
| Censo final | Latino 3.346/20; BR 3.300/66, aceitas/recusadas |
| Instaladores | PC recusa Latino 01514 e BR 01490; adaptador PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

R12 não aprova as dublagens inteiras nem os bloqueios r4/r6. A conversão
dos roteiros continua limitada aos arquivos lidos, sem ISO integral instalada.

Nesta retomada, os dois gerenciadores de técnicas demonstraram que só
três pares de índices selecionam câmeras. Em seis arquivos BR, limites
antigos não são inícios ativos ou não têm consumidor. A conversão agora
segue esses pares e valida os campos das câmeras até o fim externo
presente, exclusivamente na variante de oito recursos com os posteriores
desativados. Ver o [formato](../../formatos/personagem.md#limites-antigos-das-três-câmeras-br-6112026-r13).

A prova nativa completa passou em **oito arquivos e nove câmeras**, com
dois controles USA. Compara o arquivo inteiro, índices/câmeras de forma
independente, demais recursos contra a referência r12 normalizada, mapas
de bytes/bits, seleção pelos dois gerenciadores e avaliação real. Os
comparadores recusaram índice, limite não consumido, campo, byte opaco e
chave adulterados. A guarda acusou chave ausente na x86. O primeiro
ensaio parou por um negativo que apenas mudava a técnica selecionada;
a terceira execução inteira é a válida. A prova PPC fica na r13.

O censo preliminar r13 reconfere as extrações das duas ISOs e exige
cobertura integral das aceitas. Seis recusas BR foram resolvidas:
01772/02112/02422/02532/03002/03012. Latino permanece **3.346/20**;
BR passa a **3.306/60**, sem recusa nova. As **80 restantes** não foram
demonstradas como corrupção. Latino 02222/02642 e BR 02032 mantêm
recusas de início ativo ou chaves ausentes.

A r13 acrescenta os novos leitores PPC e seis saídas completas ao
comparador, **222** no total, repetindo os critérios no commit final.
Ainda faltam conversões integrais positivas PC/console, jogo com a ISO
inteira instalada e Latino única/partes reais pelo iso360.c. Os caminhos
r4/r6 não se repetem sem hipótese/correção nova. Sem XDK, console ou FTP.


## Dublagens: r13 julgada e emissores/câmera de BR 01782 (6/11/2026)

A r13 terminou às 05:54:04 -03:00, commit `0308ad35`, árvore limpa,
resultado 0. As **36 etapas** passaram. O julgamento conferiu cada código,
os logs e oito pares de saídas dos gerenciadores e nove da avaliação de
câmeras x86/PPC, incluindo guardas e negativos. Uma cópia da tabela com
indices-cameras alterada para saída 1 foi recusada. As cinco builds,
objetos, mapas, memórias e carimbos foram preservados em r13/builds.

| Prova oficial r13 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 sem depuração por objcopy/cmp; só diagnóstico permitido difere; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659 |
| Conversores nativo/PPC | 222 saídas iguais por byte, 108 Latino e 114 BR, com negativos |
| Câmeras r13 | oito arquivos, nove câmeras, gerenciadores/avaliação/guarda x86/PPC e negativos |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save, 9/9 imagens |
| Opções nas duas | 63 linhas, memória/som/mixer/save, 11/11 imagens |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save, 26/26 imagens |
| Censo final | Latino 3.346/20; BR 3.306/60, aceitas/recusadas |
| Instaladores | PC recusa Latino 01514 e BR 01490; adaptador PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

A r13 não aprova as dublagens inteiras nem os bloqueios r4/r6. Os roteiros
convertem os arquivos lidos, sem uma ISO integral instalada.

BR **01782** agora converte nativamente após seguir três diferenças:
chaves finais do arco dentro dos bytes presentes apesar do sentinela,
cabeçalho de emissores vazio no próprio pacote e câmera que continua
na cauda física do file[2]. As regras preservam todos os índices, tamanhos
e bytes opacos; não completam a origem nem usam reserva de heap. Ver o
[formato](../../formatos/personagem.md#conjunto-vazio-último-arco-e-câmera-na-cauda-6112026-r14).

A prova nativa completa compara arquivo inteiro, mapas de bytes/bits,
recursos anteriores contra a r13 normalizada, as três chaves dos arcos,
seleção pelos dois gerenciadores, avaliação da câmera e dois controles USA.
Comparadores acusaram índice, sentinela, cabeçalho vazio, chave, câmera e
cauda adulterados. Campos removidos provocaram SIGSEGV nos dois leitores
reais com guarda. A prova não executa partículas ou uma técnica numa luta.
O ensaio inicial com limite físico amplo demais foi recusado pela regressão;
a execução inteira válida é `r14/conjuntos-nativo-prova.log`.

Censo preliminar r14: **Latino 3.346/20; BR 3.307/59**, de 3.366 entradas
com conversor. Uma recusa resolvida, nenhuma nova; as **79 restantes**
continuam em investigação, sem corrupção demonstrada. As duas 02132
continuam sem última chave dentro do conjunto. As nove tabelas e as nove
câmeras das provas anteriores foram novamente conferidas nativamente.

A r14 preparada repete os critérios no commit final, acrescenta os leitores
PPC e BR 01782 ao comparador, **223 saídas** no total. Ainda faltam as
conversões integrais positivas PC/console, jogo lendo cada ISO inteira
instalada e Latino única/partes reais pelo iso360.c. Os caminhos r4/r6
não se repetem sem correção nova. Nenhum texto inglês mudou, nem houve
XDK, console ou FTP.


## Dublagens: r14 reprovada por ampliar uma câmera que já cabia (6/11/2026)

A r14 terminou às 06:20:48 -03:00, commit `42123908`, resultado 1.
As cinco builds, objetos e quatro famílias anteriores passaram; a etapa
cameras falhou na comparação integral de BR 02242. Foram dez etapas
aprovadas e uma reprovada. As outras 26 etapas não foram executadas,
inclusive conjuntos PPC, USA integral, censo, instaladores e roteiros.
Não há 223 saídas oficiais nem novos roteiros aprovados nessa rodada.
As cinco builds foram preservadas em `r14/builds`. O julgamento recusou
uma cópia da tabela que transformava a falha em saída zero.

A extensão introduzida para BR 01782 também atingia a forma de câmera
única de BR 02242. Neste controle, os campos lidos já cabem no limite
interno; ampliar transformava a última chave curta em completa e trocava
oito bytes opacos da referência anterior. O comparador detectou a
regressão sem qualquer mudança no teste ou na referência. A correção
confere os campos crus antes de escolher o limite: se já cabem, mantém
o limite anterior. A forma delimitada da r14 continua obrigatória para
ampliar quando necessário, e Conv_Camera ainda valida a câmera inteira.

A prova nativa de câmeras passou novamente nos seis arquivos e oito
recursos, incluindo o arquivo inteiro de BR 02242, chaves adulteradas,
guarda e negativos. Pacotes (nove arquivos), índices (oito arquivos/nove
câmeras) e conjuntos BR 01782 com dois controles USA também passaram
nativamente de novo, com comparadores adulterados, leitores e guardas.
O censo preliminar r15 reconferiu os arquivos contra as duas ISOs:
Latino 3.346/20 e BR 3.307/59, uma recusa resolvida desde r13, nenhuma
nova. Essas provas estão em `~/convmods/dublagens-r15/nativo.log`.
A r15 repete a rodada completa no commit da correção,
com os leitores de BR 01782, regressões, USA e 223 saídas previstas.
Nenhum teste foi afrouxado para aceitar os bytes divergentes. O SHA1 da
.text x86 da r14 permanece igual à base:
`94fe2737c0b9f6663ca659685be77a7cd1d36659`, com 399 objetos comparados por
objcopy --strip-debug e cmp, só o diagnóstico permitido diferente.

O aceite integral continua pendente. Valem como rodada integral anterior
apenas as provas da r13. As 79 recusas preliminares e os bloqueios r4/r6
não foram resolvidos por essa correção. Nenhum texto inglês mudou,
sem XDK, console ou FTP.


## Dublagens: r15 julgada, índices reutilizados e r16 (6/11/2026)

A r15 terminou às 08:46:32 -03:00, commit `bf82daea`, resultado 0,
árvore limpa e 37 etapas aprovadas. O julgamento conferiu os códigos,
logs, carimbos e arquivos, recusando uma tabela com conjuntos adulterado
para saída 1. As cinco builds foram preservadas em r15/builds.

| Prova oficial r15 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 sem depuração por objcopy/cmp, só diagnóstico permitido diferente; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659 |
| Conversores nativo/PPC | 223 saídas iguais por byte, 108 Latino e 115 BR; cópias adulteradas recusadas |
| Câmeras e conjuntos | BR 02242 inteiro preservado; BR 01782 com dois controles USA, oito pares de leitores reais iguais, guardas x86/PPC e negativos |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save, 9/9 imagens |
| Opções nas duas | 63 linhas, memória/som/mixer/save, 11/11 imagens |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save, 26/26 imagens |
| Censo final | Latino 3.346/20; BR 3.307/59, aceitas/recusadas |
| Instaladores | PC recusa Latino 01514 e BR 01490; PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

Nesta retomada, Latino 01765/01769 passaram nativamente após respeitar o
índice reutilizado dos lábios, sem ordenar a origem. O teste atualizado
falhou com o conversor anterior. Os 44 arquivos da prova de slots,
as regressões de câmeras/fins/pacotes/índices/conjuntos e os negativos
passaram nativamente. O censo preliminar reconferiu as extrações contra
as ISOs: **Latino 3.348/18, BR 3.307/59**, nenhuma recusa nova. PPC da
correção ainda pendente. Ver [formato](../../formatos/personagem.md#23-índice-de-lábio-que-volta-a-uma-faixa-anterior-6112026-r16).

Em 20 arquivos ainda recusados, a x86 crua com guarda caiu dentro de
BtlObj_SetSubState lendo count de cabeçalhos ausentes. Latino:
01514/01518/01695/01699. BR: 01490/02013/02015/02016/02017/02018/02019/
02020/02793/02794/02797/02798/02953/02954/02957/02958. Na Latino 01514,
a entrada 252 aponta a 0xBB340 num arquivo de 0xBB32E bytes. Na BR 01490,
a 251 aponta a 0xA8EB0 em 0xA8EA4 bytes. Os dois pares são ativos.

Os controles USA 01473, Latino 01765/01769 e BR 01483 terminaram
normalmente. O julgador recusou cópias com sinal, campo e índice alterados.
São falhas do uso dirigido desses recursos crus; não se demonstrou que
uma luta os peça automaticamente. Todas ficam na segunda língua de
BtlObj_BindTables. Não excluir essa língua, completar bytes ou considerar
os 57 casos restantes como corrupção. Logs e tabela em
`~/convmods/dublagens-labios-crus/` e prova repetida em r16/labios-crus-nativo.

A r16 preparada repete a conferência no commit final: **38 etapas**,
acrescentando diagnóstico PPC dos cabeçalhos ausentes, 44 slots,
**225 saídas previstas** (110 Latino/115 BR), USA integral, instaladores,
roteiros e save. No diagnóstico PPC somente tabela e campos dos lábios
presentes recebem troca de bytes; não é um modelo convertido nem uma
exceção do conversor. Ainda não há conversão integral positiva de
qualquer dublagem, jogo lendo sua ISO inteira instalada ou Latino real
única/partes pelo iso360.c. Bloqueios r4/r6 preservados, sem repetir sem
correção. Nenhum texto inglês mudou. Sem XDK, console ou FTP.

## Dublagens: r16 julgada e o modelo de 251 entradas (6/11/2026)

A r16 terminou às 11:20:30 -03:00, commit `8ff03648`, árvore limpa,
resultado 0 e **38 etapas aprovadas**. O julgamento conferiu ordem,
códigos, carimbos, logs e arquivos. Uma cópia da tabela com slots
alterado para saída 1 foi recusada. As cinco builds, objetos e mapas
foram preservados em `~/convmods/dublagens-r16/builds` antes de recompilar.
As 66 imagens dos cinco roteiros foram novamente comparadas por cmp.

| Prova oficial r16 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 sem depuração por objcopy/cmp; só diagnóstico permitido diferente; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659 |
| Conversores nativo/PPC | 225 saídas iguais por byte, 110 Latino e 115 BR, novamente comparadas no julgamento |
| Slots | 44 arquivos, incluindo Latino 01765/01769; índices, lábios, recursos anteriores, mapas e negativos conformes |
| Cabeçalhos ausentes | 20 falhas no leitor real x86 cru, repetidas na visão PPC; quatro controles e mutantes conformes; alcance automático não demonstrado |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save; 9/9 imagens por ISO |
| Opções nas duas | 63 linhas, memória/som/mixer/save; 11/11 imagens por ISO |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save; 26/26 imagens |
| Censo final | Latino 3.348/18; BR 3.307/59, aceitas/recusadas de 3.366 por ISO |
| Instaladores | PC recusa Latino 01514 e BR 01490; PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

O uso dirigido nativo agora explica mais 13 recusas: Latino
02433/02434/02437/02438 e BR 02004/02023/02024/02027/02028/
02173/02174/02177/02178. BtlObj_SetSubState cai ao ler a última chave,
além do tamanho físico. São **33 leituras ausentes demonstradas** com
os 20 cabeçalhos anteriores. O verificador exige função, campo,
índice, ponteiro e tamanho; recusa sinal/função/campo/índice alterados
e a cópia USA com count adulterado. Não demonstra sua chamada automática
em luta, nem permite dispensar a língua. PPC dos 13 casos novos pendente.

BR **02309** passou nativamente após seguir os 252 índices fixos que o
jogo consulta, apesar da palavra 251 no cabeçalho. Todos já existiam
na tabela de 0x400 bytes, inclusive o par da entrada 252. Contagem,
índices e tamanho permanecem originais. O teste de slots atualizado
falhou antes da correção e passou depois em 45 arquivos, com 200 lábios
por modelo, comparação integral, mapas e cópias adulteradas. Ver o
[formato](../../formatos/personagem.md#24-contagem-251-com-os-252-índices-presentes-6112026-r17).

O censo nativo r17 reconferiu as extrações contra as ISOs: **Latino
3.348/18; BR 3.308/58**, uma recusa resolvida e nenhuma nova. Das
**76 recusas restantes**, 33 têm a leitura ausente demonstrada no uso
dirigido e **43 continuam sem causa provada**, sem classificar como
corrupção. A r17 repetirá os critérios no commit final, acrescentando BR 02309,
**226 saídas previstas**, os 45 slots e os 33 diagnósticos x86/PPC.
Não atribuir à r17 provas ainda não executadas. Continuam pendentes
as conversões integrais positivas PC/console e Latino real única/partes
pelo iso360.c; os roteiros aprovados só convertem os arquivos lidos.
Os bloqueios r4/r6 permanecem, sem repetir sem hipótese ou correção nova.
Nenhum texto inglês mudou. Sem XDK, console ou FTP.

## Dublagens: r17 julgada e caudas das bocas BR (6/11/2026)

A r17 terminou às 13:54:24 -03:00, commit `3c0f4fda`, resultado 0,
árvore limpa e **38 etapas aprovadas**. O julgamento conferiu ordem,
códigos, carimbos, logs e arquivos, repetiu os 226 pares de saídas e
os oito pares de leitores de conjuntos. Recusou uma tabela com slots
alterado de 0 para 1. As cinco builds foram preservadas em r17/builds;
as 66 imagens dos cinco roteiros foram comparadas novamente por cmp.

| Prova oficial r17 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 sem depuração por objcopy/cmp, só diagnóstico permitido diferente; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659; objeto adulterado recusado |
| Conversores nativo/PPC | 226 saídas iguais por byte, 110 Latino e 116 BR |
| Slots | 45 arquivos; BR 02309 mantém 251 no cabeçalho, 252 índices e 200 lábios conferidos na PPC |
| Campos ausentes | 20 contagens e 13 últimas chaves ausentes na x86 crua, repetidas na visão PPC; controles e mutantes conformes; alcance automático não provado |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save; 9/9 imagens por ISO |
| Opções nas duas | 63 linhas, memória/som/mixer/save; 11/11 imagens por ISO |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save; 26/26 imagens |
| Censo final | Latino 3.348/18; BR 3.308/58, aceitas/recusadas de 3.366 por ISO |
| Instaladores | PC recusa Latino 01514 e BR 01490; PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

Nesta retomada, BR 02623/02624/02627/02628 passaram nativamente após
preservar os bytes posteriores ao pacote da boca. Não se alteraram os
índices, QWC, end ou os bytes da cauda. A prova atualizada falhou antes
da correção no motivo esperado e depois passou nos quatro arquivos e
dois controles: comparação integral, mapas bytes/bits, 22 cadeias no
rebase real com guarda e cópias adulteradas. O verificador inteiro
recusou uma entrada USA adulterada. Ver [formato](../../formatos/personagem.md#451-cauda-depois-do-pacote-da-boca-6112026-r18).

O censo nativo r18 reconferiu as extrações contra as ISOs: Latino
**3.348/18**, BR **3.312/54**, quatro recusas resolvidas e nenhuma nova.
Restam **72 recusas**, 33 campos ausentes demonstrados e **39 sem causa
provada**. A r18 preparada repetirá os critérios no commit final em **39 etapas**,
incluindo essa família na PPC e quatro saídas BR adicionais. Não lhe
atribuir resultados antes de julgar seus arquivos. Os 33 campos ausentes
continuam sem prova de alcance automático e os bloqueios r4/r6 permanecem.
Ainda faltam conversões integrais positivas das dublagens e Latino real
única/partes pelo iso360.c. Os roteiros aprovados convertem os arquivos
lidos, sem instalar a ISO inteira. Nenhum texto inglês mudou. Sem XDK,
console ou FTP.

## Dublagens: r18 julgada, caudas de textura e correção da r19 (6/11/2026)

A r18 foi julgada: **39 etapas aprovadas**, 230 saídas nativo/PPC
iguais por byte, os cinco roteiros, USA integral, objetos/.text e
save_mc.sh conformes. O julgador voltou a recusar uma tabela com slots
adulterado. As quatro bocas BR têm 22 cadeias x86/PPC conferidas.
As cinco builds ficaram preservadas em r18/builds.

No commit 6f6659ca, a r19 passou nas 14 etapas anteriores a fins,
incluindo **dez arquivos e 20 recursos de textura na x86/PPC**.
A cauda após o último pacote das entradas 12..17 de file[0] é preservada
sem alargar pacotes ou converter bytes não lidos. Rosto/HUD continua
estrito. Ver [formato](../../formatos/personagem.md#44-arquivos-de-textura-entradas-1-12-13-1417).
As cinco builds r19 foram preservadas antes de recompilar.

Fins parou porque três controles ainda esperavam recusa por textura em
BR 02454/02457/02458, agora suportadas. O teste corrigido exige aceitação
e mapas iguais; passou nativamente e recusou uma cópia BR 02454 com
DIRECT sabotado, saída 1. Não se alterou o conversor nessa correção.

| Censo nativo r19 | Aceitas | Recusadas | Delta contra r18 |
|---|---:|---:|---|
| Latino | 3.348 | 18 | nenhuma mudança |
| BR BETA2 | 3.320 | 46 | oito resolvidas, nenhuma recusa nova |

Denominador de 3.366 entradas com conversor por ISO. Foram reconferidos
68.630/68.631 arquivos extraídos contra as origens. Restam **64 recusas**:
33 campos ausentes demonstrados em uso dirigido e **31 sem causa provada**.
O censo atualizado está em [recusas](dublagens-recusas.tsv).
Nenhuma nova recusa foi atribuída a corrupção sem provar seu leitor.

A r20 repetirá os critérios no commit final em **40 etapas**, incluindo
caudas de boca/textura, fins corrigido, 238 saídas previstas (110 Latino,
128 BR), censo, instaladores, cinco roteiros e save_mc.sh. Usa ~/vez.sh
diretamente, aceitando suas quatro vagas. Não lhe atribuir resultados
antes de julgar tabela, logs e arquivos. A r19 incompleta não aprova os
critérios posteriores a fins. Continuam pendentes as conversões integrais
positivas e Latino real única/partes, o alcance automático dos 33 campos
ausentes e os bloqueios r4/r6. Nenhum texto inglês mudou. Sem XDK ou console.


## Dublagens: r20 julgada e sentinelas das malhas BR (6/11/2026)

A r20 terminou às 21:42:59 -03:00, commit 142dca58, resultado 0,
árvore limpa e **40 etapas aprovadas**. O julgamento conferiu ordem,
códigos, carimbos e arquivos; uma cópia da tabela com slots alterado
para saída 1 foi recusada. As cinco builds foram preservadas em r20/builds.
As **66 imagens** dos cinco roteiros foram novamente comparadas por cmp.

| Prova oficial r20 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 sem depuração por objcopy/cmp, só diagnóstico permitido diferente; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659; cópia adulterada recusada |
| Conversores nativo/PPC | 238 saídas iguais por byte, 110 Latino e 128 BR, reconferidas no julgamento |
| Boca/texturas | 22 cadeias e 20 recursos x86/PPC iguais, com guardas, mutantes e fins corrigido |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save; 9/9 imagens por ISO |
| Opções nas duas | 63 linhas, memória/som/mixer/save; 11/11 imagens por ISO |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save; 26/26 imagens |
| Censo final | Latino 3.348/18; BR 3.320/46, aceitas/recusadas de 3.366 por ISO |
| Instaladores | PC recusa Latino 01514 e BR 01490; PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

As **64 recusas** da r20 e os bloqueios r4/r6 impedem o aceite integral.
Os roteiros convertem só os recursos lidos, sem instalar as ISOs inteiras.

Nesta retomada, BR 01765/01769/02415/02419 passaram nativamente após
seguir a posição do sentinela por palavra nas malhas. São **22 sentinelas**
na segunda ou terceira palavra do quadword final, com NOP/MSCNT antes
e zeros depois. Ret/QWC, next, tamanhos e dados permanecem originais.
Boca e cenário mantêm a regra anterior. Ver o
[formato](../../formatos/personagem.md#4211-sentinela-na-segunda-ou-terceira-palavra-6112026-r21).

A prova nativa compara seis arquivos inteiros, mapas bytes/bits, recursos
anteriores contra r20 normalizada e rebase real das malhas com guarda.
Comparadores recusam palavras adulteradas; retirar o sentinela faz o
leitor real atingir a guarda. O verificador inteiro falhou numa cópia
BR 01765 sem sentinela. Fins passou exigindo aceitação dos quatro modelos.
PPC dessa mudança ainda pendente. A sonda não executa GPU ou luta.

O censo nativo r21 reconferiu as extrações contra as duas ISOs:
**Latino 3.348/18; BR 3.324/42**, quatro recusas resolvidas e nenhuma
nova. Restam **60 recusas**: 33 campos ausentes demonstrados em uso
dirigido e **27 sem causa provada**. Não classificar as demais como
corrupção pela recusa do conversor.

A r21 preparada repetirá os critérios no commit final, em **41 etapas**,
com a nova família, **242 saídas previstas** (110 Latino e 132 BR),
USA integral, censo, instaladores, cinco roteiros e save_mc.sh. Antes da
rodada grande exige 40 GiB livres no C:. Havia 33 GiB na retomada; a
remoção de 8,0 GiB de partes intermediárias das r16/r18 já julgadas não
reduziu imediatamente a ocupação do arquivo virtual no Windows. O
serviço faz primeiro a prova PPC pequena e aguarda o espaço sem ocupar
vaga do emulador. Estado efetivo e instruções no relatório externo.

Continuam pendentes as conversões integrais positivas, Latino real
única/partes, alcance automático dos campos ausentes e bloqueios r4/r6.
Nenhum texto inglês mudou. Sem XDK, console ou FTP.


## Dublagens: r21 julgada e dez recusas resolvidas nativamente (7/11/2026)

A r21 terminou em 7/11 às 01:30:12 -03:00, commit 6bedee89, resultado 0,
**41 etapas aprovadas**, árvore limpa. O julgamento conferiu códigos,
ordem, cinco carimbos e todos os arquivos; recusou uma tabela com slots
alterado para saída 1. As cinco builds ficaram em r21/builds. Os 66 pares
de imagens foram novamente comparados por cmp.

| Prova oficial r21 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 por objcopy --strip-debug/cmp, só diagnóstico permitido diferente; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659; cópia adulterada recusada |
| Conversores nativo/PPC | 242 saídas iguais por byte, 110 Latino e 132 BR, reconferidas no julgamento |
| Novas malhas BR | seis pares reais, 22 sentinelas por palavra, guardas e mutantes conformes |
| Boca/texturas | 22 cadeias e 20 recursos x86/PPC iguais, com guardas e negativos |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save; 9/9 imagens por ISO |
| Opções nas duas | 63 linhas, memória/som/mixer/save; 11/11 imagens por ISO |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save; 26/26 imagens |
| Censo oficial | Latino 3.348/18; BR 3.324/42, de 3.366 por ISO |
| Instaladores | PC recusa Latino 01514 e BR 01490; PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

A r21 ainda deixa 60 recusas e os bloqueios r4/r6. Os roteiros convertem
só os arquivos lidos e não instalam uma ISO inteira.

Nesta retomada, os leitores das câmeras demonstraram limites antigos
sem falta dos campos consumidos. A correção preserva todos os índices,
contagens e bytes; muda apenas os limites locais da conversão. A palavra
12 de BR 02632 não é consumida. As três câmeras são escolhidas pelos dois
gerenciadores reais, com fim na próxima ativa ou nos bytes físicos.
Conservar o limite original quando ele já contém os campos evita mudar
a receita antiga de BR 02242. Só a forma com recursos 9..11 desativados
recebe essa regra. Ver [formato](../../formatos/personagem.md#7121-limites-antigos-e-câmeras-presentes-no-fim-físico-7112026-r22).

Prova nativa nova: onze arquivos, doze câmeras, mapas bytes/bits e
comparação integral com recursos anteriores da r21 normalizada privada.
Pacotes inclui BR 02632: dez arquivos, oito recusas antigas e câmera
real adicional. As provas ampliadas falharam antes da correção e depois
passaram; cada verificador inteiro também recusou uma cópia de entrada
sabotada. Retirar a última palavra lida causou SIGSEGV no avaliador real,
confirmado por gdb em DemoCam_EvalAnim. A regressão nativa de pacotes,
índices, conjuntos, câmeras e fins passou com os tipos de port_compat.h.
Os controles Latino 02222 e BR 02032 agora exigem aceitação; os negativos
sabem distinguir limite desativado de início ativo fora da origem.

| Censo nativo r22 | Aceitas | Recusadas | Delta contra r21 |
|---|---:|---:|---|
| Latino | 3.349 | 17 | 02222 resolvida; nenhuma recusa nova |
| BR BETA2 | 3.333 | 33 | 02002/02022/02032/02152/02182/02212/02412/02632/02682 resolvidas; nenhuma recusa nova |

As extrações foram novamente conferidas contra as origens. Restam
**50 recusas**, 33 campos ausentes em uso dirigido e **17 sem causa
provada**, no [censo individual](dublagens-recusas.tsv). Não atribuir as
outras recusas a corrupção, nem dispensar a segunda língua.

A r22 preparada repetirá a prova PPC nova antes da rodada integral,
que terá **42 etapas e 252 saídas** (111 Latino e 141 BR), cinco builds,
USA integral, censo, instaladores, quatro cruas, cinco roteiros e save.
Não lhe atribuir resultados antes do julgamento. Foram removidos 29,226
GiB de saídas pesadas da antiga final-r1, preservando registros e fontes;
C: com 63 GiB livres antes/depois. R4/r6, referências e última rodada
preservadas. Continuam pendentes as conversões integrais positivas,
Latino real única/partes, alcance automático dos campos ausentes e
bloqueios r4/r6. Nenhum texto inglês mudou. Sem XDK, console ou FTP.


## Dublagens: r22 interrompida e sondas PPC conformes (7/11/2026)

A r22, commit c19ea083, terminou em 7/11 às 01:47:15 -03:00 com
resultado 1 na primeira prova PPC preliminar. Não começou a rodada
integral: não há tabela, cinco builds novas, censo final ou roteiros
r22. A última rodada integral aprovada continua sendo a r21.

O teste de pacotes compilava a avaliação x86 com precisão intermediária
x87. Das 905 linhas de BR 02632, 69 diferiam da PPC. Com somente as
opções `-msse2 -mfpmath=sse` adicionadas, as 905 linhas ficam idênticas.
O teste conserva comparação exata e `-ffp-contract=off`, como as outras
sondas de câmeras. Nenhum byte convertido ou código do jogo mudou.
O aprendizado está no guia, no mesmo commit da correção.

| Prova específica r23, antes da rodada integral | Resultado |
|---|---|
| Pacotes x86/PPC | dez arquivos, tabelas/caudas/gerenciadores; BR 02632 com seleção e avaliação idênticas e chave adulterada detectada |
| Limites de câmeras x86/PPC | onze arquivos, doze câmeras, arquivo inteiro/mapas/seleção/avaliação; guardas acusam valor ausente nas duas arquiteturas |
| Verificadores inteiros | cópias BR 02632 com palavra 12 zerada e BR 02002 com início ativo fora dos bytes presentes recusadas, retorno 1 |

As dez recusas resolvidas pela mudança anterior agora têm suas provas
específicas PPC aprovadas. O censo não foi refeito nesta correção de
compilação do teste: continua o nativo r22, Latino **3.349/17** e BR
**3.333/33**, aceitas/recusadas. Restam **50 recusas**, com 33 campos
ausentes em uso dirigido e 17 sem causa provada. Os bloqueios r4/r6 e
o alcance automático dos campos ausentes permanecem abertos.

A r23 repetirá os critérios no commit final em **42 etapas**, cinco
builds, 252 saídas nativo/PPC, USA integral, censo, instaladores, quatro
cruas, cinco roteiros e save_mc.sh. A rodada leva mais de 20 minutos e
será armada como serviço com marcador. Não há conversão integral positiva
das dublagens nem prova da Latino real única/partes pelo iso360.c.
O C: tem 63 GiB livres; nenhuma saída foi apagada nesta retomada.
Nenhum texto inglês mudou. Sem XDK, console ou FTP.


## Dublagens: r23 julgada e duas origens de câmera recusadas (7/11/2026)

A r23, commit 651b8ee5, terminou às 04:17:37 -03:00, resultado 0,
**42 etapas aprovadas**, cinco builds preservadas e árvore limpa.
O julgador conferiu ordem, códigos, carimbos e arquivos e recusou a
tabela com slots adulterado. Os 66 pares de imagens foram novamente
comparados por cmp. Esta é a última rodada integral julgada.

| Prova oficial r23 | Resultado |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos x86 | 399 por objcopy --strip-debug/cmp; só diagnóstico permitido diferente; .text igual, SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659; cópia adulterada recusada |
| Conversores nativo/PPC | 252 saídas iguais por byte, 111 Latino e 141 BR, reconferidas no julgamento |
| Câmeras e demais famílias | onze seleções e doze avaliações reais nos limites físicos; BR 02632 e todas as famílias anteriores conformes, guardas e mutantes recusados |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save; 9/9 imagens por ISO |
| Opções nas duas | 63 linhas, memória/som/mixer/save; 11/11 imagens por ISO |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save; 26/26 imagens |
| Censo oficial | Latino 3.349/17; BR 3.333/33, aceitas/recusadas de 3.366 por ISO |
| Instaladores | PC recusa Latino 01514 e BR 01490; PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

As 50 recusas impedem conversão integral positiva. Os roteiros aprovados
convertem os recursos lidos, sem instalar as ISOs inteiras. Não comprovam
Latino real em arquivo único/partes pelo iso360.c.

Nesta retomada, a prova nova teste_dublagens_cameras_cruas.py usa os dois
gerenciadores reais e DemoCam_SetAnim/EvalAnim sobre a origem x86 intacta.
A visão PPC troca só os campos presentes consumidos. Não passa pelo
conversor, não completa bytes e conserva os mesmos índices e tamanhos.

| Origem recusada | Seleção e falha dirigida, x86 crua/visão PPC |
|---|---|
| Latino 02642, câmera 3 | soma de 32 bits volta a 0xC6DC0, dentro do arquivo; needsFixup=0 e defaults=NULL; SIGSEGV em DemoCam_EvalAnim ao copiar a pose padrão |
| BR 02192, câmera 2 | início 0x99BC0, igual ao tamanho do arquivo; leitura de needsFixup em +4 atinge a guarda em DemoCam_FixupAnim |
| BR 02192, câmera 3 | início 0x9EB00, depois do arquivo; a mesma leitura em +4 atinge a guarda |

Dois controles, USA 01482 e câmera 2 da própria Latino 02642, avaliam
poses iguais nas duas arquiteturas, pelos dois gerenciadores. Os
endereços de falha são iguais; o gdb x86 confirma a expressão real.
Registros com sinal, função, expressão ou seleção adulterados são
recusados. O verificador inteiro foi visto falhando numa cópia USA com
defaults nulo e needsFixup zero. O novo teste passou com --ppc pela vez.
Não foi demonstrado o alcance automático dessas técnicas em luta.

Restam **50 recusas**, agora **35 entradas com falha dirigida provada**
(33 de lábios e duas de câmera), e **15 sem causa definitivamente provada**.
Nenhuma recusa ou byte convertido mudou. O próximo passo das outras 15
continua sendo seguir seus consumidores reais. As duas 02132 ainda têm
o caso do grupo 18 além do conjunto; a cauda da costura 01996/02000 não
pode ser declarada toda opaca porque Draw lê TEX0 antes dos laços.
Os bloqueios r4/r6 permanecem sem nova hipótese de execução.

A r24 repetirá os critérios no commit final em **43 etapas**, incluindo
esse diagnóstico dirigido, cinco builds, 252 saídas, USA integral,
censo, instaladores, quatro cruas, cinco roteiros e save_mc.sh. A regra
da espera longa exige serviço e marcador; não lhe atribuir resultados
antes do julgamento. Foram removidos 4,113 GiB lógicos de saídas pesadas
r20/r21 já superadas, com logs, tabelas, mapas, carimbos e conversores de
referência preservados. A r23 e suas cinco builds, r4/r6 e referências
aprovadas continuam guardadas. C: com 63 GiB livres antes/depois.
Nenhum texto inglês mudou. Sem XDK, console ou FTP.


## Dublagens: r24 julgada e costuras vazias da Latino (7/11/2026)

A r24, commit 7250c195, terminou às 07:31:08 -03:00: serviço success,
ExecMainStatus=0, resultado=0, **43 etapas aprovadas**. Cinco builds
preservadas antes de recompilar; cinco carimbos limpos conferidos.
O julgador aprovou ordem, códigos, arquivos, dez pares de câmeras cruas
e três falhas dirigidas; recusou a tabela com slots adulterado para
saída 1. Os **66 pares de imagens** foram novamente comparados por cmp.

| Prova oficial r24 | Resultado e limite |
|---|---|
| USA integral | manifesto e ISO lógica iguais por cmp à receita histórica; iso360.c: 68.611 iguais, zero diferentes/faltando |
| Objetos e .text x86 | 399 por objcopy --strip-debug/cmp; só diagnóstico permitido diferente; SHA1 94fe2737c0b9f6663ca659685be77a7cd1d36659; cópia adulterada recusada |
| Conversores nativo/PPC | 252 saídas iguais por byte: 111 Latino e 141 BR |
| Câmeras cruas | dez pares reais x86/visão PPC, controles e três falhas dirigidas nos endereços esperados; alcance automático não provado |
| Outras famílias | câmeras, emissores, malhas, boca, texturas, lábios, mapas e negativos conformes |
| Duelo nas duas | 39 linhas, 122 quadros, memória/retratos, som/mixer/save; 9/9 imagens por ISO |
| Opções nas duas | 63 linhas, memória/som/mixer/save; 11/11 imagens por ISO |
| Disc Fusion BR | 71 linhas, oito telas de memória, som/mixer/save; 26/26 imagens |
| Censo | Latino 3.349/17; BR 3.333/33, aceitas/recusadas de 3.366 por ISO |
| Instaladores | PC recusa Latino 01514 e BR 01490; PPC recusa Latino por FATX e BR em 01490; quatro destinos vazios |
| Cruas e save | quatro roteiros x86 com fim/saída normal; save_mc.sh com 35 casos por arquitetura |

A aprovação das etapas não é aceite integral das dublagens: permanecem
as recusas e os bloqueios r4/r6. Os roteiros convertem os arquivos lidos;
não produzem ISOs completas nem a prova Latino única/partes pelo leitor.

A investigação seguinte resolveu a recusa dos modelos Latino **01996 e
02000**. A costura em 0x4A4B0 tem seus quatro campos zero. ObjSeam_Draw
continua lendo os dois TEX0, em modelo+0x10 e +0x18, antes dos laços.
Esses bytes pertencem ao cabeçalho convertido por u32, incluindo campos
float. Portanto não podem ser trocados novamente como u64. Sob
PORT_BIG_ENDIAN, o leitor recompõe os dois valores pelas palavras baixa
e alta, somente nessa forma de costura. As linhas originais ficam no
#else. Nenhum campo é reparado e o DMA vazio continua sendo emitido.

O conversor mantém os quatro zeros como u32 e preserva os bytes livres
da cauda apenas nessa forma. Costura não vazia, deslocamentos diferentes,
lacunas anteriores e limites físicos continuam sob as regras anteriores.

O novo teste teste_dublagens_costuras_vazias.py usa ObjSeam_Draw real:
dois controles USA com triângulos e os dois modelos Latino intactos.
Compara o arquivo inteiro com a receita anterior sobre uma cópia privada
com seamOfs zero, conferindo separadamente a palavra restaurada, os mapas,
a cauda e o DMA. O destino registra as palavras, sem GPU ou luta.
Os quatro DMAs x86/PPC são iguais; nos dois vazios o DMA de 128 bytes
também bate com o esperado calculado dos u64 crus. Retirar toda a cauda
após o cabeçalho da costura mantém o mesmo DMA.

O verificador falhou antes da correção. A versão final passou com --ppc
pela vez; uma cópia Latino com triCount adulterado fez o verificador
inteiro retornar 1. O leitor PPC anterior, sem recompor as palavras,
foi recusado pelo comparador de DMA. Cópias com TEX0, seamOfs e cauda
alterados também foram recusadas. Com triOfs apontando 16 bytes antes
do fim, a guarda acusa TEX0 ausente mesmo com zero triângulos, nas duas
arquiteturas; gdb confirma a leitura rawBase em ObjSeam_Draw na x86.
Nenhuma dessas sondas prova o alcance automático numa luta.

| Censo nativo preliminar r25 | Aceitas | Recusadas | Mudança desde r24 |
|---|---:|---:|---|
| Latino | 3.351 | 15 | 01996 e 02000 resolvidas; nenhuma recusa nova |
| BR BETA2 | 3.333 | 33 | sem mudança |

Restam **48 recusas**, 35 entradas com falha dirigida demonstrada e
**13 sem causa definitiva**, além do alcance automático e dos bloqueios
r4/r6. A r25 repetirá os critérios no commit final, em **44 etapas** e
**254 saídas nativo/PPC**, com o novo teste, USA integral, instaladores,
cinco roteiros, quatro cruas e save_mc.sh. Resultado pendente até julgar.
Nenhum texto inglês mudou. Sem XDK, console ou FTP.

O C: tinha 57 GiB livres na limpeza. Removidos 1,728 GiB lógicos de
saídas pesadas próprias r23 já superadas, incluindo suas builds; logs,
tabelas, mapas, carimbos e conversores ficaram. A última integral r24,
suas cinco builds, r4/r6 e referências aprovadas permanecem. Lista por
arquivo em ~/convmods/dublagens-r25/limpeza-lista.tsv. O C: continuou
com 57 GiB; a remoção permite reuso de blocos ext4, sem prometer redução
do arquivo virtual do WSL.
