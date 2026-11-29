#!/usr/bin/env python3
"""F8: identificação, recusa e busca do iso360.c real em imagens sintéticas esparsas.

Não usa dados do jogo, console nem emulador. Compila também com a restrição C89 de declarações.
Os controles negativos exigem falha em execução, com compilação bem-sucedida.
"""
import argparse
import os
import shutil
from pathlib import Path
import struct
import subprocess
import tempfile

from dividir_imagem import indice

RAIZ = Path(__file__).resolve().parents[3]
# --ppc: o leitor compilado para PowerPC big-endian e rodado no qemu-ppc (chamar dentro de ~/vez.sh).
PPC = False
SETOR = 2048
TAMANHO = 3020816384
MARCA = 0x3DF400
CNF = b"BOOT2 = cdrom0:\\SLUS_216.78;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n"


def duplo(v, n=4):
    return v.to_bytes(n, "little") + v.to_bytes(n, "big")


def registro(nome, lba, tam, pasta=False):
    r = bytearray(33 + len(nome) + ((33 + len(nome)) % 2))
    r[0] = len(r)
    r[2:10] = duplo(lba)
    r[10:18] = duplo(tam)
    r[25] = 2 if pasta else 0
    r[28:32] = duplo(1, 2)
    r[32] = len(nome)
    r[33:33 + len(nome)] = nome
    return r


