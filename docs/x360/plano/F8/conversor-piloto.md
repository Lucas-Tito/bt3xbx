# Piloto da conversão na carga

Base: conversor-dublagens 67c5276b; pesquisa 05 integrada por 0c8ba2ad.
Rodada oficial e limites de aceite: ~/entrega-conversor-piloto.md.
Não constitui aprovação integral das dublagens nem das famílias seguintes.

## Contrato semântico v1

A USA integral sai pelo corpo legado de IsoConv_Executar antes de construir estado híbrido.
Desde a etapa 2a do conversor global, só o tamanho escolhe esse corpo, sem pré-conferência: ele se
autentica pelos marcos e pelo hash final, como na 1.2.0, e grava o selo da build, como na 1.2.0
(hash das fontes e do conv_tool; decisão do mantenedor na revisão da 2a). Uma origem do tamanho da USA que
não confere recomeça pelo híbrido.
Receita v4, bytes de saída e índice físico de partes permanecem iguais. Executável BT3 e
índices são autenticados antes do aviso experimental. Executável desconhecido continua recusado.
O conversor C e convert_iso.py escolhem o caminho automaticamente.

Somente a instalação híbrida acrescenta manifesto e rodapé fora do volume ISO9660,
depois dos bytes da ISO fornecida. Nenhum índice nem posição lógica se move. O total
é arredondado a 2048 bytes, com padding zero. bt3-x360.idx conserva seu contrato físico.

Cabeçalho de 160 bytes: magia, esquema, largura do registro, quantidade, perfil BT3 USA,
tamanho original, SHA256 original, SHA256 do payload armazenado e SHA256 do catálogo.
Registro de 112 bytes: partição/índice u32, posição u64, tamanho u32, estado u32,
tipo ASCII de 24 bytes, SHA256 armazenado e SHA256 original. Inclui entradas vazias
e arquivos opacos. Inteiros serializados LE. Rodapé de 512 bytes vincula tamanho
total, tamanho original, extensão e SHA256 do manifesto inteiro. Reservas devem ser zero.

Estados (contrato v2, conversor global etapa 2a): LEGADO_BE=1 quando o tamanho e o SHA256 são os
de uma entrada do catálogo na mesma posição, ou em outra posição do mesmo formato (Conv_FormatoDe),
convertida pela receita daquela entrada (a de menor id entre as iguais); CRU_LE=2 para os demais
arquivos com contrato numérico, inclusive o hash de outra posição de outro formato; OPACO=3 para os
sem formato. A regra mora em catalogo.c (Cat_Decidir) e vale igual no instalador e no Hb_Abrir; o
manifesto v1, que decidia pela posição, não abre mais. O leitor rejeita
estados, tipos, perfil, versão, hashes e índices incoerentes. Confere o payload inteiro
antes de oferecer arquivos e compara cada registro com o inventário físico autenticado.
Partes misturadas falham no boot. Arquivos tipados têm outra conferência de hash ao abrir.
A instalação mantém temporários, sincronização, releitura integral e publicação sem substituir.

O aviso aprovado está em hibrido.h e iso_avisos.h. O programa C o imprime na identificação;
a tela usa a caixa das outras mensagens, antes de voltar ao jogo. USA exata e executável
desconhecido não mostram esse aviso.

## Carga e BPE

IsoArq propaga o registro até Iso_Ler, que transfere o estado ao buffer efetivo do jogo.
A ponte sem janela usa os mesmos registros sobre a extração conferida, antes do inverter.
Não há mapa de posições; cargas tipadas parciais são recusadas no piloto.

O índice externo do menu é materializado na carga pelo primeiro início físico,
sem exceção por dublagem. O fluxo BPE permanece intacto. Antes de Port_UnpackBefore
e Bpe_Decode consumirem seus campos, o cabeçalho é validado e materializado uma vez,
com ponteiro mais geração. Isso também atende chamadores que leem pack[0] depois de
Sprite_Unpack. Conv_BpeAbrir expande com limites e publica outro buffer CRU_LE.
O gancho tipado materializa a saída antes da primeira relocação. O legado conserva
cabeçalho e conteúdo já convertidos. A guarda de gancho permanece ativa.

Descritores guardam intervalo, geração, estado, materialização e relocação. Recarga
substitui a geração; Heap_Free e Heap_FreeBlock invalidam o intervalo, inclusive no
caminho de buffers grandes. Uma ligação repetida não chama novamente o conversor.

## Família e limites

