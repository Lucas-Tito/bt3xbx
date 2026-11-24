#!/usr/bin/env python3
"""F4, etapa 4: o que os roteiros de controle (port/x360/roteiros, BT3_ROTEIRO) alcançam, comparado com o inventário
das chamadas de Sprite_Unpack (docs/x360/formatos/menus-modos.md).

    roteiros.py telas SAIDA                 o rastro de uma rodada: as linhas "tela", "mcflow" e "roteiro:" da saída
    roteiros.py compara A B                 dois rastros (arquivos de "telas"): iguais, ou a primeira diferença
    roteiros.py chamadas LOG --prog P       as chamadas de Sprite_Unpack que a rodada fez, pelo log do gdb (linhas
                                            "UNPACK vblank modo retorno"), cada uma casada com a lista do unpacks.py
    roteiros.py confere LOG --prog P --conv CONV --dados D
                                            cruza as chamadas da rodada com o "sem conversor" do conv_tool --mapa
                                            (CONV) sobre o rastreio da mesma rodada: o conteúdo de cada chamada
                                            pendente alcançada tem de sair "sem conversor", e só ele
    roteiros.py soma LOG... --prog P        as chamadas de várias rodadas juntas contra o inventário: as pendentes do
                                            caminho essencial (16) e as dos outros modos
    roteiros.py semmapa PPC X86 GDB [--hash HX HP] [--mem MEMDIFF]
                                            a PPC sem mapa (só os conversores, como o 360) contra a x86 do mesmo
                                            roteiro (F4, etapa 5): ou ela chega ao "fim" com o rastro, a sequência de
                                            arquivos lidos (linhas LEU), a luta (BT3_HASH) e a memória no último vblank
                                            antes do fim (MEMDIFF, a saída do memdiff.py que o roteiros.sh grava; o
                                            critério em memoria()) iguais aos da x86, ou para na guarda do
                                            Sprite_Unpack, que nomeia o próximo bloqueio, com o rastro e os arquivos
                                            lidos até ali iguais ao começo dos da x86. Qualquer outro fim (queda, tempo
                                            esgotado, erro de conversor, falha do roteiro) é falha
    roteiros.py memoria MEMDIFF             só o critério da memória (memoria()) sobre a saída de um memdiff.py
    roteiros.py vblank_menu TELAS          o último vblank da primeira visita ao menu principal (tela 4) num rastro: o
                                            quadro em que o roteiros.sh compara a memória das duas builds com MEM=menu
                                            (o pacote dele ainda vivo, antes da tela seguinte; o critério da etapa 5a)
    roteiros.py vblank_fim TELAS           o último vblank antes do passo "fim" num rastro: o quadro em que o
                                            roteiros.sh compara a memória das duas builds (o critério da etapa 5)
    roteiros.py vblanks_mem TELAS          as telas de menu do essencial e da História que o rastro visita (TELAS_MEM), uma linha
                                            "TELA VBLANK" com o último vblank da primeira visita: o roteiros.sh compara
                                            a memória das duas builds também ali, com o pacote e as imagens da tela
                                            vivos (no fim da luta já foram liberados)
    roteiros.py memoria MEMDIFF [--tela N]  com --tela, também exige vivos e conformes os conteúdos da tela
                                            (TELAS_MEM): "sem bloco" não serve; com --tela CONTEÚDO (de um passo
                                            "marca memoria CONTEÚDO" do roteiro, '/' trocada por '_'), aquele
                                            conteúdo; com --roteiro NOME --lidos LIDOS, o que TELAS_MEM_SEM
                                            dispensa naquela tela, se a rodada não o leu
    roteiros.py save X86 PPC TELAS          (F4, etapa 9a) o save que a rodada deixou no cartão (BT3_SAVES) da x86 e
                                            o da PPC sem mapa, campo a campo (save_entre.py campos: os mesmos valores,
                                            cada um na ordem da sua build); e cada saga que o roteiro conferiu na
                                            memória ("ok saga N" no rastro TELAS, o passo "confere saga N") com o fim
                                            visto (MSLOT_OUTRO_SEEN) também no arquivo das duas: o save da História
                                            gravado, não só em memória
    roteiros.py larguras CONV RASTREIO --prog X86R
                                            (F4, etapa 9a) a saída do conv_tool --mapa que saiu com 1 só pelas posições
                                            de CLASSES_LARGURA: 0 se nenhum arquivo deu erro, todo "com outra
                                            largura" tem classe pela largura e cada uma foi lida no rastreio da x86r
                                            (RASTREIO, pelo programa X86R) só pelas funções da classe, qualquer que
                                            seja a posição (o roteiros.sh aceita então a saída 1 do conv_tool)
    roteiros.py f5 NOME LOG [--carimbo C]   (F5, etapa 3) um roteiro da F5 (f5_duelo, f5_treino) numa rodada (a saída da
                                            x86 ou da PPC, ou o bt3xbx.log do 360): o log da build C, o fim alcançado,
                                            a luta montada, cada ação exigida confirmada no estado do jogo e na matriz,
                                            o golpe que acertou, a pausa, o resultado e a volta ao menu, a janela
                                            contínua mínima e os pontos; as exigências são as de F5, não as do roteiro
    roteiros.py partes RASTREIO PASTA [N]   o rastreio em partes de até N posições (4 milhões), cada arquivo inteiro numa
                                            parte só: o rastreio.py decide cada posição só com as do mesmo arquivo, então
                                            os mapas das partes, juntos e ordenados, são o mapa do rastreio inteiro, com
                                            a memória de uma parte (a Ultimate Battle lê 13 milhões de posições, e o
                                            rastreio.py não cabia nos 8 GB do WSL)

O conteúdo de cada chamada (arquivo e seção, ou a faixa de arquivos inteiros) é o da tabela CONTEUDO abaixo, transcrita
do inventário (menus-modos.md 1 e 3). O "confere" lê a tabela de seções de cada pacote de menu em DADOS para dizer a
seção de um deslocamento: roda no WSL, onde estão os dados, e só imprime números.
"""
import argparse, collections, pathlib, re, struct, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "port/x360/tools"))
import unpacks  # noqa: E402
from passos import mesma_origem  # noqa: E402

# O conteúdo que cada chamada descomprime (menus-modos.md): "NNN sK" é a seção K do pacote de menu de índice NNN; um
# nome é uma faixa de arquivos inteiros (FAIXAS).
CONTEUDO = {
    "menu_a.c:MainMenu_Init:1": "449 s2", "menu_a_c.c:Title_Init:1": "449 s1",
    "menu_a_d.c:ModeMenu_UpdateImage:1": "episodio", "menu_a_d.c:ModeMenu_Init:1": "460 s2", "menu_a_d.c:ModeMenu_Init:2": "saga",
    "menu_b_c.c:HistOutro_Init:1": "460 s2", "menu_b_c.c:HistOutro_Init:2": "saga", "menu_b_d.c:HistSel_Init:1": "460 s1",
    "menu_c_c.c:HistResult_Init:1": "460 s3", "menu_c_c.c:HistResult_Init:2": "saga", "menu_c_c.c:HistResult_Init:3": "fundo_resultado",
    "menu_c_d.c:HistSave_Init:1": "460 s4",
    "menu_c_e.c:CharSel_UpdateFaceLoad:1": "retrato", "menu_c_e.c:CharSel_UpdateStageLoad:1": "estagio", "menu_c_e.c:CharSel_Init:1": "461 s2", "menu_c_e.c:CharSel_Init:2": "448 s2",
    "menu_c_e.c:CharSel_Init:3": "retrato", "menu_c_e.c:CharSel_Init:4": "estagio",
    "menu_e_b.c:TeamSel_UpdateFaceLoad:1": "retrato", "menu_e_b.c:TeamSel_UpdateStageLoad:1": "estagio", "menu_e_b.c:TeamSel_Init:1": "448 s2",
    "menu_e_b.c:TeamSel_Init:2": "retrato", "menu_e_b.c:TeamSel_Init:3": "estagio",
    "menu_g_c.c:DuelMenu_Init:1": "448 s1",
    "menu_h_b.c:CharRef_Init:1": "463 s1", "menu_h_b.c:CharRef_Init:2": "retrato", "menu_h_b.c:CharRef_UpdateImage:1": "retrato",
    "menu_h_d.c:Train_Init:1": "461 s1", "menu_h_d.c:Train_UpdateImage:1": "pagina_treino",
    "menu_i_b.c:BootCard_Init:1": "473 s2", "menu_i_c.c:FirstRun_Main:1": "473 s3",
    "menu_i_d.c:EntrySel_UpdateImage:1": "retrato", "menu_i_d.c:EntrySel_Init:1": "450 s2", "menu_i_d.c:EntrySel_Init:2": "retrato",
    "menu_j_b.c:TourMenu_Init:1": "450 s1", "menu_j_b.c:TourMenu_Init:2": "convite", "menu_k_d.c:TourBg_Init:1": "fundo_torneio",
    "menu_k_f.c:Bracket_Load:1": "chave", "menu_k_f.c:Bracket_UpdateImages:1": "retrato", "menu_k_f.c:Bracket_UpdateImages:2": "retrato",
    "menu_k_f.c:Bracket_LoadImages:1": "retrato", "menu_k_f.c:Bracket_LoadImages:2": "retrato",
    "menu_l_b.c:SoloSel_UpdateImage:1": "retrato", "menu_l_b.c:SoloSel_Init:1": "451 s4", "menu_l_b.c:SoloSel_Init:2": "retrato",
    "menu_m_b.c:UbTeamSel_UpdateFaceLoad:1": "retrato", "menu_m_b.c:UbTeamSel_Init:1": "451 s4", "menu_m_b.c:UbTeamSel_Init:2": "retrato",
    "menu_n_b.c:UbzSel_Init:1": "ub_cursos", "menu_n_c.c:UbRank_Init:1": "ub_ranking", "menu_n_c.c:UbRank_UpdateFaceLoad:1": "retrato",
    "menu_n_c.c:UbRank_UpdateFaceLoad:2": "retrato", "menu_n_d.c:UbResult_Init:1": "451 s3", "menu_o_b.c:DiscFusion_Init:1": "451 s6", "menu_o_d.c:MisSel_Init:1": "451 s2",
    "menu_p_b.c:MisResult_Init:1": "451 s3", "menu_p_c.c:UbMenu_Init:1": "451 s1",
    "menu_q_b.c:SimDay_Init:1": "sim_dia", "menu_q_b.c:SimDay_UpdateFaceLoad:1": "retrato", "menu_q_b.c:SimDay_UpdateFaceLoad:2": "retrato",
    "menu_r_c.c:SimResult_Init:1": "451 s3", "menu_r_d.c:SimTop_Init:1": "451 s5", "menu_s_b.c:SurvSel_Init:1": "451 s2", "menu_s_c.c:SurvResult_Init:1": "451 s3",
    "menu_u_g.c:EvoZ_Init:1": "retrato", "menu_u_h.c:EvoZ_Load:1": "452 s3", "menu_u_h.c:EvoZ_Load:2": "estagio", "menu_v_b.c:EvoZ_UpdateFace:1": "retrato",
    "menu_v_d.c:Shop_Init:1": "452 s2", "menu_w_c.c:EvoTop_Init:1": "452 s1", "menu_x_c.c:Option_Init:1": "453 s1",
    "menu_y_b.c:DcList_UpdateFace:1": "retrato", "menu_y_b.c:DcList_Init:1": "459 s2", "menu_y_b.c:DcList_Init:2": "retrato",
    "menu_z_c.c:DcMenu_Init:1": "459 s1", "menu_z_d.c:DcPass_UpdateFace:1": "retrato", "menu_z_d.c:DcPass_Init:1": "459 s3",
    "menu_za_d.c:ReplayMenu_Init:1": "459 s4", "late_a.c:Shen_Init:1": "472 s2", "late_a_c.c:ShenSave_Init:1": "472 s2",
    "loading.c:Load_InitScreen:1": "folha", "mcflow_a.c:McFlow_Init:1": "mcflow",
}

# arquivos inteiros (um contêiner BPE no deslocamento 0), por índice na partição 1 (menus-modos.md 1)
FAIXAS = [("chave", 454, 458), ("saga", 464, 471), ("sim_dia", 474, 474), ("ub_ranking", 475, 475),
          ("ub_cursos", 476, 476), ("mcflow", 477, 477), ("retrato", 760, 923), ("estagio", 924, 959),
          ("folha", 960, 962), ("convite", 963, 967), ("fundo_torneio", 968, 972), ("episodio", 973, 1020),
          ("fundo_resultado", 1021, 1024), ("pagina_treino", 1025, 1422)]
PACOTES = {448, 449, 450, 451, 452, 453, 459, 460, 461, 462, 463, 472, 473}

# Arquivos fora das faixas de menu que o rastreio vê ler como número e que ainda não têm conversor, já conhecidos: o
# "confere" acusa todo outro "sem conversor" fora de disc/ (um caso novo não pode sumir por não ser de menu). Cada um
# é pendência da etapa 9 (docs/x360/plano/F4/09a.md e 09c.md).
CONHECIDOS = {
    # Os atores da cena do Shenlong passaram a usar personagem na 9c-4 (menus-ref.md, seção 8).
    # (os três da luta do primeiro episódio da História, 00510, 00560 e 00710, saíram na etapa 9a: o roteiro de evento,
    # os textos e as bocas da luta, formatos/historia-luta.md)
}