def imagem(p, marca=True, volume=b"SLUS_21678", cnf=CNF, setores=TAMANHO // SETOR, base=24):
    """Cabeçalho e três entradas inventadas. Só os identificadores públicos são do título esperado."""
    pvd = bytearray(SETOR)
    pvd[:7] = b"\1CD001\1"
    pvd[40:72] = volume.ljust(32, b" ")
    pvd[80:88] = duplo(setores)
    pvd[128:132] = duplo(SETOR, 2)
    pvd[156:190] = registro(b"\0", 18, SETOR, True)
    raiz = registro(b"\0", 18, SETOR, True) + registro(b"\1", 18, SETOR, True)
    raiz += registro(b"SYSTEM.CNF;1", 20, len(cnf)) + registro(b"DATA", 19, SETOR, True)
    dados = b"".join(registro(f"PZS3US{i}.AFS;1".encode(), base + i * 2, 2 * SETOR) for i in range(3))
    with p.open("wb") as f:
        f.truncate(setores * SETOR)
        for pos, b in [(16 * SETOR, pvd), (18 * SETOR, raiz), (19 * SETOR, dados), (20 * SETOR, cnf)]:
            f.seek(pos)
            f.write(b)
        for i in range(3):
            f.seek((base + i * 2) * SETOR)
            f.write(b"AFS\0" + struct.pack("<III", 1, SETOR, 9))
            f.seek((base + i * 2 + 1) * SETOR)
            f.write(b"TESTE-ISO")
        if marca:
            f.seek(MARCA)
            f.write(struct.pack("<16sIIQ", b"BT3X360-ISO", 4, 512, TAMANHO).ljust(512, b"\0"))


def partes(pasta, idx, base=None, parte=1024 ** 3):
    """Imagem inventada em partes esparsas: <base>.000, .001, .002 e o índice `idx` (nome inteiro). Só o começo (cabeçalho,
    SYSTEM.CNF, AFS e marca, até 4 MiB) tem conteúdo; o resto é buraco. Devolve os caminhos das partes e do índice."""
    from dividir_imagem import indice
    base = base or idx[:-4]
    fonte = pasta / "fonte.iso"
    imagem(fonte)
    caminhos = []
    for i in range(3):
        c = pasta / f"{base}.{i:03}"
        with c.open("wb") as f:
            f.truncate(min(parte, TAMANHO - i * parte))
        caminhos.append(c)
    with fonte.open("rb") as src, caminhos[0].open("r+b") as dst:
        dst.write(src.read(4 * 1024 * 1024))
    fonte.unlink()
    (pasta / idx).write_bytes(indice(TAMANHO, parte))
    return caminhos, pasta / idx


def nomes_das_imagens(exe, pasta):
    """A busca automática pelos nomes públicos (decisão 40, 11/11/2026): o do BT3 e o do BT4, em pastas novas."""
    casos = []
    BT3 = "game:\\bt3-x360.iso"
    BT4 = "game:\\bt4-x360.idx"

    def nova(nome):
        d = pasta / nome
        shutil.rmtree(d, ignore_errors=True)
        d.mkdir()
        return d

    d = nova("so_bt4")
    partes(d, "bt4-x360.idx")
    casos.append(("só a imagem do BT4 (bt4-x360.*): achada pelo nome", conferir(exe, d, 0, BT4)))
    d = nova("so_bt3_partes")
    partes(d, "bt3-x360.iso.idx")
    casos.append(("só as partes do BT3 (bt3-x360.iso.idx): ainda achadas", conferir(exe, d, 0, BT3 + ".idx")))
    d = nova("so_bt3")
    imagem(d / "bt3-x360.iso")
    casos.append(("só a ISO do BT3: ainda achada", conferir(exe, d, 0, BT3)))
    d = nova("nenhuma")
    casos.append(("nenhum dos dois nomes: recusa de ISO ausente", conferir(exe, d, 2, BT3)))
    d = nova("nenhuma_outras")
    partes(d, "bt5-x360.idx")
    casos.append(("nome parecido (bt5-x360.idx): não vale, ausente", conferir(exe, d, 2, BT3)))
    d = nova("as_duas")
    imagem(d / "bt3-x360.iso")
    partes(d, "bt4-x360.idx")
    casos.append(("as duas presentes sem BT3_ISO: o leitor escolhe o BT4 (decisão de 12/11)", conferir(exe, d, 0, BT4)))
    casos.append(("as duas presentes com BT3_ISO do BT4: o BT4", conferir(exe, d, 0, BT4, BT4)))
    casos.append(("as duas presentes com BT3_ISO do BT3: o BT3", conferir(exe, d, 0, BT3, BT3)))
    d = nova("as_duas_partes")
    partes(d, "bt3-x360.iso.idx")
    partes(d, "bt4-x360.idx")
    casos.append(("partes do BT3 e do BT4 presentes: o BT4", conferir(exe, d, 0, BT4)))
    d = nova("bt4_estragado")
    _, idx = partes(d, "bt4-x360.idx")
    b = bytearray(idx.read_bytes())
    b[36] ^= 1
    idx.write_bytes(b)
    casos.append(("índice do BT4 adulterado: recusa de ilegível, não de ausente", conferir(exe, d, 4, BT4)))
    d = nova("bt4_sem_parte")
    c, _ = partes(d, "bt4-x360.idx")
    c[1].unlink()
    casos.append(("parte do BT4 faltando: recusa de ilegível", conferir(exe, d, 4, BT4)))
    d = nova("bt3_original_bt4_bom")
    imagem(d / "bt3-x360.iso", marca=False)
    partes(d, "bt4-x360.idx")
    casos.append(("BT3 por converter e BT4 bom: o BT4 (a recusa do BT3 não esconde a imagem boa)", conferir(exe, d, 0, BT4)))
    d = nova("bt3_original_bt4_ruim")
    imagem(d / "bt3-x360.iso", marca=False)
    _, idx = partes(d, "bt4-x360.idx")
    b = bytearray(idx.read_bytes())
    b[36] ^= 1
    idx.write_bytes(b)
    casos.append(("BT3 por converter e BT4 ruim: segue o pedido de conversão do BT3", conferir(exe, d, 1, BT3)))
    # A ordem das tentativas (BT4 primeiro) não muda a recusa mostrada sem nenhuma imagem boa, nem esconde a boa.
    def estragar(idx):
        b = bytearray(idx.read_bytes())
        b[36] ^= 1
        idx.write_bytes(b)
    d = nova("bt3_iso_e_partes")
    imagem(d / "bt3-x360.iso")
    partes(d, "bt3-x360.iso.idx")
    casos.append(("ISO e partes do BT3 presentes (sem BT4): a ISO", conferir(exe, d, 0, BT3)))
    d = nova("bt4_ruim_bt3_bom")
    imagem(d / "bt3-x360.iso")
    estragar(partes(d, "bt4-x360.idx")[1])
    casos.append(("BT4 ruim e BT3 bom: abre o BT3", conferir(exe, d, 0, BT3)))
    d = nova("bt4_ruim_bt3_partes_bom")
    partes(d, "bt3-x360.iso.idx")
    estragar(partes(d, "bt4-x360.idx")[1])
    casos.append(("BT4 ruim e partes do BT3 boas: abre as partes do BT3", conferir(exe, d, 0, BT3 + ".idx")))
    d = nova("bt3_ilegivel_bt4_bom")
    imagem(d / "bt3-x360.iso")
    troca(d / "bt3-x360.iso", 16 * SETOR, b"X")
    partes(d, "bt4-x360.idx")
    casos.append(("BT3 ilegível e BT4 bom: abre o BT4", conferir(exe, d, 0, BT4)))
    d = nova("duas_ruins_ilegiveis")
    imagem(d / "bt3-x360.iso")
    troca(d / "bt3-x360.iso", 16 * SETOR, b"X")
    estragar(partes(d, "bt4-x360.idx")[1])
    casos.append(("as duas ruins (ilegíveis): a recusa do BT3, como antes", conferir(exe, d, 4, BT3)))
    d = nova("partes_ruins_bt4_ruim")
    estragar(partes(d, "bt3-x360.iso.idx")[1])
    estragar(partes(d, "bt4-x360.idx")[1])
    casos.append(("partes do BT3 e BT4 ruins: a recusa das partes do BT3, como antes", conferir(exe, d, 4, BT3 + ".idx")))
    d = nova("so_bt3_original")
    imagem(d / "bt3-x360.iso", marca=False)
    casos.append(("só o BT3 por converter: pedido de conversão", conferir(exe, d, 1, BT3)))
    d = nova("partes_original_bt4_ruim")
    imagem(d / "x.iso", marca=False)
    estragar(partes(d, "bt4-x360.idx")[1])
    casos.append(("BT4 ruim e uma .iso original qualquer: o pedido de conversão passa na frente", conferir(exe, d, 1, "game:\\x.iso")))
    d = nova("bt4_e_outra_iso")
    imagem(d / "x.iso")
    casos.append(("sem nome público, uma .iso qualquer ainda vale", conferir(exe, d, 0, "game:\\x.iso")))
    shutil.rmtree(pasta / "so_bt4")
    for n in ("so_bt3_partes", "so_bt3", "nenhuma", "nenhuma_outras", "as_duas", "as_duas_partes", "bt4_estragado",
              "bt4_sem_parte", "bt3_original_bt4_bom", "bt3_original_bt4_ruim", "bt3_iso_e_partes", "bt4_ruim_bt3_bom", "bt4_ruim_bt3_partes_bom",
              "bt3_ilegivel_bt4_bom", "duas_ruins_ilegiveis", "partes_ruins_bt4_ruim", "so_bt3_original",
              "partes_original_bt4_ruim", "bt4_e_outra_iso"):
        shutil.rmtree(pasta / n, ignore_errors=True)
    return casos


def troca(p, pos, b):
    with p.open("r+b") as f:
        f.seek(pos)
        f.write(b)


def compilar(raiz, pasta, fonte=None, teste=None):
    exe = pasta / "teste_iso"
    cc = ["powerpc-linux-gnu-gcc", "-static", "-fsigned-char"] if PPC else [os.environ.get("CC", "gcc")]
    subprocess.run(cc + ["-std=gnu89", "-Wdeclaration-after-statement",
                    "-Wall", "-Wextra", "-Werror", "-Wno-stringop-truncation", "-O2",
                    "-I" + str(raiz / "port/x360/src/som/teste/xtl"),
                    "-I" + str(raiz / "port/x360/src"), "-I" + str(raiz / "port/x360/conv"),
                    str(fonte or raiz / "port/x360/src/iso360.c"),
                    *([] if teste is False else [str(teste or raiz / "port/x360/src/teste_iso/teste_iso.c")]),
                    *(str(raiz / "port/x360/conv" / f) for f in
                      ("iso_conjunto.c", "iso_partes.c", "iso_imagem.c", "catalogo.c", "iso_sha.c", "hibrido.c", "hibrido_ler.c", "mods.c")), str(raiz / "port/x360/src/teste_iso/mods_ausentes.c"), "-lpthread", "-o", str(exe)], check=True)
    return exe


def conferir(exe, pasta, motivo, nome, explicita=None):
    env = os.environ.copy()
    env.pop("BT3_ISO", None)
    env["TESTE_GAME"] = str(pasta)
    if explicita is not None:
        env["BT3_ISO"] = str(explicita)
    return subprocess.run((["qemu-ppc"] if PPC else []) + [str(exe), str(motivo), str(nome)], env=env, capture_output=True, text=True, timeout=10)


def exigir(r, caso):
    if r.returncode:
        raise ValueError(f"{caso}:\n{r.stdout}\n{r.stderr}")
    print(f"ok: {caso}", flush=True)


def rodada(exe, pasta, anunciar=True):
    casos = []
    p = pasta / "teste.iso"

    def caso(nome, motivo, **kw):
        imagem(p, **kw)
        casos.append((nome, conferir(exe, pasta, motivo, p, p)))

    caso("USA convertida", 0)
    caso("USA original", 1, marca=False)
    caso("outra região sem marca", 3, volume=b"SLES_54945", marca=False,
         cnf=CNF.replace(b"SLUS_216.78", b"SLES_549.45"))
    caso("marca em outra região", 3, volume=b"SLES_54945")
    caso("volume USA com BOOT2 de outra região", 3, cnf=CNF.replace(b"SLUS_216.78", b"SLES_549.45"))
    caso("BOOT2 USA com volume diferente", 3, volume=b"OUTRO_DISCO")
    caso("revisão diferente", 3, cnf=CNF.replace(b"1.00", b"2.00"))
    caso("volume de outra revisão", 3, setores=TAMANHO // SETOR + 1)
    caso("SYSTEM.CNF com espaços e LF", 0,
         cnf=b"\tBOOT2= cdrom0:\\SLUS_216.78;1 \nVER=1.00\nVMODE=NTSC\n")
    caso("SYSTEM.CNF com chave repetida", 3, cnf=CNF + b"VER = 1.00\n")
    caso("valor de BOOT2 incompleto", 3, cnf=CNF.replace(b";1", b""))
    for nome, pos, b in [
        ("PVD inválido", 16 * SETOR, b"X"),
        ("versão do PVD inválida", 16 * SETOR + 6, b"\2"),
        ("ordens do volume diferentes", 16 * SETOR + 84, b"\1"),
        ("setor inválido", 16 * SETOR + 129, b"\4"),
        ("raiz fora do volume", 16 * SETOR + 158, duplo(0xFFFFFFFF)),
        ("registro curto", 18 * SETOR, b"\1"),
        ("nome cruza registro", 18 * SETOR + 32, b"\xff"),
        ("SYSTEM.CNF fora do volume", 18 * SETOR + 68 + 2, duplo(0xFFFFFFFF)),
        ("SYSTEM.CNF acima do limite", 18 * SETOR + 68 + 10, duplo(1025)),
        ("SYSTEM.CNF ausente", 18 * SETOR + 68 + 33, b"X"),
        ("SYSTEM.CNF com nulo", 20 * SETOR + 5, b"\0"),
        ("marca desconhecida", MARCA, b"X"),
        ("tamanho da marca inválido", MARCA + 20, struct.pack("<I", 1)),
        ("tamanho da origem inválido", MARCA + 24, struct.pack("<Q", 1)),
    ]:
        imagem(p)
        troca(p, pos, b)
        casos.append((nome, conferir(exe, pasta, 4, p, p)))
    imagem(p)
    prefixo = registro(b"X" * 220, 20, 1) * 8
    assert len(prefixo) == 2032
    troca(p, 18 * SETOR, prefixo + b"\xff" + b"\0" * 15)
    casos.append(("registro cruza setor", conferir(exe, pasta, 4, p, p)))
    for tam in (0, 16 * SETOR + 6, MARCA + 128, TAMANHO - 1):
        imagem(p)
        with p.open("r+b") as f:
            f.truncate(tam)
        casos.append((f"truncada em {tam}", conferir(exe, pasta, 4, p, p)))
    for versao in (0, 1, 2, 3, 5, 0xFFFFFFFF):
        imagem(p)
        troca(p, MARCA + 16, struct.pack("<I", versao))
        casos.append((f"conversão versão {versao} recusada", conferir(exe, pasta, 1, p, p)))
    p.unlink()
    casos.append(("caminho explícito ausente", conferir(exe, pasta, 2, p, p)))
    casos.append(("sem ISO mostra caixa com nome esperado", conferir(exe, pasta, 2, "game:\\bt3-x360.iso")))
    a, b, c = (pasta / n for n in ("a.iso", "b.iso", "c.iso"))
    imagem(a, marca=False)
    imagem(b, base=36)
    casos.append(("original antes da convertida", conferir(exe, pasta, 0, "game:\\b.iso")))
    casos.append(("BT3_ISO original não busca alternativa", conferir(exe, pasta, 1, a, a)))
    casos.append(("BT3_ISO ausente não busca alternativa", conferir(exe, pasta, 2, p, p)))
    casos.append(("BT3_ISO convertida", conferir(exe, pasta, 0, b, b)))
    imagem(a, base=40)
    imagem(b, marca=False)
    casos.append(("convertida antes da original", conferir(exe, pasta, 0, "game:\\a.iso")))
    troca(a, 16 * SETOR, b"X")
    imagem(c, base=44)
    casos.append(("inválida e original antes da convertida", conferir(exe, pasta, 0, "game:\\c.iso")))
    c.unlink()
    casos.append(("sem convertida prefere orientar USA original", conferir(exe, pasta, 1, "game:\\b.iso")))
    b.unlink()
    casos.append(("busca só com imagem inválida", conferir(exe, pasta, 4, "game:\\a.iso")))
    imagem(a, volume=b"OUTRA_REGIAO")
    casos.append(("busca só com região incompatível", conferir(exe, pasta, 3, "game:\\a.iso")))
    imagem(b)
    nome_publico = pasta / "bt3-x360.iso"
    imagem(nome_publico, base=52)
    casos.append(("nome público preferido à outra convertida", conferir(exe, pasta, 0, "game:\\bt3-x360.iso")))
    nome_publico.unlink()
    b.unlink()
    a.unlink()
    casos += nomes_das_imagens(exe, pasta)
    # Só partes na pasta: uma recusa informativa do manifesto não pode
    # desaparecer quando bt3-x360.iso está ausente.
    parte, manifesto = pasta / 'bt3-x360.000', pasta / 'bt3-x360.idx'
    # O índice v2 do conjunto dos conversores (iso_partes.c): o mesmo formato da 1.2.0 com o SHA256 lógico.
    manifesto.write_bytes(indice(TAMANHO, 0xfff00000, bytes(32)))
    imagem(parte, cnf=CNF.replace(b'SLUS_216.78', b'SLES_549.45'))
    casos.append(('manifesto recusado sem ISO única conserva motivo e caminho',
                  conferir(exe, pasta, 3, 'game:\\bt3-x360.idx')))
    imagem(parte)
    casos.append(('só manifesto compatível carrega', conferir(exe, pasta, 0, 'game:\\bt3-x360.idx')))
    manifesto.unlink(); parte.unlink()
    for nome, r in casos:
        if anunciar:
            exigir(r, nome)
        elif r.returncode:
            return r
    return None


def textos(raiz, pasta):
    fonte = (raiz / "port/x360/src/iso_avisos.h").read_text()
    principal = (raiz / "port/x360/src/f2/main360.cpp").read_text()
    if 'Iso_Aviso(motivo, &kTitulo, &kTexto);' not in principal:
        raise ValueError("interface não usa os textos conferidos")
    programa = pasta / "textos.c"
    programa.write_text(r'''#include <wchar.h>
#include <stdio.h>
#include <string.h>
#include "iso_avisos.h"
int main(void) {
    const wchar_t *titulo, *texto;
    const char *progresso[] = {
        "Checking ISO...", "Copying ISO...", "Converting ISO...", "Verifying ISO...", "Finishing..."
    };
    int i;
    if (wcscmp(ISO_CONV_TITULO, L"Convert ISO") ||
        wcscmp(ISO_CONV_PERGUNTA, L"Convert this BT3 USA based ISO for Xbox 360? Free space must exceed the ISO size, and your original will be kept.") ||
        wcscmp(ISO_CONV_SIM, L"Convert") || wcscmp(ISO_CONV_NAO, L"Cancel") || wcscmp(ISO_CONV_OK, L"OK") ||
        wcscmp(ISO_CONV_SUCESSO, L"ISO ready") ||
        wcscmp(ISO_CONV_PRONTA, L"Conversion complete. The game will restart.") ||
        wcscmp(ISO_CONV_ESPACO_TITULO, L"Not enough space") ||
        wcscmp(ISO_CONV_ESPACO, L"Free more space than the ISO size in the game drive and try again.") ||
        wcscmp(ISO_CONV_FALHA_TITULO, L"Conversion failed") ||
        wcscmp(ISO_CONV_FALHA, L"This ISO contains unsupported or damaged data. Check your source ISO and storage, then try again.") ||
        wcscmp(ISO_CONV_DESTINO, L"Converted files already exist or temporary files could not be created. Keep your original and free the reserved output names.") ||
        wcscmp(ISO_CONV_HIBRIDO, L"Unsupported ISO detected. This ISO contains modified files that are not part of a verified profile. They will be loaded through the experimental compatibility path.") ||
        strcmp(ISO_CONV_AGUARDE, "Please wait. Do not turn off the console.") ||
        sizeof(ISO_CONV_PROGRESSO) / sizeof(ISO_CONV_PROGRESSO[0]) != 5) return 1;
    for (i = 0; i < 5; i++)
        if (strcmp(ISO_CONV_PROGRESSO[i], progresso[i])) return 1;
    for (i = 1; i <= 4; i++) {
        Iso_Aviso(i, &titulo, &texto);
        if (wcsstr(texto, L"ambiente.txt") || wcsstr(texto, L"environment.txt") || wcsstr(texto, L"BT3_ISO")) return 1;
        /* A original e a versão não suportada ensinam a conversão no PC e o nome da convertida. */
        if ((i == 1 || i == 3) && (!wcsstr(texto, L"all converted files") || !wcsstr(texto, L"root of the game folder") ||
                                   !wcsstr(texto, L"pc-converter folder"))) return 1;
        /* A ausente e a ilegível (1/11/2026) nunca citam o nome reservado da convertida. */
        if ((i == 2 || i == 4) && wcsstr(texto, L"bt3-x360")) return 1;
    }
    Iso_Aviso(2, &titulo, &texto);
    if (wcscmp(titulo, L"ISO not found") ||
        wcscmp(texto, L"No ISO in the game folder. Copy your source ISO or all converted files next to default.xex.")) return 1;
    Iso_Aviso(4, &titulo, &texto);
    if (wcscmp(titulo, L"Cannot read ISO") ||
        wcscmp(texto, L"The ISO in the game folder is unreadable, incomplete or damaged.")) return 1;
    Iso_Aviso(1, &titulo, &texto);
    if (wcscmp(titulo, L"ISO conversion required")) return 1;
    /* O complemento de equipamentos do BT4 corrompido (12/11/2026): o arquivo, onde está e o que fazer, sem citar ISO. */
    Iso_Aviso(ISO_COMPLEMENTO_BT4, &titulo, &texto);
    if (wcscmp(titulo, L"Equipment save damaged") ||
        wcscmp(texto, L"The file native-bt4-custom.bin in your saves folder is damaged. Restore a good copy or delete it, then start the game again.") ||
        wcsstr(texto, L"ISO")) return 1;
    puts("textos: tudo certo");
    return 0;
}
''')
    def executar(d):
        exe = d / "textos"
        subprocess.run([os.environ.get("CC", "gcc"), "-std=c89", "-Wall", "-Wextra", "-Werror",
                        "-I"+str(d), "-I"+str(raiz / "port/x360/src"), str(programa), "-o", str(exe)], check=True)
        return subprocess.run([str(exe)], capture_output=True)
    if executar(pasta).returncode:
        raise ValueError("textos públicos incompatíveis")
    for j, (de, para) in enumerate([("root of the game folder", "ambiente.txt"),
                                  ("root of the game folder", "environment.txt"),
                                  ("No ISO in the game folder.", "No ISO found."),
                                  ("Unsupported ISO detected.", "Modified ISO detected."),
                                  ("next to default.xex.\";", "next to default.xex as bt3-x360.iso.\";"),
                                  ("unreadable, incomplete or damaged.", "damaged. Copy bt3-x360.iso again."),
                                  ("ISO conversion required", "Unsupported converted ISO version"),
                                  ("pc-converter folder", "instalador-antigo"),
                                  ('L"Convert ISO"', 'L"Prepare ISO"'),
                                  ("Free space must exceed the ISO size,", "It needs 3 GB,"),
                                  ("This ISO contains unsupported or damaged data.", "The ISO failed."),
                                  ("Check your source ISO and storage, then try again.", "Check bt3xbx.log for the reason."),
                                  ("Converted files already exist", "Output exists"),
                                  ("Equipment save damaged", "Save damaged"),
                                  ("Restore a good copy or delete it", "Restore a good copy of the ISO"),
                                  ("in your saves folder", "in the game folder")]):
        if de not in fonte:
            raise ValueError("mutação dos textos: trecho ausente: "+de)
        d = pasta / f"texto{j}"
        d.mkdir()
        (d / "iso_avisos.h").write_text(fonte.replace(de, para))
        if executar(d).returncode != 1:
            raise ValueError("verificador dos textos aceitou mutante: "+de)
        print("ok: texto estragado recusado: "+de, flush=True)


def diagnosticos(raiz, pasta):
    # A identificação integral de uma modificada pede os executáveis do jogo.
    # Aqui isolamos só tem_marca, mantendo sua leitura real sobre o arquivo lógico.
    fonte = pasta / 'diagnosticos.c'
    fonte.write_text(f'''#include "{raiz / 'port/x360/src/iso360.c'}"
#define main programa_avisos
#include "{raiz / 'port/x360/src/teste_iso/teste_iso.c'}"
#undef main
int main(int argc, char **argv) {{
    int r;
    LARGE_INTEGER t;
    if (argc != 3) return 2;
    sIso = CreateFile(argv[1], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (sIso == INVALID_HANDLE_VALUE || !GetFileSizeEx(sIso, &t)) return 2;
    sIsoTam = t.QuadPart;
    r = tem_marca(argv[1]);
    CloseHandle(sIso);
    return r != atoi(argv[2]);
}}
''')
    exe = compilar(raiz, pasta, fonte, teste=False)
    p = pasta / 'diagnosticos.iso'

    def validar_log(codigo, log, texto):
        if codigo or texto not in log:
            raise ValueError(f'diagnóstico ausente: {texto}: {log}')

    def conferir_log(esperado, texto):
        r = subprocess.run((["qemu-ppc"] if PPC else []) + [str(exe), str(p), str(esperado)], capture_output=True,
                           text=True, timeout=30)
        validar_log(r.returncode, r.stdout, texto)
        # O mesmo comparador tem de recusar a linha ausente numa cópia.
        try:
            validar_log(r.returncode, r.stdout.replace(texto, 'linha adulterada'), texto)
        except ValueError:
            pass
        else:
            raise ValueError('comparador do diagnóstico aceitou cópia alterada')
        print(f'ok: diagnóstico {texto}; linha adulterada recusada', flush=True)

    imagem(p, marca=False)
    conferir_log(0, 'região zerada como na original')
    troca(p, MARCA, b'X')
    conferir_log(-1, 'bytes desconhecidos')
    imagem(p)
    troca(p, MARCA + 16, struct.pack('<I', 5))
    conferir_log(-2, 'conversão versão 5, esperada 4')
    imagem(p, marca=False)
    with p.open('r+b') as f:
        f.truncate(TAMANHO + SETOR)
    troca(p, 80, struct.pack('<16sIIQ', b'BT3X360-ISO', 4, 512, TAMANHO + SETOR).ljust(512, b'\0'))
    conferir_log(-2, 'conversão versão 4, esperada 5')
    p.unlink()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--raiz", type=Path, default=RAIZ)
    ap.add_argument("--conferir", type=Path, help="confere uma imagem sintética já criada, esperando convertida")
    ap.add_argument("--ppc", action="store_true", help="PowerPC no qemu-ppc (dentro de ~/vez.sh)")
    args = ap.parse_args()
    global PPC
    PPC = args.ppc
    with tempfile.TemporaryDirectory(prefix="f8-avisos-") as t:
        pasta = Path(t)
        exe = compilar(args.raiz, pasta)
        if args.conferir:
            p = args.conferir.resolve()
            exigir(conferir(exe, pasta, 0, p, p), "imagem fornecida")
            return
        rodada(exe, pasta)
        textos(args.raiz, pasta)
        diagnosticos(args.raiz, pasta)
        # Entrada estragada: o mesmo verificador externo precisa recusar, com código 1, uma cópia sintética.
        p = pasta / "estragada.iso"
        imagem(p)
        troca(p, 16 * SETOR, b"X")
        r = subprocess.run([os.sys.executable, __file__, "--raiz", str(args.raiz), "--conferir", str(p)] +
                           (["--ppc"] if PPC else []),
                           capture_output=True, text=True, timeout=30)
        if r.returncode != 1 or "FALHA:" not in r.stderr:
            raise ValueError("o verificador não recusou a cópia estragada em execução")
        print("ok: verificador externo visto falhando na cópia estragada", flush=True)
        p.unlink()
        fonte = (args.raiz / "port/x360/src/iso360.c").read_text()
        mutantes = [
            ("volume ignorado", 'usa = memcmp(pvd + 40, "SLUS_21678", 10) == 0;', 'usa = 1;'),
            ("BOOT2 ignorado", '!cnf_valor(cnf, "BOOT2", "cdrom0:\\\\SLUS_216.78;1")', '0'),
            ("revisão ignorada", '!cnf_valor(cnf, "VER", "1.00")', '0'),
            ("tamanho ignorado", 'sIsoTam < sVolumeTam', 'sIsoTam < 0'),
            ("versão dispensada", 'le32(m + 16) != (modificada?ISO_MARCA_MOD_VERSAO:ISO_MARCA_VERSAO)', '0'),
            ("nome público ignorado", 'tentar("game:\\\\" ISO_NOME)', 'ISO_AUSENTE'),
            ("marca dispensada", 'marca > 0 ? ISO_OK', 'marca >= 0 ? ISO_OK'),
            ("busca para na primeira", 'while (FindNextFile(h, &d))', 'while (0 && FindNextFile(h, &d))'),
            ("nome do BT4 ignorado", 'tentar("game:\\\\" ISO_NOME_BT4_IDX)', 'ISO_AUSENTE'),
            ("BT3 antes do BT4", """m_bt4 = tentar("game:\\\\" ISO_NOME_BT4_IDX);
        if (m_bt4 == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\\\" ISO_NOME_BT4_IDX); goto carregar; }
        /* O nome público do BT3, mesmo com outras imagens na pasta. */
        m_iso = tentar("game:\\\\" ISO_NOME);
        if (m_iso == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\\\" ISO_NOME); goto carregar; }
""", """m_iso = tentar("game:\\\\" ISO_NOME);
        if (m_iso == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\\\" ISO_NOME); goto carregar; }
        m_bt4 = tentar("game:\\\\" ISO_NOME_BT4_IDX);
        if (m_bt4 == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\\\" ISO_NOME_BT4_IDX); goto carregar; }
"""),
            ("partes do BT3 antes da ISO do BT3", """m_iso = tentar("game:\\\\" ISO_NOME);
        if (m_iso == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\\\" ISO_NOME); goto carregar; }
        /* Partes do BT3 preparadas no PC: o índice é a entrada do transporte. */
        m_idx = tentar("game:\\\\" ISO_NOME ".idx");
        if (m_idx == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\\\" ISO_NOME ".idx"); goto carregar; }
""", """m_idx = tentar("game:\\\\" ISO_NOME ".idx");
        if (m_idx == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\\\" ISO_NOME ".idx"); goto carregar; }
        m_iso = tentar("game:\\\\" ISO_NOME);
        if (m_iso == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\\\" ISO_NOME); goto carregar; }
"""),
            ("partes do BT3 ignoradas", 'm_idx = tentar("game:\\\\" ISO_NOME ".idx");', 'm_idx = ISO_AUSENTE;'),
            ("BT4 recusado esconde as imagens do BT3", 'if (m_bt4 == ISO_OK) { sRecusada', 'if (m_bt4 != ISO_AUSENTE) { sRecusada'),
            ("recusa do BT4 escondida", 'if (m_bt4 != ISO_AUSENTE && sRecusada == ISO_AUSENTE) {', 'if (0) {'),
            ("BT4 apaga a recusa do BT3", 'if (m_bt4 != ISO_AUSENTE && sRecusada == ISO_AUSENTE) {', 'if (m_bt4 != ISO_AUSENTE) {'),
            ("recusa das partes do BT3 escondida", 'if (m_idx != ISO_AUSENTE && sRecusada == ISO_AUSENTE) {', 'if (0) {'),
            ("recusa segue a ordem das tentativas (BT4 na frente)", 'sRecusada = m_iso;\n        strcpy(sNomeIso, "game:\\\\" ISO_NOME);',
             'sRecusada = m_bt4 != ISO_AUSENTE ? m_bt4 : m_iso;\n        strcpy(sNomeIso, m_bt4 != ISO_AUSENTE ? "game:\\\\" ISO_NOME_BT4_IDX : "game:\\\\" ISO_NOME);'),
            ("recusa do conjunto híbrido escondida", 'if (m_man != ISO_AUSENTE && sRecusada == ISO_AUSENTE) {', 'if (0) {'),
        ]
        for i, (nome, de, para) in enumerate(mutantes):
            if fonte.count(de) != 1:
                raise ValueError(f"mutação {nome}: trecho não é único")
            d = pasta / f"mutante{i}"
            d.mkdir()
            f = d / "iso360.c"
            mutado = fonte.replace(de, para)
            if nome == "tamanho ignorado":
                mutado = mutado.replace('sIsoTam < sVolumeTam', 'sIsoTam < 0').replace('sIsoTam % SETOR', '0')
            f.write_text(mutado)
            prog = compilar(args.raiz, d, f)
            r = rodada(prog, d, anunciar=False)
            if r is None or r.returncode != 1 or "FALHA:" not in r.stdout:
                raise ValueError(f"mutante não acusado em execução: {nome}")
            print(f"ok: mutante acusado: {nome}; " + next(l for l in r.stdout.splitlines() if "FALHA:" in l), flush=True)
    print("teste_iso_avisos: tudo certo", flush=True)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, subprocess.SubprocessError) as e:
        print(f"FALHA: {e}", file=os.sys.stderr)
        raise SystemExit(1)
