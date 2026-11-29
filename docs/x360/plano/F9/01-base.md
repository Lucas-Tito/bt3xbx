# F9, etapa 1: a base upstream v0.1.37

Escopo: merge deliberado da v0.1.37 sobre a 1.0.2 do 360, com a licença
AGPL-3.0 e LICENSE-MIT preservado. Nenhuma integração do Tag Team nativo nem do
BT4decomp ocorre nesta etapa. A decisão 40 define a frente completa.

A referência anterior ao merge é f9102467, com 19 roteiros completos aprovados,
`SEMMAPA=1 IMG=1 SOM=1 GUARDA_SOM=1`, saves aprovados e .text x86 com SHA1
`94fe2737c0b9f6663ca659685be77a7cd1d36659`. As duas correções anteriores a esse
merge só alteram teste e documentação. Os objetos sem depuração coincidiram
fora de x360_passos.o e x360_rastreio.o, com a .text preservada.

A validação posterior foi aprovada no WSL em 05/11/2026, com as diferenças
explicadas pelos commits upstream. A alteração da .text por código upstream é
esperada neste merge deliberado. O relatório externo da tarefa registra os
objetos, imagens, telas, som e saves antes e depois. XDK e console continuam
pendentes para a revisão do Lucas, conforme o escopo desta tarefa.

As listas de c89.py e headless.py compartilham fontes.py. As telas de PC
port_language.c, port_screen.c e port_tbo.c, os serviços de acessibilidade,
painéis, impressão dos dados para rede, verificação de PC e diálogo de saída de
PC ficam fora dessas builds. sem_pc.c fornece as entradas neutras e mantém as
fontes, traduções e métricas do disco. A entrada TBO não é publicada nem pintada
no menu do 360; a referência x86 usa a mesma escolha para esse arquivo.
Nenhum instalador, janela, serviço online ou voz de rede entra no build do 360.

No XDK, conferir cl, avisos novos, ligação sem novos stubs alcançáveis, shaders,
chamadores_bl.py, default.dat/default.swap e tamanho do default.xex. No console,
validar primeiro boot e save existente, depois opções e save nos dois sentidos,
os menus e os 19 roteiros, áudio e filme, combate simples e tela dividida de
dois jogadores, saída pela Guide e sessão longa. Não houve acesso ao console
nem uso do XDK nesta tarefa do WSL.

A rodada de 14f9c20e terminou em 05/11 com as oito builds, saves e comparações
de luta aprovados. O julgamento preservado revelou chaves de inventário por
linha obsoletas nos 19 casos, a classificação do visualizador como carga e a
comparação por palavras dos pixels RGB24 novos de ScrXfade. As três correções
ficam nos testes do 360. Os 19 inventários, repetições de telas e imagens entre
x86/PPC foram rejulgados sem emulador; a Referência foi executada novamente
para recuperar suas âncoras, com builds do commit corrigido. As divergências
antes/depois de carga e Disc Fusion têm origem nominal nos commits 6a3d188f e
094a365b.

O serviço final de 14cc68f2 terminou com retorno 0 e `== tudo certo` na
Referência, com `SEMMAPA=1 IMG=1 SOM=1 GUARDA_SOM=1`, sem REUSA nem
DESENVOLVIMENTO. As nove imagens x86/PPC são idênticas; telas, arquivos,
inventário, memória, som, mixer e save passaram. Contra a base f9102467,
telas, som e PCM são iguais; cinco imagens são idênticas e quatro do modelo
mudam pela projeção larga de c5019a96. A inspeção das quatro confirma modelo
e cenário mais estreitos, com os menus antes e depois preservados. Não houve
atualização automática das referências.

Nas oito variantes, os objetos sem depuração são iguais aos de 14f9c20e fora
de x360_roteiro.o (classificação da tela 600) e x360_passos.o (carimbo), ambos
de teste; listas de objetos e stubs são iguais. Isso permite aproveitar os
outros 18 ciclos e os saves já aprovados, com os verificadores corrigidos,
sem repetir o emulador. C89 e sintaxe passaram nos 318 fontes finais. A .text
x86 de 14cc68f2, última alteração de código desta etapa, tem SHA1
`f90ca567a67e2f559e327b8160ae15d97f51134a`. O fechamento posterior só altera
documentação; o relatório registra separadamente o commit testado e o de
entrega. As provas de BT3 não aprovam BT4 nem a integração Tag Team.