# Casos do --mapa "com outra largura" (ou "não trocadas") que estão certos, reconhecidos pelo LEITOR e não pela posição
# (conversor global, frente C): cada classe é uma largura lida pelo rastreio, a largura que o conversor marcou e as
# funções do jogo que leem os bytes. Uma posição só é aceita se o rastreio da rodada mostrar que TODO leitor dela está
# na classe (e a lista de leitores do rastreio não encheu: 8 pcs, pode haver um leitor não anotado). Assim o veredito
# vale para qualquer ISO, a USA ou uma modificada que desloque os arquivos, sem uma posição na lista. Cada classe foi
# provada pelo rastreio como o caso da USA: o mesmo leitor, o mesmo campo, a mesma largura.
#   (nome, lidos, trocados, leitores, porquê)
# "trocados" é a marca do conversor naquela posição (2, 4 ou 8: a largura de outro número; CONV_CONT = 128: o meio de
# um número; 1: byte). Os leitores são as funções que leram a posição (coluna 6 do rastreio) ou, se ela só foi copiada
# como vetor (tamanhos 0), as que copiaram (coluna 11).
CLASSES_LARGURA = [
    ("count do sprite do menu", 2, 128, {"Font_ReadChar"},
     "metade alta do count do sprite, recomposta por BtlMenu_GetWidth (src/battle/hud_0_b.c): o ramo big-endian "
     "reconstitui a cadeia temporária pelas metades do u32 nativo"),
    ("EftOColor", 4, 1, {"EftRays_SetKey"},
     "cópia de EftOColor (quatro bytes) em EftRays_SetKey: a atribuição da struct copia quatro bytes, sem inverter"),
    # o roteiro de evento da luta (formatos/historia-luta.md 2.6): no GSDT, os ids de item do comando 12 (SetMember,
    # BtlScriptCmd_SetMember) são s32 lidos pela metade baixa pelo PS2_LOW do BattleSetup_SetMemberByItemIds
    # (battle_load.c, a cópia items) e, pela cópia em work->items, pelo BtlFacadeItem do BtlFacade_SetMemberItems
    # (btl_facade.c, permutada em PORT_BIG_ENDIAN); trocados como u32, os dois leem a metade certa no big-endian. O GSDT
    # é um pool de constantes deduplicadas: a mesma posição pode ser operando de vários comandos, e por isso o leitor
    # decide, não a posição
    ("id de item do comando 12", 2, 4, {"BattleSetup_SetMemberByItemIds", "BtlFacade_SetMemberItems"},
     "id de item s32 do GSDT (comando 12) lido pela metade baixa"),
    # A instrumentação lê a cópia inteira de ShenWish como oito bytes (__asan_loadN_noabort); a atribuição da struct
    # em ShenList_Fill copia dois s32 independentes. x86r: dois mov de 32 bits; PPC: dois lwz e dois stw, sem trocar
    # as metades
    ("ShenWish", 8, 4, {"ShenList_Fill"},
     "cópia de ShenWish (id s32 e kind u32), dois números de 32 bits preservados na atribuição da struct"),
    # Lábio de um arquivo parcial (carga tolerante, conversor global, A4): quando os índices de lábio de um modelo
    # apontam para depois do fim dele, BtlObj_SetSubState lê count e keys[count-1].frame (u16) no resto do buffer, que
    # guarda bytes de outro arquivo carregado antes no mesmo lugar (a leitura "como no PS2"; no 02183 da BR, texturas
    # que a receita marca como byte ou como outro número). O valor é lixo nas duas máquinas (a PPC lê o u16 grande
    # da mesma sequência de bytes), e só mexe na duração da boca. Só vale na rodada que carregou algum arquivo com
    # lábio parcial (conv-parcial.txt, --parcial): sem ele um SetSubState lendo byte é defeito da receita
    ("lábio além do fim de arquivo parcial", 2, 1, {"BtlObj_SetSubState"},
     "frame do lábio (u16) lido por BtlObj_SetSubState no resto do buffer, depois do fim de um arquivo com lábio parcial", True),
    ("lábio além do fim de arquivo parcial", 2, 4, {"BtlObj_SetSubState"},
     "frame do lábio (u16) lido por BtlObj_SetSubState no resto do buffer, depois do fim de um arquivo com lábio parcial", True),
]

PARCIAL_LABIO = False  # a rodada carregou arquivo com lábio parcial (definir_parcial)


def definir_parcial(caminho):
    """liga as classes que exigem lábio parcial se o conv-parcial.txt da rodada tem "parcial: lábio" """
    global PARCIAL_LABIO
    try:
        PARCIAL_LABIO = any(": parcial: lábio" in l for l in pathlib.Path(caminho).read_text(errors="replace").splitlines())
    except OSError:
        PARCIAL_LABIO = False
    return PARCIAL_LABIO


def classe_largura(lidos, trocados):
    """as classes de CLASSES_LARGURA para essa largura lida e essa marca do conversor (as que exigem lábio parcial, só
    na rodada que o tem)"""
    return [c for c in CLASSES_LARGURA if c[1] == lidos and c[2] == trocados and (len(c) < 6 or not c[5] or PARCIAL_LABIO)]


NOTAS_CONV = []  # (conv(): as posições de CLASSES_LARGURA achadas pela largura, para o confere dizer)

# O caminho essencial da decisão 22 (menus-modos.md 4: 16 pendentes, 5 com gancho)
ESSENCIAL = {"menu_a.c:MainMenu_Init:1", "menu_c_e.c:CharSel_UpdateFaceLoad:1", "menu_c_e.c:CharSel_UpdateStageLoad:1", "menu_c_e.c:CharSel_Init:1", "menu_c_e.c:CharSel_Init:2", "menu_c_e.c:CharSel_Init:3",
             "menu_c_e.c:CharSel_Init:4", "menu_e_b.c:TeamSel_UpdateFaceLoad:1", "menu_e_b.c:TeamSel_UpdateStageLoad:1", "menu_e_b.c:TeamSel_Init:1", "menu_e_b.c:TeamSel_Init:2",
             "menu_e_b.c:TeamSel_Init:3", "menu_g_c.c:DuelMenu_Init:1", "menu_h_d.c:Train_Init:1", "menu_h_d.c:Train_UpdateImage:1", "menu_x_c.c:Option_Init:1",
             "menu_a_c.c:Title_Init:1", "menu_i_b.c:BootCard_Init:1", "menu_i_c.c:FirstRun_Main:1", "loading.c:Load_InitScreen:1", "mcflow_a.c:McFlow_Init:1"}


def lista_chamadas(estrita=True):
    """[(chave estável, situação, arquivo, função, linha)], na ordem do fonte.

    A linha só localiza o retorno no DWARF; o inventário usa função e ordem.
    Uma chamada acrescentada exige conteúdo explícito, sem aceitar chave ausente.
    """
    res, erros, _ = unpacks.levantar()
    if erros:
        raise ValueError(f"inventário inválido: {erros}")
    ordem = collections.Counter()
    out = []
    for situacao, onde, _ in res:
        if situacao == "bpe-direto":
            continue
        pos, func = onde.split()
        arq, linha = pos.rsplit(":", 1)
        arq = pathlib.Path(arq).name
        ordem[(arq, func)] += 1
        k = f"{arq}:{func}:{ordem[(arq, func)]}"
        out.append((k, situacao, arq, func, int(linha)))
    if estrita and {k for k, *_ in out} != set(CONTEUDO):
        raise ValueError("chamadas e CONTEUDO diferentes: " +
                         str(sorted({k for k, *_ in out} ^ set(CONTEUDO))))
    return out


def lista_unpacks(estrita=True):
    """{arquivo:função:ordem: (situação, função)} das 82 chamadas.

    estrita=False deixa a diferença com CONTEUDO para inventario_coerente, que a relata antes do cruzamento."""
    return {k: (s, f) for k, s, _, f, _ in lista_chamadas(estrita)}


def inventario_coerente(todas):
    """Recusa tabelas desatualizadas antes de cruzar as chamadas da rodada."""
    erros = []
    for nomes, motivo in ((todas.keys() - CONTEUDO.keys(), "sem conteúdo cadastrado"),
                          (CONTEUDO.keys() - todas.keys(), "conteúdo sem chamada no fonte"),
                          (ESSENCIAL - todas.keys(), "essencial sem chamada no fonte")):
        erros.extend(f"  DIFERENÇA: inventário: {k}: {motivo}" for k in sorted(nomes))
    for erro in erros:
        print(erro)
    return not erros


def linhas_de_chamada():
    """{(arquivo, função): [(linha, chave)]}, para localizar o retorno."""
    out = collections.defaultdict(list)
    for k, _, arq, func, linha in lista_chamadas():
        out[(arq, func)].append((linha, k))
    return out


def telas(caminho):
    out = []
    for l in pathlib.Path(caminho).read_text(errors="replace").splitlines():
        if l.startswith(("tela ", "mcflow ", "roteiro: ")) and not re.match(r"roteiro: \S+, \d+ passos$", l):
            out.append(l)
    return out


def chamadas(log, prog):
    """[(vblank, modo, chave)] das linhas "UNPACK vblank modo 0xRET" do log do gdb"""
    ev = []
    for l in pathlib.Path(log).read_text(errors="replace").splitlines():
        m = re.match(r"UNPACK (\d+) (-?\d+) (0x[0-9a-fA-F]+)$", l.strip())
        if m:
            ev.append((int(m.group(1)), int(m.group(2)), int(m.group(3), 16)))
    if not ev:
        return []
    enderecos = sorted({r for _, _, r in ev})
    a2l = subprocess.run(["addr2line", "-f", "-e", prog] + [hex(r - 1) for r in enderecos], capture_output=True,
                         text=True).stdout.split("\n")
    onde = {}
    linhas = linhas_de_chamada()
    for i, r in enumerate(enderecos):
        func, pos = a2l[2 * i], a2l[2 * i + 1]
        arq, n = pos.split(" ")[0].rsplit(":", 1)
        arq = pathlib.Path(arq).name
        cand = linhas.get((arq, func), [])
        n = int(n) if n.isdigit() else 0
        # a linha da chamada no fonte: a mais próxima que não passa da que o addr2line deu (o comando pode ter várias
        # linhas; e há chamadas em linhas seguidas, como as de Bracket_UpdateImages, :805 e :806)
        antes = [c for c in cand if c[0] <= n]
        if not cand:
            raise ValueError(f"retorno sem chamada no inventário: {arq}:{func}:{n}")
        onde[r] = max(antes)[1] if antes else min(cand)[1]
    out = []
    for vb, modo, r in ev:
        k = onde[r]
        # CharSel_Init: o compilador juntou as duas chamadas do pacote (:400 no treino, modo 45; :409 no duelo) numa
        # só (menu_c_e.c, CharSel_Init): o modo diz qual
        if k in ("menu_c_e.c:CharSel_Init:1", "menu_c_e.c:CharSel_Init:2"):
            k = "menu_c_e.c:CharSel_Init:1" if modo == 45 else "menu_c_e.c:CharSel_Init:2"
        out.append((vb, modo, k))
    return out


def classe(nome, dados):
    """o conteúdo de um nome do rastreio ("pzs3us1/00449.bin@0xAB5C0#bpe" ou "pzs3us1/00449.bin") pela tabela"""
    m = re.match(r"pzs3us1/(\d{5})\.bin(?:@0x([0-9A-Fa-f]+)#bpe)?$", nome)
    if not m:
        return None
    i, ofs = int(m.group(1)), m.group(2)
    for c, a, b in FAIXAS:
        if a <= i <= b:
            return c if ofs is None or int(ofs, 16) == 0 else f"{c}@0x{ofs}"
    if i in PACOTES:
        if ofs is None:
            return f"{i}"
        dados_arq = (pathlib.Path(dados) / f"pzs3us1/{i:05d}.bin").read_bytes()
        n = struct.unpack_from("<I", dados_arq, 0)[0]
        for s in range(1, n + 1):
            if struct.unpack_from("<I", dados_arq, 4 * s)[0] == int(ofs, 16):
                return f"{i} s{s}"
        return f"{i}@0x{ofs}"
    return None


def leitores(rastreio, prog, chaves):
    """{(arquivo, deslocamento): (funções que leram, cheia)} das posições dadas, pelos pcs que o rastreio da x86r gravou
    (port/x360/headless/rastreio.c: até 8 pcs diferentes por posição, a coluna 6, as vagas vazias com zero; com todas as vagas
    ocupadas pode haver outro leitor que ele não anotou, e o mesmo vale para as rodadas antigas, de 4 vagas). Posição que o rastreio não tem fica de fora."""
    padroes = "".join(f"{a}\t{o}\t\n" for a, o in chaves)
    linhas = subprocess.run(["grep", "-aF", "-f", "-", rastreio], input=padroes, capture_output=True,
                            text=True).stdout.splitlines()
    pcs_de = {}
    cheias = {}
    for l in linhas:
        c = l.split("\t")
        k = (c[0], int(c[1])) if len(c) > 5 and c[1].isdigit() else None
        if k in chaves:
            col = 5
            if int(c[2]) == 0 and len(c) > 10 and int(c[6]) > 0:
                col = 10  # só copiada como vetor (atribuição de struct): as funções que copiaram
            # (o rastreio grava todas as vagas da lista, as vazias com zero: a lista encheu quando nenhuma vaga ficou vazia,
            # seja com 4 vagas, nas rodadas antigas, seja com 8)
            vagas = [int(p, 16) for p in c[col].split(",")]
            pcs_de[k] = pcs_de.get(k, []) + [[pc for pc in vagas if pc]]
            cheias.setdefault(k, False)
            cheias[k] = cheias[k] or 0 not in vagas
    todos = sorted({pc for ls in pcs_de.values() for pcs in ls for pc in pcs})
    # (o nome pelo addr2line, como em chamadas(); o rastreio.py não se importa: ele roda o main() ao carregar)
    a2l = subprocess.run(["addr2line", "-f", "-e", prog] + [hex(pc) for pc in todos], capture_output=True, text=True,
                         stdin=subprocess.DEVNULL).stdout.split("\n") if todos else []
    nome = {pc: a2l[2 * i] for i, pc in enumerate(todos)}
    return {k: ({nome[pc] for pcs in ls for pc in pcs}, cheias[k]) for k, ls in pcs_de.items()}


def confere_leitores(rastreio, prog):
    """As posições achadas pela largura (NOTAS_CONV) contra os leitores que o rastreio da rodada viu: True se cada uma
    foi lida só pelas funções de UMA classe de CLASSES_LARGURA da largura dela, e a lista do rastreio (8 pcs) não encheu."""
    chaves = {(k[0], k[1]) for k in NOTAS_CONV}
    vistos = leitores(rastreio, prog, chaves)
    ok = True
    for k in NOTAS_CONV:
        classes = classe_largura(k[2], k[3])
        fs, cheia = vistos.get((k[0], k[1]), (set(), False))
        erros = []
        if not fs:
            erros.append("o rastreio não tem a posição (leitores não conferidos)")
        elif not any(not (fs - c[3]) for c in classes):
            previstos = sorted(set().union(*[c[3] for c in classes]))
            erros.append(f"lida por {', '.join(sorted(fs))}, e a classe da largura ({k[2]} lidos, {k[3]} trocados) só aceita "
                         f"{', '.join(previstos)}: confira se o leitor usa a largura e a posição certas no big-endian")
        if cheia:
            erros.append("a lista de leitores do rastreio encheu (8 pcs): pode haver um leitor não anotado")
        for e in erros:
            print(f"  DIFERENÇA: {k[0]} 0x{k[1]:X}: {e}")
        if not erros:
            print(f"  leitores de {k[0]} 0x{k[1]:X}: {', '.join(sorted(fs))}")
        ok = ok and not erros
    return ok


