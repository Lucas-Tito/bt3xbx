# F9, etapa 1: a base upstream v0.1.37

Escopo: merge deliberado da v0.1.37 sobre a 1.0.2 do 360, com a licença
AGPL-3.0 e LICENSE-MIT preservado. Nenhuma integração do Tag Team nativo nem do
BT4decomp ocorre nesta etapa. A decisão 40 define a frente completa.

A referência anterior ao merge é f9102467, com 19 roteiros completos aprovados,
`SEMMAPA=1 IMG=1 SOM=1 GUARDA_SOM=1`, saves aprovados e .text x86 com SHA1
`94fe2737c0b9f6663ca659685be77a7cd1d36659`. As duas correções anteriores a esse
merge só alteram teste e documentação. Os objetos sem depuração coincidiram
fora de x360_passos.o e x360_rastreio.o, com a .text preservada.

A validação posterior precisa repetir esses critérios com as builds do commit
final e explicar cada diferença pelo commit upstream. A alteração da .text por
código upstream é esperada neste merge deliberado; não se aprova mudança de
comportamento sem explicação. O relatório externo da tarefa registra os
objetos, imagens, telas, som e saves antes e depois. Enquanto essa rodada não
passar, esta etapa continua em validação.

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
x86/PPC foram rejulgados sem emulador; a Referência precisa de nova execução
para recuperar suas âncoras, com builds do commit corrigido. As divergências
antes/depois de carga e Disc Fusion têm origem nominal nos commits 6a3d188f e
094a365b. A etapa continua em validação até julgar a execução da Referência e a
igualdade dos objetos fora dos testes entre as builds novas e as de 14f9c20e.
