"""Partes da v0.1.37 que dependem da janela ou dos serviços de PC.

As duas builds sem janela e o 360 usam a mesma seleção. As entradas neutras
ficam em headless/sem_pc.c, sem iniciar rede, janela ou serviços em segundo plano.
"""
JOGO_PC = {"port_language.c", "port_screen.c", "port_tbo.c"}
PORT_PC = {"a11y_game", "fight_panels", "plat_fprint", "plat_verify", "quit_dialog"}
