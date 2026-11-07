# ISOs modificadas: o que testamos e o que funcionou

[Conversão no console](03-conversao-console.md) | [Pendências](pendencias.md)

Registro para as notas da release: cada ISO modificada que passar pelo conversor entra aqui com onde foi testada e o
resultado. Nenhum byte do jogo vem para o repositório: só nomes, hashes e o resultado de cada teste.

O conversor aceita mods que **só mudam dados** e mantêm o executável do BT3 USA (`SLUS_216.78` e `BIN/DBZP.BIN`
iguais aos da SLUS-21678). Mods que **mudam o executável** precisam do código portado e ficam em outra frente (o BT4).
Patches `.pnach` do PCSX2 alteram o código MIPS original e não funcionam em port por decompilação.

## Fila de teste (escolhida em 04/11/2026)

O Lucas vai procurar as ISOs; a ordem é a de prioridade. Fonte do levantamento: busca na web de 04/11 (fóruns como o
Kanzenshuu, o guia de modding em vivethemodder.github.io e o LaunchBox).

| # | Mod | O que muda (pelo levantamento) | Executável | Por que testar |
|---|---|---|---|---|
| 1 | Sparking! Reborn (testada a Sparking! HYPER, ver resultados) | balanceamento competitivo de personagens e golpes | a conferir | o mais ativo; balanceamento costuma ser só dados |
| 2 | Versão Latino (Chuchoman / Kinnikuchu Projects) | dublagem e texto em espanhol latino | a conferir | o mesmo tipo de mudança que uma dublagem PT-BR |
| 3 | PT-BR montada direito, ou a Versão Brasileira (2017) | texto e dublagem PT-BR | a conferir | substitui a PT-BR defeituosa de 04/11 |
| 4 | ISO Canon ou ISO Transformation (Canon descartada pelo Lucas em 04/11) | personagens, mapas e história novos; transformações novas | a conferir | testa personagens novos nas vagas existentes |

## Resultados

| Data | ISO | Executável | Onde testamos | Resultado |
|---|---|---|---|---|
| 04/11/2026 | Dragon Ball Z: Budokai Tenkaichi 3 (Dub&Leg PT-BR), 3.730.440.192 bytes | igual ao USA | WSL: conversor no PC e no caminho do console (qemu); jogo na x86 e na PPC sem conversão | **recusada**. Vozes (16.095 entradas do AFS2) e 50 das 61 entradas com conversor convertem; 3 só tinham zeros a mais no fim e passaram. As outras 8 entradas do AFS1 (o menu de Opções e 7 modelos extras de golpes) são o mesmo pacote de menu do Duelo copiado 8 vezes: defeito da ISO. A própria x86, sem conversão, cai ao abrir Opções. Não insistir nela (decisão do Lucas). |
| 04/11/2026 | "Dragon Ball Z - Budokai Tenkaichi 3 versao brasileira (USA) (EnJa).zip", ISO de 3.020.816.384 bytes | igual ao USA | WSL: comparação byte a byte com a SLUS-21678 | **não é mod**: a ISO dentro do arquivo é idêntica byte a byte à USA original (o nome do arquivo engana). Continua faltando uma Versão Brasileira de verdade. |
| 04/11/2026 | DragonBall Z Sparking! HYPER [October Patch] [NTSC], 2.658.074.624 bytes, volume DBZS-HYPER | **outro**: `SLUS_216.78` com 4 bytes a mais e `DBZP.BIN` diferente, do mesmo tamanho | WSL: inventário dos três AFS | **muda o código**: fora do conversor de mods, como o BT4. AFS1 com 2.297 de 3.399 entradas diferentes; AFS2 com 8.627 de 65.201. |
| 07/11/2026 | DBZ Budokai Tenkaichi 3 Latino [Pack Dioses] [NTSC] (Chuchoman), 4.382.982.144 bytes, volume DBZBT3VL_SIN_MODS | igual ao USA | WSL: censo, PC/adaptador PPC, x86 crua/PPC r21; câmeras/censo nativos r22; sondas PPC específicas r23 | **Em investigação**, r21 oficial **3.348/18**; r22 nativa **3.349 aceitas / 17 recusadas**, uma resolvida, nenhuma recusa nova ([censo](dublagens-recusas.tsv)). R21: 110 saídas nativas/PPC iguais; Duelo e Opções com memória/som/save e 9/9 e 11/11 imagens. R22: câmera de 02222 presente após o limite antigo, arquivo inteiro/mapas/seleção/avaliação reais x86/PPC nas provas específicas r23. R22 parou antes da integral por precisão x87 da sonda, corrigida com SSE; rodada integral final pendente. Uso dirigido comprova quatro cabeçalhos e quatro últimas chaves ausentes; alcance automático não provado. História r6 e Evolution/Shenlong r4 abertos. **Passa de 4 GiB**: origem recusada no console; PC em partes sem prova integral positiva. AFS1: 1.256 diferentes; AFS2: 18.799. |
| 07/11/2026 | DBZ Budokai Tenkaichi 3 (BETA2) (BR), de romsportugues.com, 4.191.682.560 bytes, volume DBZBT3FULL4K | igual ao USA | WSL: censo, PC/adaptador PPC, x86 crua/PPC r21; câmeras/censo nativos r22; sondas PPC específicas r23 | **Em investigação**, r21 oficial **3.324/42**; r22 nativa **3.333 aceitas / 33 recusadas**, nove resolvidas, nenhuma recusa nova ([censo](dublagens-recusas.tsv)). R21: 132 saídas nativas/PPC iguais; Duelo, Opções e Disc Fusion com memória/som/save e 9/9, 11/11, 26/26 imagens; 22 sentinelas de quatro modelos aprovados na PPC. R22: limites antigos de câmeras e palavra 12 sem consumidor em 02632, arquivo inteiro/mapas/seleção/avaliação reais x86/PPC nas provas específicas r23. R22 parou antes da integral por precisão x87 da sonda, corrigida com SSE; rodada integral final pendente. Uso dirigido comprova 16 cabeçalhos e nove últimas chaves ausentes; alcance automático não provado. História/Missão 22 r6 e Referência/Shenlong r4 abertos. AFS1: **3.400 entradas**, 1.527 diferentes; AFS2: 18.711. |
| 04/11/2026 | Budokai Tenkaichi 4 B14 Rev2 (ENG), 5.914.853.376 bytes | **outro** (`SLUS_219.78`, umas 170 funções mudadas) | análise da estrutura no WSL | fora do conversor de mods: vai pela frente do BT4 (decisão 16 revista), com a conversão pelo programa de PC em partes de até 4 GiB |

Para cada ISO nova: conferir `SYSTEM.CNF` e os hashes de `SLUS_216.78` e `BIN/DBZP.BIN`, rodar o inventário dos três
AFS e o conversor no WSL; depois, no console, a conversão, o menu principal, o menu de Opções, a seleção e uma luta
com os personagens mudados. Anotar aqui o que passou em cada lugar.