Família escolhida: file[0] dos lutadores, pela receita tipada compartilhada, uma vez
na carga. Os objetos extras 03355..03398 têm superfície menor, mas são idênticos à
USA nas duas dublagens e não provariam CRU_LE. A sonda usa o 01473 modificado das duas,
BObjFile_GetEntry, BtlObjMdl_BindFiles, MdlTex_RebaseChain e Res_RelocateOffsets reais.
Liga duas vezes, recarrega no mesmo endereço e liga de novo, com guarda física no fim
e geração antiga recusada antes da ligação. O alocador da linha alfa é substituído
por valores fixos. Não executa GPU nem aprova uma luta.

Comuns residentes, HUD, som e rostos alcançados pelo boot conservam os formatos
tipados compartilhados na carga. Não há novo suporte às variantes já recusadas desses
formatos. As demais famílias cruas param antes do consumidor. Não se restaura USA,
não há exceção nova por ISO e não se converte em atualização ou desenho de combate.

## Provas e medição

BT3_HIBRIDO_MEDIR=1 é optativo, desligado por padrão. hibrido_carga registra bytes
numéricos materializados, recursos e duração por índice, cabeçalho, recurso e BPE.
A expansão BPE tem volume próprio, sem somar seus bytes ao total numérico da região.
hibrido_regiao registra Load_RunBlocking/Load_RunFileQueue. Tempos internos não se
somam ao externo. No Xenon, hibrido_relogio informa a frequência do relógio.
O tempo do emulador não representa o Xenon. Não há contagem por campo a cada quadro.

Ambientes: port/x360/ambientes/conversor-piloto/LEIA-ME.md. Sem console nem XDK nesta tarefa.
A pouca CPU no Xenon depende da medição posterior.

roteiros.sh recebe SEMMAPA=1, HIBRIDO=manifesto.bin, DADOS_HIBRIDO=pasta conferida.
DADOS continua LE para x86/rastreio/marcas; só a PPC recebe o manifesto. Roteiros,
memória e imagens usam os julgadores oficiais, sem relaxamento. Executar por ~/vez.sh,
sem limite fixado de vagas nem guarda contra outro emulador.

teste_hibrido_contrato.py sabota hash, estado válido/inválido, tipo, perfil, catálogo,
partes, cabeçalho e geração, e recusa um mutante sem guarda BPE. teste_hibrido_carga.py
compara consumidores x86/PPC, ligações repetidas e recarga. hibrido_piloto.py audita
arquivos e lacunas contra a origem e a receita, com extração privada fora do git.

## BT4

Referência ao chegar: troca/bt4-tagteam e0cc340c3247b79eceb63185398c0f984447d12b.
Ela fornece extract_bt4.py e o caminho nativo PC, não uma receita de ISO BT4 para o
360 nesta base. Foi pedida a indicação de outro artefato, caso a tarefa se referisse
a ele. A opção conservadora é conferir a importação nativa dessa referência e manter
BT4 fora do manifesto BT3. Não se declara suporte BT4 no leitor BT3 do console.
Esse limite precisa constar do aceite.

A primeira rodada oficial parou na referência legada dos contêineres BPE,
com 11/11 imagens iguais. A referência de memória híbrida agora é gerada pela
sequência independente x86r de cargas e BPE até o vblank de cada ponto. Exige
índice e cabeçalhos consumidos nativos, fluxo original exato e cabeçalhos futuros
crus. Recarga invalida o conjunto anterior. As referências dos conteúdos expandidos
e dos arquivos LEGADO_BE não mudam; o memdiff conserva seus critérios. Os controles
negativos estão em teste_hibrido_memoria.py. A nova rodada recompila o commit final.

A r2 aprovou a Latino e parou na referência dos ícones de `comum4` LEGADO_BE
da BR BETA2: o instalador aplicou corretamente a arte do 360, mas as marcas
esperavam os pixels PS2. O preparador agora reproduz a receita independente
com `--icones360` e exige o hash armazenado no manifesto. CRU_LE conserva
a arte original. O produto não mudou. Os dumps BR do fim e de Opções passaram
no rejulgamento; a r3 recompila o commit final e repete as redes oficiais.

A r4 aprovou as duas dublagens, com memória e 11/11 imagens iguais em cada
uma. No Duelo USA, memória, rastro, 122 hashes de combate e 9/9 imagens
coincidiram, mas o inventário tinha a linha antiga de Load_InitScreen e
terminou com KeyError. CONTEUDO e ESSENCIAL agora usam a linha atual; uma
conferência prévia recusa tabelas desatualizadas. Os negativos incluem a
linha antiga e a folha sem conversão. A rodada seguinte recompila o commit
final e repete as redes, o save e a sabotagem de pixels antes da entrega.