def conv(caminho):
    """{nome: "sem conversor" | "convertido" | "ERRO: mensagem"} das linhas do conv_tool. Tudo que não é "convertido"
    nem "sem conversor" é erro (conv_tool.c, um(): "NOME: mensagem; cobertura ...", "não abre", "BPE inválido"), e a
    linha "  contra o mapa: ..." que segue a de um arquivo o torna erro com posições de outra largura ou não trocadas."""
    out = {}
    ultimo = None
    largura = []  # as posições "com outra largura" do arquivo atual (as linhas de detalhe antes do "contra o mapa")
    for l in pathlib.Path(caminho).read_text(errors="replace").splitlines():
        m = re.match(r"    0x([0-9A-Fa-f]+): rastreio leu (\d+), conversor marca (\d+) \((trocou com outra largura|tratou "
                     r"como byte|no meio de outro número)\)$", l)
        if m:
            largura.append((int(m.group(1), 16), int(m.group(2)), int(m.group(3))))
            continue
        m = re.match(r"  contra o mapa: (\d+) posições; (\d+) iguais, (\d+) com outra largura, (\d+) não trocadas", l)
        if m:
            outra, nao = int(m.group(3)), int(m.group(4))
            conhecidas = [(ultimo, *x) for x in largura if classe_largura(x[1], x[2])]
            if ultimo is None:
                out["?"] = f"ERRO: linha \"contra o mapa\" sem arquivo antes: {l.strip()}"
            elif (outra or nao) and len(largura) == outra + nao and len(conhecidas) == outra + nao:
                NOTAS_CONV.extend(conhecidas)  # (todas têm classe pela largura: os leitores se conferem depois)
            elif (outra or nao) and not out[ultimo].startswith("ERRO"):
                out[ultimo] = f"ERRO: {l.strip()}"
            largura = []
            continue
        if l.startswith(" ") or not l.strip():
            continue  # (o detalhe das posições divergentes, "    0x...: rastreio leu ...", já contado na de cima)
        m = re.match(r"(\S+): (.*)$", l)
        if not m:
            out[l] = f"ERRO: linha que o roteiros.py não entende: {l}"
            ultimo = None
            continue
        ultimo, r = m.group(1), m.group(2)
        largura = []
        if out.get(ultimo, "").startswith("ERRO"):
            continue  # (um erro do mesmo nome numa linha anterior fica: o conv_tool pode dizer mais de uma coisa dele)
        if r == "sem conversor":
            out[ultimo] = r
        elif r.startswith("convertido; cobertura "):
            out[ultimo] = "convertido"
        else:
            out[ultimo] = f"ERRO: {r}"
    return out


def partes(entrada, pasta, limite):
    cont = collections.Counter()
    with open(entrada, encoding="utf-8", errors="replace") as f:
        for l in f:
            cont[l.split("\t", 1)[0]] += 1
    grupo, atual, n = {}, 0, 0
    for arq in sorted(cont):
        if n and n + cont[arq] > limite:
            atual, n = atual + 1, 0
        grupo[arq] = atual
        n += cont[arq]
    pasta = pathlib.Path(pasta)
    pasta.mkdir(parents=True, exist_ok=True)
    saidas = [open(pasta / f"parte_{i:02d}.tsv", "w") for i in range(atual + 1)]
    with open(entrada, encoding="utf-8", errors="replace") as f:
        for l in f:
            saidas[grupo[l.split("\t", 1)[0]]].write(l)
    for g in saidas:
        g.close()
    print(f"partes: {atual + 1} de até {limite} posições ({sum(cont.values())} no total, {len(cont)} arquivos)")


def leu(caminho):
    """a sequência de arquivos lidos: as linhas "LEU arquivo" (o dprintf do gdb na x86, BT3_LEU=1 na PPC)"""
    return [l.split(" ", 1)[1] for l in pathlib.Path(caminho).read_text(errors="replace").splitlines()
            if l.startswith("LEU ") and " " in l]


def comeco(a, b, oque):
    """a (a rodada que parou) é o começo de b (a da x86)? Imprime e devolve True/False"""
    for i, (l1, l2) in enumerate(zip(a, b)):
        if l1 != l2:
            print(f"  DIFERENÇA: {oque}, linha {i + 1}:\n    ppc {l1}\n    x86 {l2}")
            return False
    if len(a) > len(b):
        print(f"  DIFERENÇA: {oque}: a PPC tem {len(a)} linhas, a x86 {len(b)}")
        return False
    return True


# como a PPC sem mapa pode parar: a guarda do Sprite_Unpack (port/x360/conv/conv_jogo.c) nomeia o bloqueio; o resto
# é falha (sem nome não há o que fazer a seguir)
BLOQUEIO = [re.compile(r"Sprite_Unpack sem conversor em (\w+) \(retorno [^)]*\): o conteúdo ficou cru até o (.*)$"),
            re.compile(r"Sprite_Unpack em (\w+) \(retorno [^)]*\) sobre um contêiner BPE cru")]


# A memória das duas builds num vblank (memdiff.py --so-em-uso --marcas-vivas --tipos, gravado pelo roteiros.sh): o
# critério da etapa 5.
#   - o memdiff terminou (a linha "memdiff saiu com 0" que o roteiros.sh acrescenta; 2 é marca ambígua ou bloco que
#     falta);
#   - o heap no lugar: os mesmos blocos, de mesmo tamanho, nas duas builds;
#   - todo bloco vivo que guarda um arquivo ou um conteúdo convertido (achado pelo conteúdo) conforme número a número
#     pela largura que o conversor deu ("marcas ...: conforme N, fora-do-formato 0"), e pelo menos um; numa tela de
#     menu (--tela), os conteúdos da tela (TELAS_MEM) entre eles;
#   - as globais com tipo no DWARF campo a campo (--tipos): o que sai do formato vira trecho, como "diferente";
#   - cada trecho fora do formato ou "diferente" fora desses blocos explicado em DIFERENTES_CONHECIDAS (o que o port
#     ou o ambiente deixam diferente sem ser ordem de bytes), e nenhum trecho sem listar (o memdiff lista até --max
#     por região: a contagem "N trechos a olhar" tem de bater com os listados);
#   - as classes que são certas para uma largura e erradas para outra (memdiff.py SUSPEITAS: igual-sem-inverter,
#     2xu16, u64, u64-com-zero, misto, float-proximo), fora dos blocos com marcas e das globais com tipo, só nas regiões
#     de CLASSES_CONHECIDAS, cada uma com o porquê e um teto; e a soma delas nas regiões listadas igual à do total (uma
#     palavra dessas classes fora de uma linha de região não passa calada);
#   - os dois buffers de pacotes da GPU (pedido 0x100000) só com "diferente" nos campos não iniciados do pacote de
#     sprite (PACOTE_GPU) e com teto.
# Uma região do heap se nomeia pelo tamanho pedido ("heap:0x4000"), não pelo índice, que muda de um quadro e de um
# roteiro para outro (o dono de cada uma, conferido com campos.py --donos, vai no comentário); uma global, pelo nome.
SUSPEITAS = ("igual-sem-inverter", "2xu16", "u64", "u64-com-zero", "misto", "float-proximo")


def campo(passo, ini, tam):
    """onde de DIFERENTES_CONHECIDAS: o trecho cai inteiro em [ini, ini + tam) de um elemento de `passo` bytes"""
    return ("campo", passo, ini, tam)


DIFERENTES_CONHECIDAS = [
    # (região, onde, por quê). Onde: o deslocamento exato do começo do trecho, None para a região inteira, ou campo();
    # num bloco do heap, contado do começo dos dados (HeapBlock.data). Cada um conferido no código e, os do port, no gdb
    # (formatos/menus-telas.md 8.4; revisão da etapa 5)
    ("heap:0x2a8", 0x260, "SndMgr.iopBuf (Snd_Init, include/sys/snd.h): ponteiro do host (sceSifAllocIopHeap, calloc "
                          "em 32 bits)"),
    ("heap:0x4000", 0x0, "SaveData.unk0 e unk4 (Save_Init): a soma McCard_Checksum sobre os bytes de números nativos, "
                         "outra em cada build e conferida em cada uma"),
    ("heap:0x39f90", 0x38, "McFlow.saveBuf (McFlow_Init, include/sys/mcflow_a.h): a cópia do SaveData lida do cartão, "
                           "com a mesma soma unk0/unk4"),
    ("heap:0x39f90", 0x4038, "McFlow.repSave.hdr.sum e hdrSum (McFlowHeader): as somas do arquivo de replay, pela mesma "
                             "McCard_Checksum"),
    # (etapa 9b) o UbResult (include/menu/menu_o.h) tipa o +0x2A0 do placar como "s32 unk2A0", mas ali moram dois s16,
    # o PClock.timeLeft e o unkE da cópia do relógio da luta (score->clock = result->clock, UbScore_Fill,
    # src/menu/menu_p_d.c:83; PClock em include/menu/menu_p.h), trocados certo como u16; nenhum código lê o unk2A0
    # (grep em src/ e include/). O s32 escalar não é opaco no campos.py (só os vetores unk*)
    ("heap:0x784", 0x770, "UbResult.score.unk2A0: os dois s16 do PClock (timeLeft, unkE) que a visão de menu_o.h "
                          "tipa como um s32 que ninguém lê"),
    ("gColWalkBox", 0, "ponteiro para um local da pilha do host (ColMesh_WalkBox; gravado e nunca lido)"),
    ("gColWalkCtx", 0, "idem"),
    ("gPortDataStripped", 0, "as tabelas do executável: a PPC liga o esqueleto e copia do SLUS (decisão 13)"),
    ("gSndRpcBuf", None, "o buffer de envio dos RPC de som (SndRpcBuf, include/sys/snd.h): união de s32, s16 e da fila "
                         "SndQueue (u8 e u16), com o resto do último RPC de cada largura; o snd_se.c lê cada RPC pela "
                         "forma dele (a fila, na ordem nativa em PORT_BIG_ENDIAN)"),
    ("gPortMoviePath", None, "caminho do host (BT3_DATA diferente nas duas rodadas): a variável é só o caminho"),
    # PortAdxView (port/src/plat_sndstate.c) = {stat, paused, left, vol, pan[2], path[256]}, 0x118 bytes, 16 jogadores:
    # só o path, nunca os números (revisão da etapa 5)
    ("gPortAdxView", campo(0x118, 0x18, 0x100), "PortAdxView.path: caminho do host (BT3_DATA diferente nas duas rodadas)"),
    # sMc (port/src/plat_mc.c) = {open, mode, pos, path[600]}, 0x264 bytes por arquivo: só o path
    ("sMc", campo(0x264, 0xC, 600), "o path de cada arquivo do cartão: caminho do host (BT3_SAVES diferente nas duas "
                                    "rodadas)"),
]

