#!/usr/bin/env python3
"""(BT3_ENTREGA_UNICA) Extrai do gs_d3d.cpp, como estão, o que o teste_entrega_unica.cpp compara: as quatro passadas de
antes (o vu_plano e o vu_plano_pedido, o laço do cleared da entrega, o prof_garante, o turno_procura e o turno_garante) e a
passada única com a cola dela (eu_entrada, entrega_unica) e a conferência (eu_confere_antes e _depois). Escreve PASTA/entrega_extraida.h.

    entrega_unica_extrai.py GS_D3D_CPP PASTA
Sai com 1 se algum pedaço não for achado uma vez só.
"""
import pathlib
import sys

s = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8")


def unico(a):
    if s.count(a) != 1:
        sys.exit(f"entrega_unica_extrai: {a[:60]!r} aparece {s.count(a)} vezes")
    return s.index(a)


def funcao(cabeca):
    ini = unico(cabeca)
    return s[ini:s.index("\n}\n", ini) + 3]


ini = unico("        memset(limpa, 0, MAX_TARGETS);\n        for (n = 0; n < q->drawCount; n++) {")
fim = s.index("\n        }\n", s.index("limpa[d->target] = 1;", ini)) + len("\n        }\n")  # (o fim do for, na coluna dele)
laco = s[ini:fim]
partes = [
    "static uint32_t sVuPedV[3], sVuPedI[3];",
    funcao("static void vu_plano_pedido(const uint32_t *pedV, const uint32_t *pedI) {"),
    funcao("static void vu_plano(const GsQuadro *q) {"),
    "static unsigned char sProfQuer[MAX_TARGETS];",
    funcao("static void prof_garante(const GsQuadro *q) {"),
    "static int sTurnoAchou = -1;",
    funcao("static int turno_procura(void) {"),
    funcao("static void turno_garante(const GsQuadro *q) {"),
    "/* o cleared da entrega de antes */\nstatic void laco_limpa(const GsQuadro *q, unsigned char *limpa) {\n    uint32_t n;\n" + laco + "}\n",
    "#define EU_PIPE_Z(p) (sPipes[(p)].zwrite && sPipes[(p)].ztst != 0)\n#include \"entrega_unica.h\"",
    s[unico("static struct {\n    int lido, modo;"):s.index("} sEu;\n") + len("} sEu;\n")],
    funcao("static void eu_entrada(const GsQuadro *q, EuEntrada *e) {"),
    funcao("static void entrega_unica(const GsQuadro *q, unsigned char *limpa) {"),
    funcao("static void eu_confere_antes(const GsQuadro *q) {"),
    funcao("static void eu_confere_depois(const GsQuadro *q, const unsigned char *limpa) {"),
]
pathlib.Path(sys.argv[2], "entrega_extraida.h").write_text("\n".join(partes), encoding="utf-8")
