#!/usr/bin/env python3
"""(BT3_GIF_ESTADO) Extrai do gs_draw.c, como estão, o que o teste_gif_estado.c testa: o typedef do Tex (gif_tex.h) e o
draw_state, a memória do estado (EstMem, sEst, sEstBase, alvo_acha, EST_ENTRADA, est_acerta, est_guarda) e o bloco do
BT3_GIF_ESTADO (gif_extraido.h).

    gif_estado_extrai.py GS_DRAW_C PASTA
Sai com 1 se algum pedaço não for achado uma vez só.
"""
import pathlib
import sys

s = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8")
pasta = pathlib.Path(sys.argv[2])


def unico(a):
    if s.count(a) != 1:
        sys.exit(f"gif_estado_extrai: {a!r} aparece {s.count(a)} vezes")
    return s.index(a)


def funcao(cabeca):
    ini = unico(cabeca)
    return s[ini:s.index("\n}\n", ini) + 3]


def trecho(ini_txt, fim_txt):
    ini = unico(ini_txt)
    fim = s.index(fim_txt, ini) + len(fim_txt)
    return s[ini:fim]


tex = trecho("typedef struct Tex {", "} Tex;\n")
partes = [
    funcao("static int draw_state(int ctx, int topo, int sprite, int vu, GsDraw *d, float *us, float *vs) {"),
    trecho("typedef struct EstMem {", "static EstMem *sEstBase = sEst;\n"),
    funcao("static int alvo_acha(uint32_t fbp) {"),
]
ini = unico("#define EST_ENTRADA(e, ctx_, vu_)")
fim = ini
while s[fim:s.index("\n", fim)].rstrip().endswith("\\"):
    fim = s.index("\n", fim) + 1
partes.append(s[ini:s.index("\n", fim) + 1])
partes.append(funcao("static int est_acerta(int ctx, int vu, GsDraw *d) {"))
partes.append(funcao("static void est_guarda(int ctx, int vu, const GsDraw *d, float us, float vs) {"))
bloco = trecho("#if defined(BT3_GS_ESPERAS) && (defined(PORT_X360) || defined(BT3_TESTE_GIF_ESTADO))",
               "#define DRAW_STATE_GIF(ctx, type, d, us, vs) draw_state(ctx, (type) == 1 ? 1 : (type) == 0 ? 2 : 0, (type) == 6, 0, d, us, vs)\n#endif\n")
partes.append(bloco)
(pasta / "gif_tex.h").write_text(tex, encoding="utf-8")
(pasta / "gif_extraido.h").write_text("\n".join(partes), encoding="utf-8")
