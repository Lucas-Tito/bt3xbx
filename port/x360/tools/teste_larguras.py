#!/usr/bin/env python3
"""Conversor global, frente C: o roteiros.py reconhece os casos "com outra largura" do conv_tool --mapa pelo leitor
(CLASSES_LARGURA), nunca pela posição. Sem jogo e sem rastreio: o conv.txt e os leitores do rastreio são sintéticos
(leitores() trocada por uma tabela), e o que se prova é o julgamento de roteiros.py (conv() e confere_leitores()).

  teste_larguras.py

Casos que têm de passar: o count do sprite do hud (2 lidos, marca CONT) lido só por Font_ReadChar em QUALQUER posição
(a da USA e uma deslocada de 0x20 bytes, como numa ISO modificada); os ids de item do comando 12 (2, 4) em qualquer
posição lidos pelos dois leitores da classe; a cópia de EftOColor (4, 1) lida só por EftRays_SetKey; as cópias de
ShenWish (8, 4) lidas só por ShenList_Fill.
Casos que têm de falhar (o verificador visto falhando): o mesmo caso com o leitor trocado por outro, o mesmo caso com
um leitor a mais, a lista de leitores cheia, a posição sem leitor no rastreio, uma largura que nenhuma classe tem, uma
posição conhecida junto de uma desconhecida (o arquivo todo vira erro), a lista de classes vazia (a USA acusa) e o
detalhe truncado do conv_tool (mais posições do que linhas).
"""
import contextlib
import io
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import roteiros  # noqa: E402

falhas = []


def confere(ok, msg):
    print(("ok     " if ok else "FALHOU ") + msg)
    if not ok:
        falhas.append(msg)


def conv_txt(arquivo, posicoes, total=None):
    """as linhas do conv_tool para um arquivo com posições 'com outra largura' (pos, lidos, marca)"""
    n = len(posicoes) if total is None else total
    linhas = [f"{arquivo}: convertido; cobertura 100 de 100 bytes (100.0%), 5 em números trocados"]
    for pos, lidos, marca in posicoes:
        quase = "no meio de outro número" if marca == 128 else "tratou como byte" if marca == 1 else \
            "trocou com outra largura"
        linhas.append(f"    0x{pos:X}: rastreio leu {lidos}, conversor marca {marca} ({quase})")
    linhas.append(f"  contra o mapa: 900 posições; {900 - n} iguais, {n} com outra largura, 0 não trocadas")
    return "\n".join(linhas) + "\n"


def julga(texto, leitores_por_pos, cheia=False):
    """(erros do conv(), confere_leitores) para um conv.txt e os leitores sintéticos {(arquivo, pos): {funções}}"""
    with tempfile.TemporaryDirectory() as t:
        p = Path(t) / "conv.txt"
        p.write_text(texto)
        roteiros.NOTAS_CONV.clear()
        r = roteiros.conv(p)
        erros = {n: v for n, v in r.items() if v.startswith("ERRO")}
        original = roteiros.leitores
        roteiros.leitores = lambda rastreio, prog, chaves: {k: (set(v), cheia) for k, v in leitores_por_pos.items()
                                                            if k in chaves}
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                ok = bool(roteiros.NOTAS_CONV) and not erros and roteiros.confere_leitores("x", "y")
        finally:
            roteiros.leitores = original
    return erros, ok


FONTE = {"Font_ReadChar"}
ITEM = {"BattleSetup_SetMemberByItemIds", "BtlFacade_SetMemberItems"}

# --- o que tem de passar, em posições que a lista não conhece (nenhuma posição está nas classes)
for nome, arq, pos, lidos, marca, leitores in [
        ("count do sprite, posição da USA", "pzs3us1/00005.bin", 0x7AC42, 2, 128, FONTE),
        ("count do sprite, 0x20 bytes antes (ISO modificada)", "pzs3us1/00005.bin", 0x7AC22, 2, 128, FONTE),
        ("count do sprite, outro arquivo e outra posição", "pzs3us1/00009.bin", 0x1234, 2, 128, FONTE),
        ("id de item do comando 12, posição da USA", "pzs3us1/00510.bin", 0x2368, 2, 4, ITEM),
        ("id de item do comando 12, outro arquivo e posição", "pzs3us1/00999.bin", 0x167C, 2, 4, ITEM),
        ("id de item lido por um só dos dois leitores", "pzs3us1/00531.bin", 0x1680, 2, 4,
         {"BattleSetup_SetMemberByItemIds"}),
        ("cópia de EftOColor", "pzs3us1/01432.bin", 0x20000, 4, 1, {"EftRays_SetKey"}),
        ("cópia de ShenWish", "pzs3us1/00472.bin@0x1DE80#bpe", 0x6A0, 8, 4, {"ShenList_Fill"})]:
    erros, ok = julga(conv_txt(arq, [(pos, lidos, marca)]), {(arq, pos): leitores})
    confere(ok and not erros, f"passa: {nome}")

