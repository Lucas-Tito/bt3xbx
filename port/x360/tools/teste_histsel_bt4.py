#!/usr/bin/env python3
"""A seleção de saga do Dragon History lê só as seções que existem no BT4 (pendência 40, 13/11/2026).

    teste_histsel_bt4.py

No BT4 (B14), a tela da seleção de saga (arquivo 460 do pzs4us1, seção 1) tem as seções 34..40 vazias: o executável
do BT4 lê a seção 33 para as oito sagas (DBZP 0x33D9E4, addu $3, $zero, $6 no lugar de addu $3, $16, $6), e o
conversor exige que elas continuem vazias (port/x360/conv/menus.c, hist_sagas). O HistSel_Init do BT3 lia 33 + i:
a 34 aponta para o fim do conteúdo descomprimido e o Res_RelocateOffsets lia e gravava o que vinha depois (no 360,
C0000005 lendo base + 0x0E0E0E0E * 4).

Compila src/menu/menu_b_d.c no host (gcc nativo, sem XDK nem emulador; o Heap_Alloc do arnês dá folga para os
ponteiros de 64 bits) com e sem -DPORT_BIG_ENDIAN, junto de um
arnês que monta a tela nas duas formas (BT3: 40 seções cheias; BT4: 34..40 vazias no fim) e confere cada
Res_RelocateOffsets dentro do conteúdo:
  - com PORT_BIG_ENDIAN, o BT4 lê 33 oito vezes e o BT3 lê 33..40, como antes;
  - sem a macro (o caminho do PC), o BT3 segue igual e o BT4 sai do conteúdo na seção 34: o defeito reproduzido;
  - mutantes no fonte (a linha da correção sem o PortGame_IsBT4, e com 33 fixo também no BT3) têm de ser acusados.
"""
import os, pathlib, shutil, subprocess, sys, tempfile

RAIZ = pathlib.Path(__file__).resolve().parents[3]
FONTE = RAIZ / "src/menu/menu_b_d.c"
CORRECAO = "SEL_RES(PortGame_IsBT4() ? 33 : 33 + i);"

ARNES = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { unsigned count, entOfs, unk08[2]; unsigned char *ent; } Tex;

static unsigned char *sRes;
static unsigned sTam;
static int sBt4;

void *gMenuArc2, *gSaveData, *gProgress;
unsigned char gNativePad[0x100];

int PortGame_IsBT4(void) { return sBt4; }
void *Heap_Alloc(int tam, int alinha, int a, int b) {
    void *p;
    (void)alinha; (void)a; (void)b;
    if (posix_memalign(&p, 64, (size_t)tam * 2)) abort();  /* as structs do jogo crescem com ponteiros de 64 bits */
    memset(p, 0, (size_t)tam * 2);
    return p;
}
void *Sprite_Unpack(void *pack, void *a, void *b) { (void)pack; (void)a; (void)b; return sRes; }
void Port_ConvertMenuPack(void *buf, int tam, const char *formato) { (void)buf; (void)tam; (void)formato; }
void Res_RelocateOffsets(Tex **out, unsigned char *base, Tex *hdr) {
    unsigned o = (unsigned)((unsigned char *)hdr - sRes);
    int k;
    if ((unsigned char *)hdr < sRes || o + sizeof(Tex) > sTam) {
        printf("FORA 0x%X de 0x%X\n", o, sTam);
        exit(3);
    }
    for (k = 1; k <= 40 && ((unsigned *)sRes)[k] != o; k++) {
    }
    printf("%d ", k);
    *out = hdr;
    hdr->ent = base + hdr->entOfs * 4;
}
unsigned Rand_Range(unsigned n) { (void)n; return 0; }
void StreamSe_PlayDefault(int a, int b) { (void)a; (void)b; }
void Flash_Create(void *a, void *b, void *c) { (void)a; (void)b; (void)c; }
void Flash_Play(void *a, int b) { (void)a; (void)b; }
void IconWin_Init(void *a, void *b) { (void)a; (void)b; }
void IconWin_Open(void) {}
void MsgWin_Init(void *a, void *b, int c, int d) { (void)a; (void)b; (void)c; (void)d; }
void MsgWin_Open(void) {}
void HistSel_Init(int section);