# As regiões em que as classes SUSPEITAS são esperadas, fora dos blocos com marcas e dos tipados (globais pelo DWARF
# ou pelas declarações, blocos do heap pelo tipo que a alocação pede): (região, {classe: teto}, por quê). O teto é o
# maior número visto nos quatro roteiros do essencial (no fim e em cada tela de menu) com folga, ou o bloco inteiro
# num buffer de bytes; passar dele é diferença. O dono de cada uma pelo campos.py --donos.
CLASSES_CONHECIDAS = [
    ("heap:0x3000", {"igual-sem-inverter": 0x3000 // 4},
     "gProgress->loadPack (Progress_Init, src/battle/view_a_e.c:48): o arquivo da folha da tela de carregamento, um "
     "contêiner BPE (fluxo de bytes); as marcas conferem o arquivo lido na rodada, o resto do buffer são bytes"),
    ("heap:0x6800", {"igual-sem-inverter": 0x6800 // 4},
     "gProgress->loadRes (view_a_e.c:49): o conteúdo descomprimido da folha (pixels, bytes) e o resto do buffer; os "
     "números dele as marcas conferem"),
    ("heap:0x16800", {"igual-sem-inverter": 0x16800 // 4, "2xu16": 64, "u64": 64},
     "faceFile[0] e [1] do CharSel e do TeamSel (menu_c_e.c:700, menu_e_b.c:699): o arquivo do retrato como veio do "
     "disco, um contêiner BPE (fluxo de bytes); o conteúdo convertido mora no faceRes, que as marcas conferem. Etapa "
     "9b: os do tabuleiro do Sim Dragon (SimDay) guardam o arquivo do retrato (as marcas conferem) num buffer maior que "
     "ele (os arquivos de retrato têm de 10.304 a 90.304 bytes; o buffer, 0x16800), e o resto são bytes de antes "
     "(Heap_Alloc não limpa): 10 palavras 2xu16 na tela 22 e 16 u64 na 29, números trocados de um conteúdo que morava "
     "ali antes; o Bpe_Decode lê só o contêiner. Teto 64 de cada"),
    ("heap:0x1c000", {"igual-sem-inverter": (0x1c000 - 69760) // 4},
     "gModeMenu->imageFile (ModeMenu_Init, src/menu/menu_a_d.c:256): o arquivo da imagem do episódio como veio do disco, "
     "um contêiner BPE (fluxo de bytes), lido num buffer fixo maior que ele; as marcas conferem o arquivo, o resto do "
     "buffer são bytes de antes (Heap_Alloc não limpa). Etapa 9a. O teto é o resto depois do menor arquivo de episódio "
     "(00973..01020: 69.760 a 113.872 bytes), e só na tela 7 (SO_NAS_TELAS; revisão da 9a, apertado na 9b)"),
    ("heap:0x20800", {"igual-sem-inverter": (0x20800 - 0x20560) // 4},
     "gModeMenu->imageRes (menu_a_d.c:257): o episódio descomprimido (0x20560 bytes nos 48, conferido pelas marcas) num "
     "buffer de 0x20800; o resto, 0x2A0 bytes depois do conteúdo, são bytes de antes (Heap_Alloc não limpa e o "
     "Bpe_Decode só grava o conteúdo). O teto é esse resto. Etapa 9a. A classe se nomeia pelo tamanho pedido, e 0x20800 "
     "é também o faceRes dos retratos (CharSel menu_c_e.c:702, TeamSel menu_e_b.c:701, as seleções, o tabuleiro e o "
     "ranking do Ultimate Battle), e os 164 retratos descomprimem aos mesmos 0x20560 bytes: o mesmo resto, o mesmo "
     "teto. Só nas telas desses buffers (SO_NAS_TELAS), nunca no fim; os outros donos de 0x20800 (menu_y_b.c, "
     "menu_z_d.c, menu_h_b.c..., da 9c) ficam de fora (revisão da 9a, apertado e estendido na 9b)"),
    ("heap:0x3b800", {"igual-sem-inverter": (0x3B800 - 178928) // 4},
     "stageFile do CharSel e do TeamSel (menu_c_e.c:704, menu_e_b.c:703): a imagem do estágio como veio do disco, um "
     "contêiner BPE (fluxo de bytes), lida num buffer fixo de 0x3B800 bytes maior que ela (File_Request com o teto do "
     "buffer, menu_c_e.c:291); o conteúdo descomprimido mora no stageRes, que as marcas conferem, e o resto do buffer "
     "são bytes de uma imagem anterior maior (Heap_Alloc não limpa e a leitura só grava o arquivo). F5, etapa 3: o "
     "f5_duelo passa pelo estágio 20 (00944, 223.680 bytes) antes do 5 (00929, 192.208): 8.004 palavras na tela 39. O "
     "teto é o buffer menos a menor imagem de estágio (00932, 178.928 bytes), e só nas telas desse buffer (SO_NAS_TELAS)"),
    ("heap:0x68", {"igual-sem-inverter": 8},
     "gBtlChars->unk8 e unkC (BtlChar_AllocAll, btl_char_mgr.c:1287): BtlFlagSoundSet, cujo BtlFlagSound.kind é u8 "
     "(btl_char_flag.h:48; o resto da palavra é enchimento), quatro por conjunto, dois conjuntos"),

]

# (Até a F5, etapa 4, as cores dos efeitos da luta gravadas byte a byte deixavam palavras igual-sem-inverter nos
# buffers de pacotes e na tabela de ordenação, aceitas com teto só depois de uma luta, SO_NA_LUTA, e 48 na tela 70 do
# Shenlong. Corrigidas as gravações (plano/F5/04.md, conferidas pelo cores.py), essas palavras são diferença em
# qualquer tela: nos pacotes, PROIBIDAS_EM_PACOTE; na tabela de ordenação, classe não explicada.)

# As regiões de CLASSES_CONHECIDAS que só valem na memória de certas telas (memoria --tela N), nunca no fim nem noutra
# tela: a classe se nomeia pelo tamanho pedido ao alocador, e outro dono do mesmo tamanho noutra tela (o faceRes dos
# retratos das seleções também pede 0x20800) ganharia a tolerância sem ter o porquê (revisão da 9a, item m6)
SO_NAS_TELAS = {"heap:0x1c000": {7},
                # (o 0x20800 também onde ele guarda um retrato: os 164 retratos descomprimem a 0x20560 bytes, como os
                # episódios, e o resto do buffer é o mesmo; visto na tela 29 depois de uma luta, 157 palavras. Etapa 9b)
                "heap:0x20800": {7, 15, 18, 21, 22, 25, 26, 29, 39, 40, 45},
                # (o stageFile das seleções com estágio: CharSel, TeamSel, CharSel do treino e o EvoZ. F5, etapa 3)
                "heap:0x3b800": {39, 40, 45, 49}}

# Os buffers de imagem alocados e ainda vazios (F4, passo 0 da 9c, pergunta 7 da 9b): o tabuleiro do Sim Dragon aloca
# os buffers de retrato do anúncio da luta ao abrir (o arquivo, faceFile, em 0x16800; o conteúdo, faceRes, em 0x20800),
# e até o anúncio ninguém grava neles nem os lê: o que há dentro são bytes de antes (Heap_Alloc não limpa), outros em
# cada build, e as palavras saem em qualquer classe de troca (visto no fim do roteiro ultimate: 18.917 iguais sem
# inverter num 0x20800, 156 2xu16 num 0x16800). Num bloco em uso desses tamanhos SEM NENHUM conteúdo vivo achado pelas
# marcas (nenhuma linha "marcas ... heap#N" do memdiff; o conteúdo vivo é achado pelo conteúdo da x86, que não depende
# da PPC, e um bloco com ele é conferido como sempre, por CLASSES_CONHECIDAS), as classes SUSPEITAS valem até o bloco
# inteiro (o tamanho pedido / 4 palavras, somadas), em qualquer tela. A palavra "diferente" continua sendo trecho a
# explicar, e um bloco de outro tamanho não entra. A memória diz quantos bytes cada bloco teve aceitos por esta classe.
BUFFER_IMAGEM_VAZIO = {"heap:0x16800", "heap:0x20800"}

# Os dois buffers de pacotes da GPU (Dma_InitBuffers, 0x100000 bytes cada): o pacote de sprite pronto
# (GfxPostSpritePkt, src/sys/gfxm_a.c, 0x60 bytes, alinhado a 16) é um local copiado inteiro para o pacote
# (StgPanBlur_DrawView), com uv0.pad (+0x3C), uv1.pad (+0x4C) e nop (+0x58, 8 bytes) nunca iniciados: lixo da pilha,
# outro em cada build, em bits que o GS ignora. Só valem trechos "diferentes" com a forma desses campos (o memdiff
# junta palavras a até 16 bytes): começando em 12 mod 16 (uv0.pad, uv1.pad, a metade alta do nop) com 4, 0x14 ou 0x24
# bytes (até o fim do uv1.pad ou do nop), ou em 8 mod 16 (o nop) com 4 ou 8; e nenhuma palavra das classes de troca de
# ordem de um pacote (decisão 19).
PACOTE_GPU = "heap:0x100000"
FORMAS_GPU = {12: (4, 0x14, 0x24), 8: (4, 8)}
PROIBIDAS_EM_PACOTE = ("u64", "u64-com-zero", "2xu16", "misto", "float-proximo", "igual-sem-inverter")
TETO_TRECHOS_GPU = 64   # trechos por buffer (o maior visto: 22)
TETO_DIFERENTES_GPU = 160  # palavras "diferente" por buffer (o maior visto: 88)


# As telas de menu do caminho essencial e da História (etapa 9a) em que a memória se compara no último vblank
# (roteiros.sh, vblanks_mem), com o conteúdo convertido em tempo de jogo que tem de estar vivo e conforme ali (o nome do
# conteúdo pela classe(): o pacote e a seção, ou a faixa). Sem isto, a memória no fim da luta não via nenhuma conversão
# da etapa 5b (revisão da etapa 5).
TELAS_MEM = {
    6: ["460 s1"],                                  # HistSel (menu_hist_sagas)
    7: ["460 s2", "saga", "episodio"],              # ModeMenu (menu_hist_lista, menu_saga, menu_texfile)
    8: ["460 s3", "saga", "fundo_resultado"],       # HistResult (menu_hist_resultado, menu_saga, menu_hist_fundo)
    9: ["460 s2", "saga"],                          # HistOutro (menu_hist_lista, menu_saga)
    10: ["460 s4"],                                 # HistSave (menu_hist_save)
    38: ["448 s1"],                                 # DuelMenu (menu_duelo)
    39: ["448 s2", "retrato", "estagio"],           # CharSel (menu_selecao, menu_texfile, menu_fundo)
    40: ["448 s2", "retrato", "estagio"],           # TeamSel
    44: ["461 s1", "pagina_treino"],                # Train (menu_treino, menu_texfile)
    45: ["461 s2", "retrato", "estagio"],           # CharSel do treino
    33: ["450 s1", "convite"],                   # TourMenu com o convite inicial
    34: ["450 s2", "fundo_torneio", "retrato"],   # EntrySel com o cursor atualizado
    35: ["chave", "fundo_torneio", "retrato"],    # Bracket, inclusive na volta da luta
    48: ["452 s1"],                                 # EvoTop, incluindo o diálogo do DcSave
    49: ["452 s3", "retrato", "estagio"],           # EvoZ, retrato e fundo 959
    50: ["452 s2"],                                 # Shop
    53: ["459 s1"],                                 # DcMenu, incluindo o diálogo do DcSave (menus-dc.md)
    54: ["459 s3", "retrato"],                      # DcPass, com o retrato da senha aceita
    55: ["459 s2", "retrato"],                      # DcList, com o retrato do registro
    56: ["459 s4"],                                 # ReplayMenu
    60: ["463 s1", "retrato"],                      # Referência, lista e detalhes
    600: ["463 s1", "retrato"],                     # Referência com o modelo 3D (ChrView) aberto; o modelo: TELAS_MEM_ARQUIVOS
    70: ["472 s2"],                                 # Shenlong, lista de desejos
    71: ["472 s2", "mcflow"],                       # ShenSave, diálogo e cartão
    62: ["453 s1"],                                 # Option (menu_opcoes)
    # o Ultimate Battle (etapa 9b, menus-ub.md): o pacote 00451 por seção, o tabuleiro, o ranking e os cursos inteiros;
    # nas seleções, o retrato do cursor (os retratos do tabuleiro e do ranking só existem no anúncio da luta)
    13: ["451 s1"],                                 # UbMenu (menu_ub_menu)
    14: ["451 s2"],                                 # MisSel (menu_ub_selecao)
    15: ["451 s4", "retrato"],                      # SoloSel ou UbTeamSel da Missão (menu_ubsel, menu_texfile)
    16: ["451 s3"],                                 # MisResult (menu_ub_resultado)
    17: ["451 s2"],                                 # SurvSel
    18: ["451 s4", "retrato"],                      # SoloSel da Sobrevivência
    19: ["451 s3"],                                 # SurvResult
    20: ["451 s5"],                                 # SimTop (menu_sim_inicio)
    21: ["451 s4", "retrato"],                      # SoloSel do Sim Dragon
    22: ["sim_dia"],                                # SimDay (menu_sim_dia)
    23: ["451 s3"],                                 # SimResult
    24: ["451 s6"],                                 # DiscFusion (menu_discfusion)
    25: ["451 s4", "retrato"],                      # SoloSel do ranking
    26: ["ub_ranking"],                             # UbRank (menu_ub_ranking)
    27: ["451 s3"],                                 # UbResult do ranking
    28: ["ub_cursos"],                              # UbzSel (menu_ub_cursos)
    29: ["451 s4", "retrato"],                      # SoloSel dos cursos
    30: ["451 s3"],                                 # UbResult dos cursos
}

# (F5, etapa 9) os arquivos inteiros (não BPE) que uma tela tem de ter vivos e conformes na memória, além dos
# conteúdos de TELAS_MEM: na tela 600 o modelo que o visualizador abriu, o Goku (Early) no traje 0 (ChrView_GetModelFile:
# 0x590 + chara * 10 + traje, índice na partição 1 menos um: 01423). Um bloco do heap com o conteúdo do arquivo, achado
# pela x86, e cada número dele conforme na PPC (as marcas do conv_tool): sem bloco não prova o modelo carregado.
TELAS_MEM_ARQUIVOS = {600: ["pzs3us1_01423.bin"]}

# (F5, etapa 3) um conteúdo de TELAS_MEM que um roteiro dispensa numa tela por nunca o carregar. O f5_treino entra no
# Train (tela 44) e vai direto ao treino livre, sem abrir aula: nenhuma página (pagina_treino, 01025 a 01422) é lida na
# rodada inteira, e quem prova as páginas na tela 44 é o roteiro treino (plano/F5/03.md, conferência final). Só vale com
# --roteiro e --lidos (o lidos.txt da rodada) e sem nenhum arquivo do conteúdo lido nela: lido, a regra volta a ser a
# de TELAS_MEM.
TELAS_MEM_SEM = {("f5_treino", 44): {"pagina_treino"}}


def vivos_conformes(linhas, dados):
    """{classe: [nomes]} dos conteúdos descomprimidos (#bpe) com bloco vivo e conforme nas linhas "marcas heap#N
    NOME.marcas: conforme N, fora-do-formato 0" do memdiff"""
    out = collections.defaultdict(list)
    # (um bloco com o mesmo conteúdo e as mesmas marcas de mais de um arquivo, memdiff.py "marcas iguais": vale por todos)
    iguais = {}
    for l in linhas:
        m = re.match(r"marcas iguais: (heap#\d+) = (.*) \(o mesmo conteúdo e as mesmas marcas\)$", l)
        if m:
            iguais[m.group(1)] = [n[:-len(".marcas")] for n in m.group(2).split(", ")]
    for l in linhas:
        m = re.match(r"marcas (heap#\d+) (\S+)\.marcas: conforme (\d+), fora-do-formato 0$", l)
        if not m or int(m.group(3)) == 0:
            continue
        for nome in iguais.get(m.group(1), [m.group(2)]):
            if not nome.endswith("#bpe"):
                continue
            rel = nome.replace("_", "/", 1)
            c = classe(rel, dados)
            if c is not None:
                out[c].append(rel)
    return out


def chave_regiao(nome, estado):
    """a chave de uma região do memdiff: "heap:0xPEDIDO" para um bloco do heap em uso, o nome para o resto"""
    m = re.search(r"pedido (0x[0-9a-f]+)", estado or "")
    return f"heap:{m.group(1)}" if nome.startswith("heap#") and m else nome


# As telas cujo trabalho é uma variável local da função Run (na pilha do host): Flash_Create grava o endereço do filme
# (&trabalho.flash[i]) em FlashTl.owner, na raiz (bloco de 0x18) e no +0xCC de cada FlashClip (0xE4 bytes cada); e
# TextBox_AttachLine (src/battle/view_b.c:228) grava &caixa->draw, uma caixa de texto do mesmo trabalho, em
# FlashClip.overArg (+0xC8). Endereços nativos da pilha, outros em cada build, fora da faixa de imagem e heap que o
# memdiff reconhece como ponteiro do port. Por tela: a função Init, o arquivo, a função Run, os tamanhos exatos dos
# blocos de clips e se a tela liga caixas de texto (o overArg). O EvoTop é da 9c-1 (menus-evo.md); DcMenu, DcPass e
# DcList, da 9c-2 (menus-dc.md, com os valores dos dumps: um owner por filme e o overArg a passos de 0x8C, à mesma
# distância do owner nas duas builds). O ReplayMenu aloca o trabalho no heap e não entra.
OWNER_NA_PILHA = {
    48: ("EvoTop_Init", "menu_w_c.c", "EvoTop_Run", {0x1008}, False),
    53: ("DcMenu_Init", "menu_z_c.c", "DcMenu_Run", {0x11d0}, False),
    54: ("DcPass_Init", "menu_z_d.c", "DcPass_Run", {0x8a0c, 0x42cc}, True),
    55: ("DcList_Init", "menu_y_b.c", "DcList_Run", {0x4ad0, 0x3738}, True),
}


def conhecida(regiao, desl, tam, tela=None, estado=""):
    # Tag Team: 14 bancos ampliam o gerente. Só o ponteiro iopBuf deste dono,
    # com quatro bytes exatos, pode variar por alocação no host.
    if (regiao == "heap:0x470" and desl == 0x428 and tam == 4 and
            re.search(r", SndMgr de Snd_Init@snd\.c:\d+ <", estado)):
        return "SndMgr.iopBuf: ponteiro sceSifAllocIopHeap do host, fora da memória do jogo"
    # (C3, o +0x28f4 do BtlMgrChr) O w do Vec4 savedRot do lutador (fighter + 0x12BC, include/battle/btl_char_ctl.h): o
    # BtlActSwitch_SaveEntryPlacement monta `rot` na pilha com x, y e z e passa por BtlChar_SetSavedPlacement, que copia
    # o Vec4 inteiro (Vec4_Copy), então o w é lixo de pilha, outro em cada build. Visto no gdb da x86 (watch no
    # endereço: o único escritor é esse Vec4_Copy, w = 0x31 na x86 e um ponteiro de heap na PPC). Só x, y e z são lidos
    # (BtlChar_Place usa rot->y, e nenhum código lê o w de uma rotação de lutador: grep de rot.w e rot->w só acha
    # gravações). Só esses quatro bytes, no roster (BtlMgrChr de BtlChar_AllocAll, um bloco de n * 0x1600): nem outro
    # campo, nem outro dono do mesmo tamanho.
    m = re.fullmatch(r"heap:0x([0-9a-f]+)", regiao)
    if (m is not None and int(m.group(1), 16) % 0x1600 == 0 and tam == 4 and desl % 0x1600 == 0x12BC and
            re.search(r", BtlMgrChr \(de gBtlChars->chars\) de BtlChar_AllocAll@", estado)):
        return "BtlMgrChr.savedRot.w: lixo de pilha copiado por Vec4_Copy (BtlChar_SetSavedPlacement), nunca lido"
    # Só esses ponteiros de 4 bytes (o owner; e o overArg com o owner ao lado, 8 bytes, nas telas com caixas de
    # texto), na tela da tabela, com o tipo e a cadeia de alocação conferidos por --donos. Nem slots/frames, nem os
    # números vizinhos, nem outro dono do mesmo tamanho recebem a explicação.
    if tela in OWNER_NA_PILHA:
        init, arq, run, clips, caixas = OWNER_NA_PILHA[tela]
        raiz = (tam == 4 and regiao == "heap:0x18" and desl == 0 and
                re.search(rf", FlashTl de Flash_Create@\S+ < {init}@{re.escape(arq)}:\d+ < {run}@", estado))
        m = re.fullmatch(r"heap:0x([0-9a-f]+)", regiao)
        no_clip = (m is not None and int(m.group(1), 16) in clips and 0 <= desl and desl + tam <= int(m.group(1), 16) and
                   re.search(rf", FlashClip de FlashClipList_Init@\S+ < Flash_Create@\S+ < {init}@{re.escape(arq)}:\d+",
                             estado))
        campo = desl % 0xe4 if no_clip else None
        if raiz or (no_clip and tam == 4 and campo == 0xcc):
            return f"FlashTl.owner: &{run}.trabalho.flash[i], ponteiro para a pilha do host"
        if no_clip and caixas and ((tam == 4 and campo == 0xc8) or (tam == 8 and campo == 0xc8)):
            return f"FlashClip.overArg (e owner): caixa de texto e filme do trabalho local de {run}, pilha do host"
    for r, d, porque in DIFERENTES_CONHECIDAS:
        if r != regiao:
            continue
        if d is None or d == desl:
            return porque
        if isinstance(d, tuple) and d[0] == "campo":
            _, passo, ini, n = d
            if ini <= desl % passo and desl % passo + tam <= ini + n:
                return porque
    return None


def classes_da_linha(texto):
    return {k: int(v) for k, v in re.findall(r"([a-z0-9-]+) (\d+)", texto)}


def memoria(caminho, pre="", tela=None, dados="gamedata", tela_fim=None, roteiro=None, lidos=None):
    p = pathlib.Path(caminho)
    if not p.exists():
        print(f"{pre}DIFERENÇA: memória: sem {caminho} (a PPC não chegou ao vblank do dump?)")
        return False
    linhas = p.read_text(errors="replace").splitlines()
    pacotes_gpu = {m.group(1): int(m.group(2), 16) for l in linhas if
                   (m := re.fullmatch(r'pacote DMA validado: (heap#\d+) capacidade (0x[0-9a-f]+)', l))}
    retratos_bracket = {m[1]: m[2] for l in linhas if (m := re.fullmatch(
        r'cauda retrato Bracket validada: (heap#\d+) (pzs3us1_\d{5}\.bin@0x0#bpe\.marcas) '
        r'\[0x20560,0x20800\)', l))}
    ok = True
    if "contexto vivo: ok" not in linhas:
        print(f"{pre}DIFERENÇA: memória sem contexto vivo validado")
        ok = False
    saida = next((l for l in linhas if l.startswith("memdiff saiu com ")), None)
    if saida != "memdiff saiu com 0":
        print(f"{pre}DIFERENÇA: memória: {saida or 'o memdiff não terminou'}")
        ok = False
    heap = next((l for l in linhas if l.startswith("heap: ") and " blocos na x86" in l), None)
    if heap is None or not heap.endswith(", 0 em lugar ou tamanho diferente"):
        print(f"{pre}DIFERENÇA: memória: {heap or 'sem a linha do heap'}")
        ok = False
    else:
        print(f"{pre}memória: {heap[6:]}")
    for l in linhas:
        if l.startswith(("marcas ambíguas", "marcas iguais", "--marcas-vivas", "--marcas-tam", "livres:", "--tipos:",
                         "--donos:", "aliases CharRef:", "não inicializado:", "ponteiros Shen:",
                         "restos antecipados:", "restos ambíguos:", "restos:", "referências antecipadas:",
                         "cauda retrato Bracket validada:")):
            print(f"{pre}  {l}")
    if not any(l.startswith("--tipos: ") for l in linhas):
        print(f"{pre}DIFERENÇA: memória: o memdiff sem --tipos (as globais sem o tipo)")
        ok = False
    if not any(l.startswith("--donos: ") for l in linhas):
        print(f"{pre}DIFERENÇA: memória: o memdiff sem --donos (os blocos do heap sem o tipo pedido)")
        ok = False
    marcas = [l for l in linhas if l.startswith("marcas heap")]
    fora = [l for l in marcas if not l.endswith("fora-do-formato 0")]
    if not marcas:
        print(f"{pre}DIFERENÇA: memória: nenhum bloco vivo com arquivo ou conteúdo convertido achado")
        ok = False
    conf = sum(int(re.search(r"conforme (\d+)", l).group(1)) for l in marcas)
    # (F7) as linhas da cauda de um buffer fixo reaproveitado (memdiff.py BUFFERS_FIXOS) julgam-se como as outras, mas
    # não são um bloco a mais
    caudas = [l for l in marcas if re.match(r"marcas heap#\d+ (cauda|resto) ", l)]
    print(f"{pre}  {len(marcas) - len(caudas)} blocos com arquivo ou conteúdo convertido, {conf} números e bytes conformes")
    for l in caudas:
        print(f"{pre}  buffer fixo reaproveitado: {l[7:]}")
    for l in fora:
        print(f"{pre}DIFERENÇA: memória: {l}")
        ok = False
    if tela is not None and str(tela).startswith("ponto_"):
        # (F5, etapa 5) o contexto vivo já conferiu tipos, donos e vida útil do ponto da luta.
        print(f"{pre}  {tela}: memória comparada por tipo, dono e vida útil no contexto vivo")
    elif tela is not None and not str(tela).isdigit():
        # um passo "marca memoria CONTEÚDO" (vblanks_mem): aquele conteúdo vivo e conforme
        rel = str(tela).replace("_", "/", 1)
        if any(re.match(r"marcas heap#\d+ " + re.escape(str(tela)) + r"\.marcas: conforme [1-9]\d*, fora-do-formato 0$", l)
               for l in linhas):
            print(f"{pre}  {rel} vivo e conforme")
        else:
            print(f"{pre}DIFERENÇA: memória: {rel} sem bloco vivo e conforme no vblank da marca")
            ok = False
    elif tela is not None:
        tela = int(tela)
        if tela not in TELAS_MEM:
            print(f"{pre}DIFERENÇA: memória: tela {tela} fora de TELAS_MEM")
            return False
        vivos = vivos_conformes(linhas, dados)
        sem = TELAS_MEM_SEM.get((roteiro, tela), set())
        lidas = set()
        if sem and lidos is not None:
            lidas = {classe(n, dados) for n in pathlib.Path(lidos).read_text().split()}
        for c in TELAS_MEM[tela]:
            if c in sem and lidos is not None and c not in lidas:
                print(f"{pre}  tela {tela}: {c} nunca lido no {roteiro} (TELAS_MEM_SEM)")
            elif c in vivos:
                print(f"{pre}  tela {tela}: {c} vivo e conforme ({', '.join(sorted(vivos[c]))})")
            else:
                print(f"{pre}DIFERENÇA: memória: tela {tela} sem o conteúdo {c} vivo e conforme (sem bloco não prova "
                      "a conversão)")
                ok = False
    if tela is not None and str(tela).isdigit():
        # (F5, etapa 9) os arquivos inteiros da tela: o bloco vivo com o conteúdo, conforme e sem nada fora do formato
        for nome in TELAS_MEM_ARQUIVOS.get(int(tela), []):
            if any(re.match(r"marcas heap#\d+ " + re.escape(nome) + r"\.marcas: conforme [1-9]\d*, fora-do-formato 0$", l)
                   for l in linhas):
                print(f"{pre}  tela {tela}: {nome} vivo e conforme")
            else:
                print(f"{pre}DIFERENÇA: memória: tela {tela} sem o arquivo {nome} vivo e conforme (o modelo não "
                      "está carregado, ou a conversão diverge)")
                ok = False
    # os blocos com algum conteúdo vivo achado pelas marcas (qualquer linha de marcas que nomeie o bloco: conferido,
    # pelo tamanho, iguais ou ambíguo), que BUFFER_IMAGEM_VAZIO nunca cobre
    com_marcas = {b for l in linhas if l.startswith("marcas") for b in re.findall(r"\bheap#\d+\b", l)}
    vazios = []  # (região, chave, {classe: palavras}) aceitas por BUFFER_IMAGEM_VAZIO
    for l in linhas:
        if l.startswith("captura RGB24 "):
            print(f"{pre}  {l}")
            if not l.endswith("fora-do-formato 0"):
                ok = False
    # região a região: as classes suspeitas contra CLASSES_CONHECIDAS, e os trechos um a um contra a lista
    regiao, chave_r, esperados, vistos = None, None, 0, 0
    estado = ""
    explicados, suspeitas, somadas = collections.Counter(), collections.Counter(), collections.Counter()

    def fecha():
        nonlocal ok
        if regiao is not None and vistos != esperados:
            print(f"{pre}DIFERENÇA: memória: {regiao} com {esperados} trechos e {vistos} listados (aumente o --max)")
            ok = False
    for l in linhas:
        m = re.match(r"região (\S+?)(?: \((.*?)\))? x86 \S+ ppc \S+ \(\+[0-9a-f]+\): (.*); (\d+) trechos a olhar$", l)
        if m:
            fecha()
            regiao, esperados, vistos = m.group(1), int(m.group(4)), 0
            estado = m.group(2) or ""
            chave_r = chave_regiao(regiao, m.group(2))
            if regiao in pacotes_gpu and chave_r != f'heap:{pacotes_gpu[regiao]:#x}':
                print(f"{pre}DIFERENÇA: memória: {regiao} com capacidade DMA diferente do pedido")
                ok = False
            # (num bloco do heap, o deslocamento dos trechos conta do começo dos dados, HeapBlock.data: o enchimento de
            # alinhamento entre o cabeçalho e os dados muda de um bloco para outro)
            md0 = re.search(r"dados \+(0x[0-9a-f]+)", m.group(2) or "")
            dados0 = int(md0.group(1), 16) if md0 else 0
            cl = classes_da_linha(m.group(3))
            for c in SUSPEITAS:
                somadas[c] += cl.get(c, 0)
            if chave_r == PACOTE_GPU or regiao in pacotes_gpu:
                ruins = [c for c in PROIBIDAS_EM_PACOTE if cl.get(c)]
                if ruins:
                    print(f"{pre}DIFERENÇA: memória: {regiao} (pacotes da GPU) com palavras {', '.join(ruins)}: "
                          "troca de ordem num pacote, não lixo")
                    ok = False
                if esperados > TETO_TRECHOS_GPU or cl.get("diferente", 0) > TETO_DIFERENTES_GPU:
                    print(f"{pre}DIFERENÇA: memória: {regiao} (pacotes da GPU) com {esperados} trechos e "
                          f"{cl.get('diferente', 0)} palavras diferentes (tetos {TETO_TRECHOS_GPU} e "
                          f"{TETO_DIFERENTES_GPU})")
                    ok = False
            if chave_r in BUFFER_IMAGEM_VAZIO and regiao not in com_marcas:
                # (um buffer de imagem alocado e sem conteúdo vivo: as classes suspeitas até o bloco inteiro)
                aceitas = {c: cl[c] for c in SUSPEITAS if cl.get(c)}
                teto = int(chave_r[5:], 16) // 4
                if sum(aceitas.values()) > teto:
                    print(f"{pre}DIFERENÇA: memória: {regiao} ({chave_r}, buffer de imagem sem conteúdo vivo) com "
                          f"{sum(aceitas.values())} palavras de classes suspeitas, acima do bloco inteiro ({teto})")
                    ok = False
                elif aceitas:
                    vazios.append((regiao, chave_r, aceitas))
                continue
            for c in SUSPEITAS:
                n = cl.get(c, 0)
                if not n or ((chave_r == PACOTE_GPU or regiao in pacotes_gpu) and c in PROIBIDAS_EM_PACOTE):
                    continue  # (nos pacotes da GPU as proibidas já são diferença, acima)
                teto = next((t[c] for r, t, _ in CLASSES_CONHECIDAS if r == chave_r and c in t), None)
                # (no fim, a tela em que o roteiro termina: o historia_novo acaba na lista de episódios, tela 7)
                t_cl = tela if tela is not None else tela_fim
                fora_da_tela = chave_r in SO_NAS_TELAS and not (t_cl is not None and str(t_cl).isdigit() and
                                                                  int(t_cl) in SO_NAS_TELAS[chave_r])
                # Sem ampliar SO_NAS_TELAS: só o retrato apontado pela chave viva,
                # com todo o conteúdo marcado conforme e o mesmo teto da cauda.
                if (str(t_cl) == '35' and chave_r == 'heap:0x20800' and c == 'igual-sem-inverter' and
                        regiao in retratos_bracket and
                        any(re.fullmatch(r'marcas '+re.escape(regiao+' '+retratos_bracket[regiao])+
                                         r': conforme [1-9]\d*, fora-do-formato 0', l) for l in linhas)):
                    fora_da_tela = False
                if fora_da_tela:
                    teto = None  # (só nas telas de SO_NAS_TELAS)
                if teto is None or n > teto:
                    print(f"{pre}DIFERENÇA: memória: {regiao} ({chave_r}) com {n} palavras {c}" +
                          (f", acima do teto {teto}" if teto is not None else
                           f", fora das telas {sorted(SO_NAS_TELAS[chave_r])} (SO_NAS_TELAS)" if fora_da_tela else
                           ", classe não explicada ali (CLASSES_CONHECIDAS)"))
                    ok = False
                else:
                    suspeitas[c] += n
            continue
        m = re.match(r"  ([0-9a-f]{8}) \+([0-9a-f]+)\s+\((\S+?)\+0x([0-9a-f]+)\)", l)
        if m and regiao is not None:
            vistos += 1
            ender, tam, d = int(m.group(1), 16), int(m.group(2), 16), int(m.group(4), 16)
            if chave_r == PACOTE_GPU or regiao in pacotes_gpu:
                if tam in FORMAS_GPU.get(ender % 16, ()):
                    explicados["pacotes da GPU"] += 1
                else:
                    print(f"{pre}DIFERENÇA: memória: {regiao}+0x{d:x} (+0x{tam:x} bytes, endereço {ender % 16} mod 16) "
                          "nos pacotes da GPU fora da forma de uv0.pad, uv1.pad e nop")
                    ok = False
                continue
            porque = conhecida(chave_r, d - dados0, tam, tela, estado)
            if porque is None:
                print(f"{pre}DIFERENÇA: memória: {regiao}+0x{d:x} ({chave_r}" +
                      (f", dados+0x{d - dados0:x}" if dados0 else "") + f", +0x{tam:x} bytes) diferente e não explicado")
                ok = False
            else:
                explicados[chave_r] += 1
            continue
        if m is None and re.match(r"  [0-9a-f]{8} \+", l) and regiao is not None:
            vistos += 1
            print(f"{pre}DIFERENÇA: memória: trecho sem nome em {regiao}: {l.strip()}")
            ok = False
    fecha()
    tot = next((l for l in linhas if l.startswith("total: ")), "")
    print(f"{pre}  palavras: {tot[7:]}")
    total = classes_da_linha(tot[7:])
    for c in SUSPEITAS:
        if total.get(c, 0) != somadas[c]:
            print(f"{pre}DIFERENÇA: memória: {total.get(c, 0)} palavras {c} no total e {somadas[c]} nas regiões "
                  "listadas (palavra suspeita fora de uma linha de região)")
            ok = False
    if explicados:
        print(f"{pre}  trechos diferentes explicados (campos conhecidos e pacotes da GPU): " +
              ", ".join(f"{r} {n}" for r, n in sorted(explicados.items())))
    if suspeitas:
        print(f"{pre}  classes suspeitas explicadas (CLASSES_CONHECIDAS): " +
              ", ".join(f"{c} {n}" for c, n in sorted(suspeitas.items())))
    for r, ch, aceitas in vazios:
        n = sum(aceitas.values())
        print(f"{pre}  buffer de imagem sem conteúdo vivo (BUFFER_IMAGEM_VAZIO): {r} ({ch}), {n * 4} bytes aceitos de "
              f"{int(ch[5:], 16)} (" + ", ".join(f"{c} {v}" for c, v in sorted(aceitas.items())) + ")")
    return ok


def semmapa(a):
    ppc, x86, gdb = a.arqs[:3]
    saida = pathlib.Path(ppc).read_text(errors="replace").splitlines()
    tp, tx = telas(ppc), telas(x86)
    lp, lx = leu(ppc), leu(gdb)
    fim = any(re.match(r"roteiro: \S+ fim vblank", l) for l in tp)
    bloqueio = None
    for l in saida:
        for r in BLOQUEIO:
            m = r.search(l)
            if m and bloqueio is None:
                bloqueio = (m.group(1), m.group(2) if r.groups > 1 else "Bpe_Decode (arquivo sem conversor)")
    ok = True
    if not lx:
        print("  DIFERENÇA: a x86 sob o gdb não tem linhas LEU (o unpack.gdb mudou?)")
        ok = False
    if not lp:
        print("  DIFERENÇA: a PPC sem linhas LEU (sem BT3_LEU=1, ou a build sem o inverter.c)")
        ok = False
    ultima = next((l for l in reversed(tp) if l.startswith("tela ")), "nenhuma tela")
    if fim and bloqueio is None:
        print(f"ppc sem mapa: chegou ao fim do roteiro ({ultima})")
        if tp != tx:
            if comeco(tp, tx, "rastro (telas, mcflow, esperas)"):
                print(f"  DIFERENÇA: rastro com {len(tp)} linhas, a x86 com {len(tx)}")
            ok = False
        else:
            print(f"  rastro igual ao da x86 ({len(tp)} linhas)")
        if lp != lx:
            if comeco(lp, lx, "arquivos lidos (LEU)"):
                print(f"  DIFERENÇA: {len(lp)} leituras, a x86 {len(lx)}")
            ok = False
        else:
            print(f"  arquivos lidos iguais aos da x86 ({len(lp)} leituras)")
        if a.hash:
            luta_x = any(" hp " in l for l in pathlib.Path(a.hash[0]).read_text(errors="replace").splitlines())
            if luta_x:
                r = subprocess.run([sys.executable, str(ROOT / "port/x360/tools/compara.py"), a.hash[0], a.hash[1],
                                    "--big"], capture_output=True, text=True)
                print("  luta (BT3_HASH): " + r.stdout.strip().replace("\n", "\n  "))
                ok &= r.returncode == 0
            else:
                print("  luta (BT3_HASH): o roteiro não chega à luta")
        # o quarto item do critério (plano/F4/05.md): a memória no último vblank antes do fim, campo a campo pelas
        # marcas de cada arquivo e conteúdo vivo
        if not a.mem:
            print("  FALTA: a memória no fim (--mem, a saída do memdiff.py): sem ela a rodada inteira não está provada")
            ok = False
        else:
            fim_t = [l.split()[1] for l in tx if l.startswith("tela ")]
            ok &= memoria(a.mem, "  ", tela_fim=fim_t[-1] if fim_t and fim_t[-1].isdigit() else None)
    elif bloqueio is not None:
        print(f"ppc sem mapa: próximo bloqueio {bloqueio[0]} (o conteúdo cru até o {bloqueio[1]}); "
              f"última {ultima}")
        if comeco(tp, tx, "rastro (telas, mcflow, esperas)"):
            print(f"  rastro igual ao começo do da x86 ({len(tp)} de {len(tx)} linhas)")
        else:
            ok = False
        if comeco(lp, lx, "arquivos lidos (LEU)"):
            print(f"  arquivos lidos iguais ao começo dos da x86 ({len(lp)} de {len(lx)} leituras)")
        else:
            ok = False
        if bloqueio[0] not in {f for _, f in lista_unpacks().values()}:
            print(f"  DIFERENÇA: {bloqueio[0]} não é uma função que chama Sprite_Unpack (unpacks.py)")
            ok = False
        print("  luta (BT3_HASH) e memória no fim: não alcançadas (bloqueio)")
    else:
        print(f"ppc sem mapa: parou sem chegar ao fim nem a um bloqueio nomeado; última {ultima}")
        for l in saida[-200:]:
            if l.startswith(("conv:", "inverter:", "roteiro: FALHA", "gancho", "qemu:")) or "Sprite_Unpack" in l:
                print(f"  {l[:300]}")
        ok = False
    print("igual à x86" if ok else "DIFERENTE da x86")
    return 0 if ok else 1


# As imagens das telas (F4, etapa 6; port/x360/headless/imagens.c, roteiros.sh com IMG=1): o rasterizador de software
# da x86 e o da PPC sem mapa no mesmo momento de cada tela, ancorado numa linha do rastro (não num vblank), e as
# imagens comparadas byte a byte. As telas de menu do essencial e da História (o menu principal e as de TELAS_MEM): logo depois de
# entrar (ENTRADA quadros depois da troca, com o fade de entrada acabado) e o último quadro antes da troca seguinte (a
# tela no estado final: personagens e estágio escolhidos; SAIDA quadros antes, fora do fade de saída); a carga
# antes da luta; a luta (LUTA quadros depois de começar, só com IMG=luta); e cada "marca" do
# roteiro (os retratos 923 e 921 vivos, as páginas do Treino, salvo e carregado), cada "ok som" (a opção mudada) e
# cada pergunta do cartão ("ok mcflow 12" e "ok mcflow 2", PERGUNTA quadros depois, com o diálogo aberto).
TELAS_IMG = {4, 33, 34, 35, 38, 39, 40, 44, 45, 48, 49, 50, 53, 54, 55, 56, 60, 71, 62, 6, 7, 8, 9, 10} | set(range(13, 31))  # (o essencial, a História da 9a e o
# Ultimate Battle da 9b)
# (F5, etapa 9) e a tela 600, a Referência com o modelo 3D aberto (ChrView; o rastro do roteiro.c, o modelo na carga e na
# tela). Não é um modo do jogo: o roteiro.c a dá no lugar do 60 enquanto CharRef.state é a carga do modelo ou o modelo.
TELAS_IMG.add(600)
ENTRADA, SAIDA, LUTA, PERGUNTA, CARGA = 100, 100, 50, 40, 60
# (F7, etapa 4) cada carga de personagem do "rastreia elenco" ("elenco carga lado L ..."): o modelo novo na tela,
# ELENCO quadros depois da carga concluída
ELENCO = 12


def eventos_rastro(caminho):
    """[(quadro, texto)] das linhas do rastro com vblank e quadro: o texto é o da linha antes do " vblank ", sem o
    "roteiro: arquivo:linha " (o mesmo que o imagens.c compara com a âncora)"""
    out = []
    for l in pathlib.Path(caminho).read_text().splitlines():
        m = re.match(r"(?:roteiro: \S+ )?(.*?) vblank \d+ quadro (\d+)$", l)
        if m:
            out.append((int(m.group(2)), m.group(1)))
    return out


def quadro_esperado(eventos, n, anc):
    """o quadro do roteiro da imagem ancorada em anc ("TEXTO" ou "TEXTO#K") n quadros depois, pelo rastro"""
    texto, _, k = anc.partition("#")
    vistas = [q for q, t in eventos if t == texto]
    k = int(k) if k else 1
    return vistas[k - 1] + n if len(vistas) >= k else None


def lista_imagens(caminho, luta=False):
    """[(nome, n, âncora)] do rastro de referência (um arquivo de "telas"): a âncora é o texto da linha antes do
    " vblank " (com "#K" a K-ésima vez), n os quadros do roteiro depois dela. A luta só com luta=True (IMG=luta): diferente até
    a F5, etapa 4 (a cor dos vértices dos efeitos byte a byte, plano/F4/06.md), idêntica desde então (plano/F5/04.md)"""
    out, vezes = [], collections.Counter()
    eventos = eventos_rastro(caminho)  # (quadro, texto da âncora sem o #K)
    telas_vistas = [(q, t) for q, t in eventos if t.startswith("tela ")]
    for i, (q, t) in enumerate(eventos):
        vezes[t] += 1
        anc = t if vezes[t] == 1 else f"{t}#{vezes[t]}"
        rotulo = re.sub(r"[^0-9A-Za-z]+", "_", anc).strip("_")
        if t.startswith("tela "):
            x = t.split()[1]
            if x == "luta":
                # (a segunda luta do roteiro é luta_2: com o mesmo nome a captura dela sobrescrevia a da primeira, e o
                # Disc Fusion da F6 tinha 26 PPM iguais com a âncora da primeira luta recusada)
                if luta:
                    out.append(("luta" if vezes[t] == 1 else f"luta_{vezes[t]}", LUTA, anc))
                continue
            if x == "carga":
                # (a tela de carregamento antes da luta, 2D: a imagem dela, CARGA quadros depois de entrar)
                out.append((f"{rotulo}_entrada", CARGA, anc))
                continue
            if not (x.isdigit() and int(x) in TELAS_IMG):
                continue
            seguinte = next((qq for qq, tt in telas_vistas if qq > q), None)
            if seguinte is None:
                # (a última tela do roteiro, até o fim: o menu principal das Opções)
                fim = next((qq for qq, tt in eventos if tt == "fim" and qq > q), None)
                if fim is not None:
                    out.append((f"{rotulo}_entrada", min(ENTRADA, fim - q - 1), anc))
                continue
            if seguinte - q > ENTRADA:
                out.append((f"{rotulo}_entrada", ENTRADA, anc))
            # (SAIDA quadros antes da troca seguinte: as últimas dezenas de quadros são o fade de saída, até o preto;
            # numa visita curta, como a primeira do menu principal, a entrada já é a tela inteira)
            if seguinte - q - SAIDA > ENTRADA + 30:
                out.append((f"{rotulo}_saida", seguinte - q - SAIDA, anc))
        elif t.startswith("marca ") or t.startswith("ok som "):
            out.append((rotulo, 0, anc))
        elif t.startswith("carga lado "):
            out.append((rotulo, ELENCO, anc))
        elif t in ("ok mcflow 12", "ok mcflow 2"):
            out.append((rotulo, PERGUNTA, anc))
    return out


def ler_ppm(caminho):
    dados = pathlib.Path(caminho).read_bytes()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", dados)
    if not m:
        raise ValueError("não é P6")
    w, h = int(m.group(1)), int(m.group(2))
    px = dados[m.end():]
    if len(px) != w * h * 3:
        raise ValueError(f"{len(px)} bytes de pixels, esperados {w * h * 3}")
    return w, h, px


def compara_imagens(lista, dx, dp, sx=None, sp=None, telas=None):
    """as imagens da LISTA (lista_imagens) nas pastas da x86 (dx) e da PPC (dp): cada uma presente nas duas, P6 de
    640 x 448, e idêntica byte a byte. Uma diferença diz a tela (a âncora), o quadro e o vblank de cada build (das
    linhas "imagem:" das saídas sx e sp), quantos pixels diferem, o retângulo deles e o maior desvio por canal. Com o
    rastro de referência (telas), a imagem da x86 tem de ser do quadro que a lista pede (a âncora certa)."""
    def quadros(saida):
        out = {}
        if saida and pathlib.Path(saida).exists():
            for l in pathlib.Path(saida).read_text(errors="replace").splitlines():
                m = re.match(r"imagem: (\S+) quadro (\d+) vblank (\d+)", l)
                if m:
                    out[m.group(1)] = f"quadro {m.group(2)} vblank {m.group(3)}"
        return out
    qx, qp = quadros(sx), quadros(sp)
    eventos = eventos_rastro(telas) if telas else None
    erros = iguais = 0
    # (F6, etapa 9) um nome repetido grava duas capturas no mesmo NOME.ppm: a segunda apaga a primeira, e só a âncora
    # denunciava. Recusado pelo nome, antes de olhar os pixels.
    for nome, k in collections.Counter(nome for nome, _, _ in lista).items():
        if k > 1:
            print(f"  DIFERENÇA: {nome}: nome repetido {k} vezes na lista (a captura seguinte sobrescreve a anterior)")
            erros += 1
    for nome, n, anc in lista:
        onde = f"{nome} ({anc} +{n}; x86 {qx.get(nome, 'sem linha imagem:')}, ppc {qp.get(nome, 'sem linha imagem:')})"
        a, b = pathlib.Path(dx) / f"{nome}.ppm", pathlib.Path(dp) / f"{nome}.ppm"
        if not a.exists() or not b.exists():
            print(f"  DIFERENÇA: {onde}: imagem faltando ({'x86' if not a.exists() else ''}"
                  f"{' ' if not a.exists() and not b.exists() else ''}{'ppc' if not b.exists() else ''})")
            erros += 1
            continue
        if qx.get(nome) != qp.get(nome):
            print(f"  DIFERENÇA: {onde}: capturada em outro momento")
            erros += 1
        if eventos is not None:
            esp = quadro_esperado(eventos, n, anc)
            got = re.match(r"quadro (\d+)", qx.get(nome, ""))
            if esp is None or got is None or int(got.group(1)) != esp:
                print(f"  DIFERENÇA: {onde}: a lista pede o quadro {esp} (a âncora no rastro de referência)")
                erros += 1
        try:
            wa, ha, pa = ler_ppm(a)
            wb, hb, pb = ler_ppm(b)
        except ValueError as e:
            print(f"  DIFERENÇA: {onde}: imagem ruim ({e})")
            erros += 1
            continue
        if (wa, ha) != (640, 448) or (wb, hb) != (640, 448):
            print(f"  DIFERENÇA: {onde}: tamanho {wa}x{ha} e {wb}x{hb}, esperado 640x448")
            erros += 1
            continue
        if a.read_bytes() == b.read_bytes():
            # (uma imagem de uma cor só, toda preta num fade, não prova nada: a lista tem de pegar a tela mostrada)
            if len(set(pa[i:i + 3] for i in range(0, len(pa), 3))) == 1:
                print(f"  DIFERENÇA: {onde}: imagem de uma cor só nas duas builds (o momento não mostra a tela)")
                erros += 1
                continue
            iguais += 1
            continue
        dif, pior, x0, y0, x1, y1 = 0, 0, 640, 448, -1, -1
        for y in range(448):
            la, lb = pa[y * 1920:(y + 1) * 1920], pb[y * 1920:(y + 1) * 1920]
            if la == lb:
                continue
            for x in range(640):
                d = max(abs(la[x * 3 + c] - lb[x * 3 + c]) for c in range(3))
                if d:
                    dif += 1
                    pior = max(pior, d)
                    x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
        print(f"  DIFERENÇA: {onde}: {dif} de {640 * 448} pixels diferentes, em ({x0},{y0})-({x1},{y1}), "
              f"maior desvio {pior}" + ("" if dif else " (o cabeçalho)"))
        erros += 1
    # (F5, etapa 9) pares que têm de ser DIFERENTES: o modelo girado não pode sair igual ao modelo aberto (o passo "gira"
    # que não girou, ou o modelo que não desenhou, dariam duas imagens idênticas e as duas builds iguais entre si)
    nomes = {nome for nome, _, _ in lista}
    for antes, depois in IMAGENS_DISTINTAS:
        if antes in nomes and depois in nomes:
            a, b = pathlib.Path(dx) / f"{antes}.ppm", pathlib.Path(dx) / f"{depois}.ppm"
            if a.exists() and b.exists() and a.read_bytes() == b.read_bytes():
                print(f"  DIFERENÇA: {antes} e {depois} são idênticas na x86 (a cena não mudou entre as duas marcas)")
                erros += 1
    print(f"{iguais} de {len(lista)} imagens idênticas" + ("" if not erros else f"; {erros} diferenças"))
    return 1 if erros or not lista else 0


IMAGENS_DISTINTAS = [("marca_modelo_aberto", "marca_modelo_girado")]


# (F5, etapa 3) O que os roteiros da F5 (f5_duelo, f5_treino) têm de alcançar, fixo aqui e não lido do roteiro: um
# roteiro cortado (um passo a menos, uma faixa de ação alargada) não diminui a exigência. Cada família de ação tem de
# ter uma confirmação no rastro ("ok acao 0 ... (0xATUAL)", com a ação que o jogo deu dentro da faixa daqui) e entrada
# na matriz do lado 0; as famílias e as faixas são as do roteiro.c (kFamilias, os handlers de gBtlActHandlers).
ACOES_F5 = [("movimento", 0x0D, 0x35), ("carga", 0x37, 0x37), ("defesa", 0x38, 0x43), ("fisico", 0x44, 0xAD),
            ("projetil", 0xAE, 0xB3), ("tecnica", 0x105, 0x12F)]
# a luta (confere luta: personagem e traje dos dois lados, estágio, modo, tempo, nível do COM), a pausa, o resultado,
# a tela de volta, a janela contínua mínima e os pontos de memória e imagem
F5 = {
    "f5_duelo": dict(luta=(0, 0, 25, 0, 5, 0, 4, 13), pausa=True, resultado=True, volta=4, janela=None,
                     pontos=("carga", "combate", "tecnica", "pausa", "retorno")),
    "f5_treino": dict(luta=(0, 0, 25, 0, 5, 6, 0, -1), pausa=False, resultado=False, volta=4, janela=2700,
                      pontos=("carga", "combate", "tecnica", "retorno")),
}
BTL_RESULT_ABORT, BTL_REASON_KO, BTL_REASON_TIME_UP = 0x08, 0x1, 0x2


def confere_f5(nome, caminho, carimbo=None):
    """Um log de uma rodada de um roteiro da F5 (a saída da x86 ou da PPC sem janela, ou o bt3xbx.log do 360): de que
    commit ele saiu (a linha "passos: origem", do passos.c), se chegou ao fim, a luta montada, cada ação exigida
    confirmada no estado do jogo, o golpe que acertou, a pausa e a retomada, o resultado (KO ou tempo, sem abandono)
    e a volta ao menu, a janela contínua mínima e os pontos; e cada janela do rastro com a medida de tempo dela."""
    req = F5.get(nome)
    if req is None:
        print(f"f5: {nome} não é roteiro da F5 ({', '.join(F5)})")
        return 1
    p = pathlib.Path(caminho)
    if not p.exists():
        print(f"f5: sem o log {caminho}")
        return 1
    linhas = p.read_text(errors="replace").splitlines()
    erros = []
    origem = [m.group(1) for m in (re.search(r"passos: origem (.*) \(tempo por passo", l) for l in linhas) if m]
    if not origem:
        erros.append("o log não diz de que build saiu (sem a linha \"passos: origem\")")
    elif carimbo is not None and not mesma_origem(origem[0], carimbo):
        erros.append(f"log de outra build: origem \"{origem[0]}\", esperado \"{carimbo.strip()}\"")
    rot = [l[l.index("roteiro: "):] if "roteiro: " in l else l for l in linhas]
    if any(l.startswith("roteiro: FALHA") for l in rot):
        erros.append("o roteiro falhou: " + next(l for l in rot if l.startswith("roteiro: FALHA"))[:200])

    def vb(l):
        m = re.search(r" vblank (\d+)", l)
        return int(m.group(1)) if m else -1

    fim = next((vb(l) for l in rot if re.match(r"roteiro: \S+ fim vblank \d+", l)), None)
    if fim is None:
        erros.append("o log não chega ao \"fim\" do roteiro (cortado)")
    if not any(re.match(r"roteiro: \S+ rastreia luta vblank", l) for l in rot):
        erros.append("sem \"rastreia luta\": a luta não está no rastro")
    # a luta montada
    luta = next((l for l in rot if re.match(r"roteiro: \S+ luta: lado 0 ", l)), None)
    if luta is None:
        erros.append("sem a conferência da luta (confere luta)")
    else:
        m = re.search(r"lado 0 (-?\d+) traje (-?\d+), lado 1 (-?\d+) traje (-?\d+), estágio (-?\d+) \(atual (-?\d+)\), "
                      r"modo (-?\d+), tempo (-?\d+), nível (-?\d+), membros 1 e 1, variantes 0 e 0", luta)
        v = m and tuple(int(m.group(k)) for k in (1, 2, 3, 4, 5, 7, 8, 9))
        if not v or v != req["luta"] or m.group(5) != m.group(6):
            erros.append(f"a luta montada não é a da F5: {luta[:220]} (esperado {req['luta']})")
        else:
            print(f"   luta: lado 0 {v[0]} traje {v[1]}, lado 1 {v[2]} traje {v[3]}, estágio {v[4]}, modo {v[5]}, "
                  f"tempo {v[6]}, nível {v[7]}")
    seq3 = next((vb(l) for l in rot if l.startswith("roteiro: seq 3 vblank")), None)
    if seq3 is None:
        erros.append("o combate não começou (sem \"seq 3\")")
    # as janelas da medida de tempo: a do rastro e a do passos.c, a mesma contagem
    janelas = []
    for l in rot:
        m = re.match(r"roteiro: janela (\d+) passos (\d+) vblanks (\d+) de 2 vblanks (\d+) outros (\d+) fecha (\S+) "
                     r"vblank (\d+)", l)
        if m:
            k, n, v, d, o, motivo, e = m.groups()
            janelas.append(dict(k=int(k), n=int(n), vb=int(v), outros=int(o), fim=motivo, ini=int(e) - int(v),
                                ate=int(e)))
    medidas = {int(m.group(1)): (int(m.group(2)), m.group(3)) for m in
               (re.search(r"passos: janela (\d+) \(vblank \d+ a \d+, fim (?:\S+)\): (\d+) passos, parede ([\d.]+) ms",
                          l) for l in linhas) if m}
    medidas = {k: v for k, v in medidas.items()}
    for j in janelas:
        med = medidas.get(j["k"])
        if med is None or med[0] != j["n"]:
            erros.append(f"janela {j['k']} sem a medida de tempo dela (passos: janela {j['k']}) ou com outra contagem")
        if not any(re.search(rf"passos: janela {j['k']} apresentação: ", l) for l in linhas) or \
                not any(re.search(rf"passos: janela {j['k']} descartes: ", l) for l in linhas):
            erros.append(f"janela {j['k']} sem as linhas de apresentação e de descartes")
        if j["outros"]:
            erros.append(f"janela {j['k']}: {j['outros']} passos sem 2 vblanks (a luta é a 30 passos por segundo)")
    if not janelas:
        erros.append("nenhuma janela de combate medida (roteiro: janela ...)")
    # cada ação exigida: a confirmação com a ação que o jogo deu e a entrada na matriz do lado 0
    oks = [(vb(l), int(m.group(1), 16), l) for l in rot for m in [re.search(r" ok acao 0 0x[0-9a-f]+-0x[0-9a-f]+ \(0x([0-9a-f]+)\)", l)] if m]
    matriz = {}
    for l in rot:
        m = re.match(r"roteiro: matriz lado 0 (.*) vblank \d+ quadro \d+$", l)
        if m:
            pares = m.group(1).split()
            for nomef, n in zip(pares[::2], pares[1::2]):
                matriz[nomef] = matriz.get(nomef, 0) + int(n)
    janela_exigida = None
    if req["janela"]:
        cont = [j for j in janelas if j["n"] >= req["janela"] and j["ini"] == seq3]
        if not cont:
            erros.append(f"nenhuma janela contínua de pelo menos {req['janela']} passos desde o começo do combate "
                         f"(vblank {seq3}): {[(j['n'], j['ini'], j['fim']) for j in janelas]}")
        else:
            janela_exigida = cont[0]
            print(f"   janela contínua: {janela_exigida['n']} passos, vblanks {janela_exigida['ini']} a "
                  f"{janela_exigida['ate']}, do começo do combate até fechar ({janela_exigida['fim']})")
    for fam, de, ate in ACOES_F5:
        achou = [(v, a) for v, a, _ in oks if de <= a <= ate and (seq3 is None or v >= seq3)]
        if janela_exigida is not None:
            achou = [(v, a) for v, a in achou if janela_exigida["ini"] <= v <= janela_exigida["ate"]]
        if not achou:
            erros.append(f"ação não alcançada: {fam} (0x{de:X}..0x{ate:X}) sem confirmação no rastro"
                         + (" dentro da janela" if janela_exigida else ""))
        elif matriz.get(fam, 0) < 1:
            erros.append(f"ação não alcançada: {fam} confirmada, mas fora da matriz do lado 0")
        else:
            print(f"   {fam}: ação 0x{achou[0][1]:X} no vblank {achou[0][0]}, {matriz[fam]} entradas na matriz")
    dano = [l for l in rot if re.search(r" ok dano 1 \(vida (\d+) de (\d+)\)", l)]
    if not dano or not all(int(a) < int(b) for a, b in re.findall(r"ok dano 1 \(vida (\d+) de (\d+)\)", dano[0])):
        erros.append("nenhum golpe confirmado acertando o adversário (ok dano 1)")
    p1 = [vb(l) for l in rot if re.search(r" ok pausa 1 vblank", l)]
    p0 = [vb(l) for l in rot if re.search(r" ok pausa 0 vblank", l)]
    if req["pausa"]:
        if not p1 or not any(v > p1[0] for v in p0):
            erros.append("pausa e retomada não confirmadas (ok pausa 1, depois ok pausa 0)")
        elif not any(j["fim"] == "pausa" for j in janelas):
            erros.append("a pausa não fechou a janela da medida de tempo")
        else:
            print(f"   pausa no vblank {p1[0]}, retomada no {min(v for v in p0 if v > p1[0])}")
    elif p1 and (janela_exigida is None or p1[0] < janela_exigida["ate"]):
        erros.append("pausa antes do fim da janela contínua: a janela se divide")
    if req["resultado"]:
        res = next((l for l in rot if l.startswith("roteiro: resultado ")), None)
        m = res and re.search(r"estado (\d+) vencedor 0x([0-9a-f]+) razao 0x([0-9a-f]+) vida (-?\d+) (-?\d+)", res)
        if not m:
            erros.append("resultado ausente (sem \"roteiro: resultado\")")
        else:
            w, r = int(m.group(2), 16), int(m.group(3), 16)
            if m.group(1) != "4" or w & BTL_RESULT_ABORT or w & 7 == 0 or not r & (BTL_REASON_KO | BTL_REASON_TIME_UP):
                erros.append(f"resultado sem KO nem tempo, ou abandonado: {res[:160]}")
            else:
                vres = vb(res)
                volta = [vb(l) for l in rot if l.startswith(f"tela {req['volta']} ") and vb(l) > vres]
                if not volta or fim is None or fim < volta[0]:
                    erros.append(f"sem a volta ao menu (tela {req['volta']}) depois do resultado")
                else:
                    print(f"   resultado: vencedor 0x{w:x} por {'KO' if r & BTL_REASON_KO else 'tempo'} no vblank "
                          f"{vres} (vida {m.group(4)} e {m.group(5)}); de volta à tela {req['volta']} no vblank "
                          f"{volta[0]}")
    elif req["volta"] is not None:
        # (o Treino não tem resultado: a volta ao menu pelo menu de pausa, depois da janela contínua)
        depois = janela_exigida["ate"] if janela_exigida else (seq3 or 0)
        volta = [vb(l) for l in rot if l.startswith(f"tela {req['volta']} ") and vb(l) > depois]
        if not volta or fim is None or fim < volta[0]:
            erros.append(f"sem a volta ao menu (tela {req['volta']}) depois da janela")
        else:
            print(f"   de volta à tela {req['volta']} no vblank {volta[0]}")
    pontos = [m.group(1) for m in (re.match(r"roteiro: \S+ marca ponto (\S+) vblank", l) for l in rot) if m]
    if tuple(pontos) != req["pontos"]:
        erros.append(f"pontos de memória e imagem {pontos}, esperados {list(req['pontos'])}")
    for e in erros:
        print(f"   FALHA f5: {e}")
    print(f"f5 {nome}: " + ("tudo alcançado" if not erros else f"{len(erros)} falha(s)"))
    return 1 if erros else 0


def confere_saves(x86, ppc, telas_ref):
    """o save que cada build deixou no cartão: os mesmos valores (save_entre.campos) e, em cada um, as sagas que o
    roteiro conferiu em memória com o fim visto (SaveSlot.flags bit 2, MSLOT_OUTRO_SEEN; slot N em 0x10 + N * 0x10)"""
    import save_entre  # noqa: E402 (port/x360/tools)
    ok = True
    arqs = []
    for rot, d, ordem in (("x86", x86, "<"), ("ppc", ppc, ">")):
        achados = sorted(pathlib.Path(d).rglob(f"card1/{save_entre.DADOS}/{save_entre.DADOS}"))
        if len(achados) != 1:
            print(f"  DIFERENÇA: save da {rot}: {len(achados)} arquivos de dados em {d} (esperado 1)")
            ok = False
            continue
        arqs.append((rot, achados[0], ordem))
    if not ok:
        return 1
    r = save_entre.campos(arqs[0][1].parent, arqs[1][1].parent, False)
    ok &= r == 0
    sagas = sorted({int(m.group(1)) for l in pathlib.Path(telas_ref).read_text().splitlines()
                    for m in [re.match(r"roteiro: \S+ ok saga (\d) vblank ", l)] if m})
    for n in sagas:
        for rot, arq, ordem in arqs:
            b = arq.read_bytes()
            flags = struct.unpack_from(ordem + "i", b, 0x10 + n * 0x10)[0]
            if flags & 4:
                print(f"  saga {n}: o fim visto gravado no save da {rot} (flags 0x{flags:x})")
            else:
                print(f"  DIFERENÇA: saga {n}: o save da {rot} sem o fim visto (flags 0x{flags:x}), e a memória o "
                      "tinha (\"ok saga\")")
                ok = False
    print("saves iguais" if ok else "saves DIFERENTES")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("acao", choices=["telas", "compara", "chamadas", "confere", "soma", "partes", "semmapa",
                                     "vblank_menu", "vblank_fim", "vblanks_mem", "memoria", "imagens", "compara_imagens",
                                     "save", "larguras", "f5"])
    ap.add_argument("arqs", nargs="*")
    ap.add_argument("--prog")
    ap.add_argument("--conv")
    ap.add_argument("--parcial", help="conv-parcial.txt da rodada: liga as classes que exigem lábio parcial")
    ap.add_argument("--dados", default="gamedata")
    ap.add_argument("--hash", nargs=2)
    ap.add_argument("--mem")
    ap.add_argument("--tela")
    ap.add_argument("--roteiro")
    ap.add_argument("--lidos")
    ap.add_argument("--saidas", nargs=2)
    ap.add_argument("--luta", action="store_true")
    ap.add_argument("--telas")
    ap.add_argument("--carimbo")
    ap.add_argument("--pontos", action="store_true")
    a = ap.parse_args()

    if a.acao == "f5":
        return confere_f5(a.arqs[0], a.arqs[1], a.carimbo)

    if a.acao == "imagens":
        for nome, n, anc in lista_imagens(a.arqs[0], luta=a.luta):
            print(nome, n, anc)
        return 0
    if a.acao == "compara_imagens":
        lista = [tuple(l.split(" ", 2)) for l in pathlib.Path(a.arqs[0]).read_text().splitlines() if l.strip()]
        lista = [(nome, int(n), anc) for nome, n, anc in lista]
        return compara_imagens(lista, a.arqs[1], a.arqs[2], *(a.saidas or (None, None)), telas=a.telas)

    if a.acao == "semmapa":
        return semmapa(a)
    if a.acao == "save":
        return confere_saves(*a.arqs[:3])
    if a.parcial:
        definir_parcial(a.parcial)
    if a.acao == "larguras":
        if len(a.arqs) < 2 or not a.prog:
            print("larguras CONV RASTREIO --prog X86R: sem o rastreio e o programa os leitores não se conferem")
            return 1
        erros = {n: r for n, r in conv(a.arqs[0]).items() if r.startswith("ERRO")}
        for n, r in sorted(erros.items()):
            print(f"  {n}: {r}")
        for k in NOTAS_CONV:
            print(f"  conhecida: {k[0]} 0x{k[1]:X} ({k[2]} lidos, {k[3]} trocados): {' ou '.join(c[4] for c in classe_largura(k[2], k[3]))}")
        ok = not erros and NOTAS_CONV and confere_leitores(a.arqs[1], a.prog)
        print("conv_tool: só larguras conhecidas" if ok else "conv_tool: erro fora de CLASSES_LARGURA")
        return 0 if ok else 1
    if a.acao == "memoria":
        ok = memoria(a.arqs[0], tela=a.tela, dados=a.dados, roteiro=a.roteiro, lidos=a.lidos)
        print("memória igual" if ok else "memória DIFERENTE")
        return 0 if ok else 1
    if a.acao == "vblank_fim":
        for l in pathlib.Path(a.arqs[0]).read_text().splitlines():
            m = re.match(r"roteiro: \S+ fim vblank (\d+) ", l)
            if m:
                print(int(m.group(1)) - 1)
                return 0
        return 1
    if a.acao == "vblanks_mem":
        linhas = [l for l in pathlib.Path(a.arqs[0]).read_text().splitlines() if l.startswith("tela ")]
        vistas = set()
        for i, l in enumerate(linhas[:-1]):
            t = l.split()[1]
            if t.isdigit() and int(t) in TELAS_MEM and int(t) not in vistas:
                vistas.add(int(t))
                print(t, int(linhas[i + 1].split()[3]) - 1)
        # e os passos "marca memoria NNNNN" do roteiro: a memória naquele vblank, com o conteúdo do arquivo NNNNN da
        # partição 1 (um contêiner BPE inteiro: retrato, estágio, página) vivo e conforme
        for l in pathlib.Path(a.arqs[0]).read_text().splitlines():
            m = re.match(r"roteiro: \S+ marca memoria (\d{5}) vblank (\d+) ", l)
            if m:
                print(f"pzs3us1_{m.group(1)}.bin@0x0#bpe", m.group(2))
            # (F5, etapa 3) com --pontos (o MEMLUTA=1 do roteiros.sh), os pontos da luta dos roteiros da F5 ("marca
            # ponto NOME": carga concluída, combate, técnica, pausa, retorno): a memória das duas builds naquele vblank,
            # com o critério geral (o heap no lugar, os blocos com arquivo ou conteúdo vivos e conformes, as classes
            # explicadas). Fora do padrão: no meio da luta a arena do BtlPool, os efeitos e o resto ainda não estão
            # explicados (o ponto da técnica, plano/F5/03.md seção 4), e isso é a etapa 5
            m = re.match(r"roteiro: \S+ marca ponto (\w+) vblank (\d+) ", l)
            if m and a.pontos:
                print(f"ponto_{m.group(1)}", m.group(2))
        return 0
    if a.acao == "vblank_menu":
        linhas = [l for l in pathlib.Path(a.arqs[0]).read_text().splitlines() if l.startswith("tela ")]
        for i, l in enumerate(linhas[:-1]):
            if l.split()[1] == "4":
                print(int(linhas[i + 1].split()[3]) - 1)
                return 0
        return 1

    if a.acao == "partes":
        partes(a.arqs[0], a.arqs[1], int(a.arqs[2]) if len(a.arqs) > 2 else 4000000)
        return 0
    if a.acao == "telas":
        print("\n".join(telas(a.arqs[0])))
        return 0
    if a.acao == "compara":
        x, y = (pathlib.Path(p).read_text().splitlines() for p in a.arqs[:2])
        for i, (l1, l2) in enumerate(zip(x, y)):
            if l1 != l2:
                print(f"DIFERENTES na linha {i + 1}:\n  {l1}\n  {l2}")
                return 1
        if len(x) != len(y):
            curto = x if len(x) < len(y) else y
            print(f"DIFERENTES: {len(x)} e {len(y)} linhas; as {len(curto)} do mais curto são o começo do outro, até "
                  f"\"{curto[-1] if curto else ''}\"")
            return 1
        print(f"iguais ({len(x)} linhas)")
        return 0

    todas = lista_unpacks(estrita=a.acao not in ("confere", "soma"))
    if a.acao in ("confere", "soma") and not inventario_coerente(todas):
        return 1
    if a.acao == "chamadas":
        ev = chamadas(a.arqs[0], a.prog)
        cont = collections.Counter(k for _, _, k in ev)
        for k in sorted(cont, key=lambda k: min(vb for vb, _, kk in ev if kk == k)):
            s, f = todas.get(k, ("FORA DA LISTA", "?"))
            print(f"  {s:10s} {k:18s} {f:24s} {cont[k]:3d}x  {CONTEUDO.get(k, '?')}")
        return 0

    if a.acao == "soma":
        vistas = set()
        for log in a.arqs:
            vistas |= {k for _, _, k in chamadas(log, a.prog)}
        pend = {k for k, (s, _) in todas.items() if s == "pendente"}
        ess = pend & ESSENCIAL
        print(f"pendentes do essencial alcançadas: {len(ess & vistas)} de {len(ess)}")
        for k in sorted(ess - vistas):
            print(f"  FALTA (essencial): {k} {todas[k][1]}")
        print(f"pendentes dos outros modos alcançadas: {len((pend - ESSENCIAL) & vistas)} de {len(pend - ESSENCIAL)}")
        for k in sorted((pend - ESSENCIAL) - vistas):
            print(f"  não alcançada: {k} {todas[k][1]} ({CONTEUDO.get(k, '?')})")
        gancho = {k for k, (s, _) in todas.items() if s != "pendente"}
        print(f"com gancho alcançadas: {len(gancho & vistas)} de {len(gancho)}")
        return 1 if ess - vistas else 0

    # confere: as chamadas da rodada contra o "sem conversor" do --mapa da mesma rodada
    ev = chamadas(a.arqs[0], a.prog)
    vistas = {k for _, _, k in ev}
    resultado = conv(a.conv)
    erros = 0
    for nome, r in sorted(resultado.items()):
        if r.startswith("ERRO"):
            print(f"  DIFERENÇA: conv_tool em {nome}: {r[6:]}")
            erros += 1
    for k in NOTAS_CONV:
        print(f"  NOTA: {k[0]} 0x{k[1]:X} contra o mapa com outra largura ({k[2]} lidos, {k[3]} trocados), conhecida: "
              f"{' ou '.join(c[4] for c in classe_largura(k[2], k[3]))}")
    # o que não é de menu e saiu sem conversor (fora do disc/, que o jogo lê por outro caminho): só as exceções
    # conhecidas, uma a uma
    for nome, r in sorted(resultado.items()):
        if r == "sem conversor" and not nome.startswith("disc/") and classe(nome, a.dados) is None:
            base = nome.split("@")[0]
            if base in CONHECIDOS:
                print(f"  NOTA: {nome} sem conversor, exceção conhecida (etapa 9): {CONHECIDOS[base]}")
            else:
                print(f"  DIFERENÇA: {nome} lido como número, fora das faixas de menu e sem conversor")
                erros += 1
    sem = collections.Counter()
    com = collections.Counter()
    for nome, r in resultado.items():
        if not nome.endswith("#bpe") or r.startswith("ERRO"):
            continue
        c = classe(nome, a.dados)
        if c is None:
            continue  # (as animações do lutador, Bpe_Decode direto, convertidas; o sem conversor já foi acima)
        (sem if r == "sem conversor" else com)[c] += 1
    esperado_sem = {CONTEUDO[k] for k in vistas if todas.get(k, ("",))[0] == "pendente"}
    esperado_com = {CONTEUDO[k] for k in vistas if todas.get(k, ("",))[0] != "pendente"}
    print("conteúdo sem conversor no --mapa: " + ", ".join(f"{c} ({n})" for c, n in sorted(sem.items())))
    print("conteúdo convertido no --mapa:    " + ", ".join(f"{c} ({n})" for c, n in sorted(com.items())))
    for c in sorted(esperado_sem - set(sem)):
        if c not in com:
            # o rastreio só vê o conteúdo lido como número: um descomprimido que ninguém lê não aparece (o DcList_Init
            # descomprime um retrato que o DcList_UpdateFace descomprime de novo antes de ler, menus-modos.md 3.2)
            print(f"  NOTA: chamada pendente alcançada e o conteúdo dela ({c}) nunca lido como número: nada a converter")
            continue
        print(f"  DIFERENÇA: chamada pendente alcançada e o conteúdo dela ({c}) não saiu sem conversor")
        erros += 1
    for c in sorted(set(sem) - esperado_sem):
        print(f"  DIFERENÇA: {c} saiu sem conversor e nenhuma chamada pendente alcançada o descomprime")
        erros += 1
    for c in sorted(esperado_com - set(com)):
        print(f"  DIFERENÇA: chamada com gancho alcançada e o conteúdo dela ({c}) não saiu convertido")
        erros += 1
    for c in sorted(set(com) - esperado_com):
        print(f"  DIFERENÇA: {c} saiu convertido e nenhuma chamada com gancho alcançada o descomprime")
        erros += 1
    # os arquivos de menu inteiros (antes da descompressão): os que o essencial pede no formato_de (menus-modos.md 4)
    arqs = collections.Counter()
    for nome, r in resultado.items():
        if not nome.endswith("#bpe") and r == "sem conversor":
            c = classe(nome, a.dados)
            if c is not None:
                arqs[c] += 1
    print("arquivos de menu sem conversor:    " + ", ".join(f"{c} ({n})" for c, n in sorted(arqs.items())))
    print("igual ao inventário" if erros == 0 else f"{erros} diferenças")
    return 1 if erros else 0


if __name__ == "__main__":
    sys.exit(main())