# --- o que tem de falhar
arq, pos = "pzs3us1/00005.bin", 0x7AC22
base = conv_txt(arq, [(pos, 2, 128)])
erros, ok = julga(base, {(arq, pos): {"Flash_ClipSetUv"}})
confere(not ok, "falha: o caso do count do sprite com o leitor trocado por Flash_ClipSetUv")
erros, ok = julga(base, {(arq, pos): FONTE | {"Flash_ClipSetUv"}})
confere(not ok, "falha: o caso do count do sprite com um leitor a mais")
erros, ok = julga(base, {(arq, pos): FONTE}, cheia=True)
confere(not ok, "falha: a lista de leitores do rastreio cheia (pode haver um leitor não anotado)")
erros, ok = julga(base, {})
confere(not ok, "falha: a posição sem leitor no rastreio")
erros, ok = julga(conv_txt("pzs3us1/00448.bin@0xBE2B0#bpe", [(0x1DDC, 4, 1)]),
                  {("pzs3us1/00448.bin@0xBE2B0#bpe", 0x1DDC): {"Flash_ClipSetUv"}})
confere(not ok, "falha: as leituras u32 do 448 s2 (4 lidos, byte) por Flash_ClipSetUv não são de classe nenhuma")
erros, ok = julga(conv_txt(arq, [(pos, 4, 8)]), {(arq, pos): FONTE})
confere(not ok and bool(erros), "falha: uma largura que nenhuma classe tem vira erro do arquivo")
erros, ok = julga(conv_txt(arq, [(pos, 2, 128), (0x9000, 4, 8)]), {(arq, pos): FONTE, (arq, 0x9000): FONTE})
confere(not ok and bool(erros), "falha: uma posição conhecida junto de uma desconhecida deixa o arquivo em erro")
erros, ok = julga(conv_txt(arq, [(pos, 2, 128)], total=3), {(arq, pos): FONTE})
confere(not ok, "falha: o detalhe truncado do conv_tool (3 posições, 1 linha) não passa")
guardadas = roteiros.CLASSES_LARGURA[:]
roteiros.CLASSES_LARGURA[:] = []
try:
    erros, ok = julga(base, {(arq, pos): FONTE})
finally:
    roteiros.CLASSES_LARGURA[:] = guardadas
confere(not ok and bool(erros), "falha: a lista de classes vazia faz o caso da USA acusar")

# --- A4: o frame do lábio lido no resto do buffer depois do fim de um arquivo parcial (BtlObj_SetSubState, u16 sobre
# byte ou sobre outro número): só na rodada com lábio parcial, só por esse leitor
SUBSTATE = {"BtlObj_SetSubState"}
lab = "pzs3us1/02183.bin"
posicoes = [(0xA760C, 2, 4)] + [(0xA764C + 0x40 * k, 2, 1) for k in range(9)]
leit = {(lab, p): SUBSTATE for p, _, _ in posicoes}
roteiros.PARCIAL_LABIO = True
erros, ok = julga(conv_txt(lab, posicoes), leit)
confere(ok and not erros, "passa: o lábio de um parcial lido por BtlObj_SetSubState (1 sobre outro número, 9 sobre byte)")
erros, ok = julga(conv_txt(lab, posicoes), {k: {"Flash_ClipSetUv"} for k in leit})
confere(not ok, "falha: o mesmo caso lido por outra função")
erros, ok = julga(conv_txt(lab, posicoes), {k: SUBSTATE | {"Font_ReadChar"} for k in leit})
confere(not ok, "falha: o mesmo caso com um leitor a mais")
erros, ok = julga(conv_txt(lab, posicoes + [(0xB0000, 4, 1)]), {**leit, (lab, 0xB0000): SUBSTATE})
confere(not ok, "falha: uma posição de outra classe junto (4 lidos sobre byte, outro leitor) não passa")
roteiros.PARCIAL_LABIO = False
erros, ok = julga(conv_txt(lab, posicoes), leit)
confere(not ok and bool(erros), "falha: sem arquivo com lábio parcial na rodada o mesmo caso é defeito da receita")
with tempfile.TemporaryDirectory() as t:
    sem, com = Path(t) / "sem.txt", Path(t) / "com.txt"
    sem.write_text("pzs3us1/00005.bin: convertido; cobertura 100 de 100 bytes (100.0%), 5 em números trocados\n")
    com.write_text("pzs3us1/02004.bin: parcial: lábio com chaves fora da área, 1 bytes crus em 0xA3C80 (67 pedaços)\n")
    confere(roteiros.definir_parcial(com) is True and roteiros.definir_parcial(sem) is False and
            roteiros.definir_parcial(Path(t) / "nao_existe.txt") is False,
            "definir_parcial liga só com 'parcial: lábio' no conv-parcial.txt")
roteiros.PARCIAL_LABIO = False

print("tudo certo" if not falhas else f"{len(falhas)} falhas")
sys.exit(1 if falhas else 0)