int main(int argc, char **argv) {
    unsigned arc[3], k, o = 0xB0, cheias;
    sBt4 = argc > 1 && strcmp(argv[1], "bt4") == 0;
    cheias = sBt4 ? 33 : 40;          /* no BT4, 34..40 vazias no fim (pzs4us1/00460.bin, seção 1) */
    sTam = o + cheias * 0x40;
    sRes = calloc(1, sTam);
    ((unsigned *)sRes)[0] = 40;
    for (k = 1; k <= 41; k++) {
        ((unsigned *)sRes)[k] = o;
        if (k <= cheias) {
            ((unsigned *)(sRes + o))[0] = 1;   /* TexFile: uma entrada, tabela 0x20 bytes adiante */
            ((unsigned *)(sRes + o))[1] = 8;
            o += 0x40;
        }
    }
    arc[0] = 1; arc[1] = 8; arc[2] = sTam;  /* gMenuArc2: a seção 1 aponta para o tamanho descomprimido */
    gMenuArc2 = arc;
    gSaveData = calloc(1, 0x10000);
    gProgress = calloc(1, 0x1000);
    HistSel_Init(1);
    printf("\n");
    return 0;
}
"""

BT3 = "1 2 3 4 5 6 7 8 9 33 34 35 36 37 38 39 40 12 11"
BT4 = "1 2 3 4 5 6 7 8 9 33 33 33 33 33 33 33 33 12 11"
FORA_BT4 = "FORA 0x%X de 0x%X" % (0xB0 + 33 * 0x40, 0xB0 + 33 * 0x40)


def construir(pasta, fonte, macro):
    cc = os.environ.get("CC", "gcc")
    nome = "be" if macro else "pc"
    obj = pasta / f"menu_b_d_{nome}.o"
    flags = ["-std=gnu89", "-O2", "-w", "-fno-builtin", "-fno-pic", "-fcommon", "-fsigned-char",
             "-DPORT_TEST_X360"] + (["-DPORT_BIG_ENDIAN"] if macro else []) + \
        ["-include", "port_libm.h", "-I" + str(RAIZ / "include"), "-I" + str(RAIZ / "port/include"),
         "-include", "port_compat.h", "-I" + str(RAIZ / "src/menu")]
    subprocess.run([cc, "-c"] + flags + [str(fonte), "-o", str(obj)], check=True, cwd=RAIZ)
    arnes = pasta / "arnes.c"
    arnes.write_text(ARNES)
    exe = pasta / f"histsel_{nome}"
    subprocess.run([cc, "-no-pie", "-std=gnu99", "-O1", str(arnes), str(obj), "-o", str(exe),
                    "-Wl,--unresolved-symbols=ignore-all"], check=True)
    return exe


def rodar(exe, jogo):
    r = subprocess.run([str(exe), jogo], capture_output=True, text=True, timeout=20)
    return r.returncode, " ".join(r.stdout.split())


def conferir(pasta, fonte):
    """lista de falhas: vazia quando o fonte se comporta como a correção pede"""
    falhas = []
    esperado = {(True, "bt3"): (0, BT3), (True, "bt4"): (0, BT4),
                (False, "bt3"): (0, BT3), (False, "bt4"): (3, "1 2 3 4 5 6 7 8 9 33 " + FORA_BT4)}
    for macro in (True, False):
        exe = construir(pasta, fonte, macro)
        for jogo in ("bt3", "bt4"):
            obtido = rodar(exe, jogo)
            if obtido != esperado[(macro, jogo)]:
                falhas.append("%s %s: %r (esperado %r)" % ("PORT_BIG_ENDIAN" if macro else "PC", jogo, obtido,
                                                           esperado[(macro, jogo)]))
    return falhas


def main():
    texto = FONTE.read_text()
    if texto.count(CORRECAO) != 1:
        print("FALHA: a linha da correção não está uma vez em", FONTE)
        return 1
    with tempfile.TemporaryDirectory() as t:
        pasta = pathlib.Path(t)
        falhas = conferir(pasta, FONTE)
        for f in falhas:
            print("FALHA:", f)
        if falhas:
            return 1
        print("ok: BT4 lê a seção 33 oito vezes com PORT_BIG_ENDIAN; BT3 igual; o PC reproduz o defeito")
        mutantes = [("sem o PortGame_IsBT4 (o defeito de volta)", "SEL_RES(33 + i);"),
                    ("33 fixo também no BT3", "SEL_RES(33);"),
                    ("BT4 lendo a 34", "SEL_RES(PortGame_IsBT4() ? 34 : 33 + i);")]
        ruim = 0
        for nome, troca in mutantes:
            m = pasta / "mutante"
            shutil.rmtree(m, ignore_errors=True)
            m.mkdir()
            copia = m / FONTE.name
            copia.write_text(texto.replace(CORRECAO, troca))
            if conferir(m, copia):
                print("ok: mutante acusado:", nome)
            else:
                print("FALHA: mutante passou:", nome)
                ruim = 1
        return ruim


if __name__ == "__main__":
    sys.exit(main())
