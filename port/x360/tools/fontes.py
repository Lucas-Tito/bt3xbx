"""Partes da v0.1.37 que dependem da janela ou dos serviços de PC.

As duas builds sem janela e o 360 usam a mesma seleção. As entradas neutras
ficam em headless/sem_pc.c, sem iniciar rede, janela ou serviços em segundo plano.
"""
JOGO_PC = {"port_language.c", "port_tbo.c", "tag_lobby.c", "tag_lobby_rules.c",
           "tag_online.c", "tag_online_test.c", "tag_lobby_menu.c", "tag_online_menu.c", "tag_session.c"}
PORT_PC = {"a11y_game", "fight_panels", "plat_fprint", "plat_verify", "quit_dialog"}

def sem_online(texto):
    """Mascara só blocos explicitamente ausentes nas builds locais, sem mover linhas.

    As outras guardas continuam visíveis ao inventário dos conversores.
    """
    pilha=[];out=[]
    for linha in texto.splitlines(keepends=True):
        l=linha.strip()
        if l.startswith(("#if ","#ifdef ","#ifndef ")):
            exclusivo=l=="#if !defined(PORT_X360) && !defined(PORT_TEST_X360)"
            pilha.append([exclusivo,not exclusivo])
        elif l.startswith("#else") and pilha:
            if pilha[-1][0]:pilha[-1][1]=not pilha[-1][1]
        elif l.startswith("#endif") and pilha:
            pilha.pop()
        ocultar=any(exclusivo and not ativo for exclusivo,ativo in pilha)
        out.append("\n" if ocultar and linha.endswith("\n") else "" if ocultar else linha)
    return "".join(out)
