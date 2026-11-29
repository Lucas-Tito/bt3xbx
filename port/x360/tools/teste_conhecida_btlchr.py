#!/usr/bin/env python3
"""O w do savedRot do roster de lutadores como diferença conhecida (conversor global, C3, BtlMgrChr+0x28f4).

Uso: teste_conhecida_btlchr.py

roteiros.conhecida explica só os quatro bytes de fighter + 0x12BC (o w do Vec4 savedRot, lixo de pilha copiado por
BtlChar_SetSavedPlacement) num bloco do roster (BtlMgrChr de BtlChar_AllocAll, n * 0x1600 bytes). Tem de recusar outro
deslocamento no lutador, outra largura, bloco de outro tamanho e outro dono do mesmo tamanho. Mutante: o deslocamento
trocado (0x12B8) é acusado.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import roteiros  # noqa: E402

DONO = ("em uso, pedido 0x2c00, dados +0x38, BtlMgrChr (de gBtlChars->chars) de BtlChar_AllocAll@btl_char_mgr.c:1297 < "
        "Battle_CreateSubsystems@battle.c:165")
OUTRO = "em uso, pedido 0x2c00, dados +0x38, EftSet de Outra_Init@x.c:1 < Y@y.c:2"


def provas(conhecida):
    falhas = []
    casos = [("lutador 1, w do savedRot", "heap:0x2c00", 0x28BC, 4, DONO, True),
             ("lutador 0, w do savedRot", "heap:0x2c00", 0x12BC, 4, DONO, True),
             ("roster de 4 lutadores", "heap:0x5800", 0x3 * 0x1600 + 0x12BC, 4, DONO, True),
             ("o x do savedRot", "heap:0x2c00", 0x28B0, 4, DONO, False),
             ("o campo vizinho", "heap:0x2c00", 0x28C0, 4, DONO, False),
             ("oito bytes", "heap:0x2c00", 0x28BC, 8, DONO, False),
             ("bloco de outro tamanho", "heap:0x2c04", 0x28BC, 4, DONO, False),
             ("outro dono do mesmo tamanho", "heap:0x2c00", 0x28BC, 4, OUTRO, False)]
    for nome, regiao, desl, tam, estado, quer in casos:
        r = conhecida(regiao, desl, tam, None, estado)
        if bool(r) != quer:
            falhas.append(f"{nome}: {'aceito' if r else 'recusado'}, esperado {'aceito' if quer else 'recusado'}")
    return falhas


def main():
    falhas = provas(roteiros.conhecida)
    for f in falhas:
        print("FALHA:", f)
    if falhas:
        return 1
    print("BtlMgrChr.savedRot.w: aceito só nos quatro bytes do roster; o resto recusado")
    fonte = Path(roteiros.__file__).read_text()
    antes = "desl % 0x1600 == 0x12BC"
    if fonte.count(antes) != 1:
        print("FALHA: mutante sem alteração")
        return 1
    espaco = {"__name__": "roteiros_mutante", "__file__": roteiros.__file__}
    exec(compile(fonte.replace(antes, "desl % 0x1600 == 0x12B8"), "roteiros_mutante", "exec"), espaco)
    if not provas(espaco["conhecida"]):
        print("FALHA: o mutante do deslocamento passou")
        return 1
    print("ACUSOU o mutante: o deslocamento 0x12B8")
    print("teste_conhecida_btlchr: tudo certo; 1 mutante acusado")
    return 0


if __name__ == "__main__":
    sys.exit(main())
