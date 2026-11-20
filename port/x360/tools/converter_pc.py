#!/usr/bin/env python3
"""Converts your own game ISO for the Xbox 360 port: BT3 USA (SLUS-21678) or BT4 Beta 14 Rev2 English.

Usage: converter_pc.py [ISO [OUTPUT_FOLDER]] [--conv-tool PATH] [--conversor PATH] [--catalogo PATH]

Finds out which game the ISO is, shows the free space it needs, runs convert_iso.py (BT3) or imagem_bt4.py (BT4)
and says what to copy to the console. Without ISO it asks for the path. The output folder defaults to x360-bt3 or
x360-bt4 next to the ISO. The packs (pacote_pc.py) run this through converter.bat (Windows, with the embedded Python)
or converter.sh (Linux, with the system python3), with the converter built by conv_windows.sh or conv_linux.sh; from
the source tree on Linux it uses port/build/conv_bt4.so when it exists and otherwise builds the library with gcc.
"""
# (Mensagens em inglês: é o que o jogador lê. Os scripts que fazem a conversão continuam como são e são chamados como
# programas, com a mesma linha de comando de quem os roda à mão.)
import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import threading
import time

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[2]
sys.path.insert(0, str(AQUI))

import convert_iso  # noqa: E402

WINDOWS = os.name == "nt"
LANCADOR = "converter.bat" if WINDOWS else "sh converter.sh"
GIB = 1024 ** 3
# A cauda da imagem do BT4 (json, roster e as duas tabelas) mais o índice: bem menos que isto.
FOLGA_BT4 = 64 * 1024 * 1024


class Recusa(Exception):
    pass


def gb(n):
    return f"{n / GIB:.1f} GB"


def pedir_iso():
    try:
        texto = input("Drag your ISO onto this window (or type its path) and press Enter: ")
    except EOFError:
        texto = ""
    texto = texto.strip().strip('"').strip()
    if not texto:
        raise Recusa("no ISO given")
    return Path(texto)


def identificar(iso, tool, catalogo=False):
    """('bt3', bytes necessários) ou ('bt4', bytes necessários); Recusa se não é nenhum dos dois. A família vem do
    conteúdo (os executáveis do BT3 USA ou os três programas da B14 Rev2), não do tamanho: uma BT3 modificada de outro
    tamanho é BT3 (convert_iso.py a manda ao caminho híbrido). Com o catálogo do BT4, uma B14 Rev2 que muda o tamanho
    das entradas também é BT4 (o DBZ4 pela identidade mascarada, imagem_bt4.identificar_revisao)."""
    tamanho = iso.stat().st_size
    if tamanho != convert_iso.TAMANHO:
        try:
            with iso.open("rb") as f:
                convert_iso.exigir_executaveis(f, convert_iso.inventario(f))
        except (ValueError, OSError, struct.error, IndexError, KeyError, UnicodeError):
            pass  # não é o BT3 USA pelo conteúdo: segue para o BT4
        else:
            # O conjunto em partes num temporário e, ao mesmo tempo, a cópia publicada (ISO única ou partes), mais o
            # manifesto.
            return "bt3", 2 * (tamanho + FOLGA_BT4)
    if tamanho == convert_iso.TAMANHO:
        # O convert_iso.py confere MD5 e SHA256 antes de escrever qualquer coisa; aqui só a conta do espaço:
        # a cópia da ISO e, no temporário, os originais e os convertidos de cada arquivo que muda.
        try:
            with iso.open("rb") as f:
                entradas = convert_iso.inventario(f)
                nomes = convert_iso.selecionados(str(tool), entradas)
            return "bt3", convert_iso.TAMANHO + 2 * sum(entradas[n][1] for n in nomes)
        except (ValueError, OSError, subprocess.CalledProcessError):
            return "bt3", 2 * convert_iso.TAMANHO
    import imagem_bt4
    try:
        origem = imagem_bt4.Origem(iso)
    except OSError as e:
        raise Recusa(f"cannot read the ISO: {e}") from None
    try:
        imagem_bt4.identificar_revisao(imagem_bt4.Iso9660(origem), tamanhos_livres=catalogo)
    except ValueError:
        raise Recusa("this ISO is neither the BT3 USA release (SLUS-21678) nor the BT4 Beta 14 Rev2 English; "
                     "other versions are not supported") from None
    finally:
        origem.fechar()
    # A imagem lógica inteira num temporário e, ao mesmo tempo, as partes copiadas dela.
    return "bt4", 2 * (tamanho + FOLGA_BT4)


def livre(pasta):
    p = pasta
    while not p.exists():
        p = p.parent
    return shutil.disk_usage(p).free


def rodar(comando):
    """Roda um dos scripts mostrando cada linha com o tempo; sem linha por um minuto, diz que continua."""
    t0 = time.time()
    ultima = [t0]
    trava = threading.Lock()
    fim = threading.Event()

    def mostrar(linha):
        with trava:
            m, s = divmod(int(time.time() - t0), 60)
            print(f"  [{m:3d}:{s:02d}] {linha}", flush=True)
            ultima[0] = time.time()

    def vigia():
        while not fim.wait(5):
            if time.time() - ultima[0] >= 60:
                mostrar("... still working")

    ambiente = dict(os.environ, PYTHONUNBUFFERED="1")
    p = subprocess.Popen([sys.executable, "-X", "utf8", "-u", *map(str, comando)], stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", env=ambiente)
    t = threading.Thread(target=vigia, daemon=True)
    t.start()
    try:
        for linha in p.stdout:
            mostrar(linha.rstrip())
        return p.wait(), time.time() - t0
    finally:
        fim.set()
        if p.poll() is None:
            # Ctrl+C chega também ao script, que apaga o que criou; só se ele não sair se mata o processo.
            try:
                p.wait(timeout=60)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()


def executar(a):
    iso = a.iso if a.iso is not None else pedir_iso()
    iso = Path(str(iso).strip().strip('"')).absolute()
    if not iso.is_file():
        raise Recusa(f"file not found: {iso}")
    tool = a.conv_tool or RAIZ / ("port/build/conv_tool.exe" if WINDOWS else "port/build/conv_tool")
    if a.conversor:
        conversor = a.conversor
    elif WINDOWS:
        conversor = RAIZ / "port/build/conv_bt4.dll"
    else:
        so = RAIZ / "port/build/conv_bt4.so"
        conversor = so if so.is_file() else None
    # O catálogo do BT4 (só hashes e nomes de formato; o pacote leva): com ele, uma BT4 modificada sai como imagem
    # modificada e a B14 Rev2 continua saindo como a normal. Sem ele, o caminho da 1.2.0.
    catalogo = a.catalogo or RAIZ / "port/build/catalogo-bt4.cat"
    if not tool.is_file():
        raise Recusa(f"the converter is missing: {tool}")
    if conversor is not None and not conversor.is_file():
        raise Recusa(f"the converter library is missing: {conversor}")
    print(f"ISO: {iso}")
    print("checking which game this is...", flush=True)
    jogo, precisa = identificar(iso, tool, catalogo.is_file())
    nome = {"bt3": "Budokai Tenkaichi 3 USA (SLUS-21678)", "bt4": "Budokai Tenkaichi 4 Beta 14 Rev2 English"}[jogo]
    print(f"game: {nome}")
    saida = (a.saida if a.saida is not None else iso.parent / f"x360-{jogo}").absolute()
    alvos = ["bt3-x360.iso"] if jogo == "bt3" else ["bt4-x360.000", "bt4-x360.001", "bt4-x360.idx"]
    # Uma BT3 modificada que não cabe numa parte sai em partes (bt3-x360.000... e bt3-x360.idx); um BT4 modificado que
    # cresce pode passar de duas partes (bt4-x360.002...).
    possiveis = alvos + [f"{jogo}-x360.idx"] + [f"{jogo}-x360.{i:03}" for i in range(16)]
    ja = [n for n in possiveis if os.path.lexists(saida / n)]
    if ja:
        raise Recusa(f"{saida / ja[0]} already exists; move or delete it first")
    tem = livre(saida)
    print(f"output folder: {saida}")
    print(f"free space needed during the conversion: {gb(precisa)} (free there now: {gb(tem)})", flush=True)
    if tem < precisa:
        raise Recusa("not enough free space; free some space or give another output folder: "
                     f"{LANCADOR} ISO OUTPUT_FOLDER")
    criou = not saida.exists()
    try:
        saida.mkdir(parents=True, exist_ok=True)
    except OSError as e:
        raise Recusa(f"cannot create the output folder ({e}); give another one: {LANCADOR} ISO OUTPUT_FOLDER") \
            from None
    try:
        if jogo == "bt3":
            print("converting (this takes several minutes; the last line must be \"all done\")", flush=True)
            rc, segundos = rodar([AQUI / "convert_iso.py", iso, saida / "bt3-x360.iso", "--conv-tool", tool])
            if rc == 0 and not (saida / "bt3-x360.iso").is_file() and (saida / "bt3-x360.idx").is_file():
                alvos = sorted(n.name for n in saida.glob("bt3-x360.[0-9][0-9][0-9]")) + ["bt3-x360.idx"]
            ok = rc == 0 and all((saida / n).is_file() for n in alvos)
        else:
            print("converting (this takes a while; progress every 10000 of 116678 entries)", flush=True)
            comando = [AQUI / "imagem_bt4.py", iso, saida / "bt4-x360"]
            if conversor is not None:
                comando += ["--conversor", conversor]
            if catalogo.is_file():
                comando += ["--catalogo", catalogo]
            rc, segundos = rodar(comando)
            if rc == 0:
                alvos = sorted(n.name for n in saida.glob("bt4-x360.[0-9][0-9][0-9]")) + ["bt4-x360.idx"]
            ok = rc == 0 and len(alvos) >= 3 and all((saida / n).is_file() for n in alvos)
    except BaseException:
        if criou and saida.is_dir() and not any(saida.iterdir()):
            saida.rmdir()
        raise
    if not ok:
        if criou and saida.is_dir() and not any(saida.iterdir()):
            saida.rmdir()
        raise Recusa("the conversion failed (see the lines above); nothing usable was left behind")
    m, s = divmod(int(segundos), 60)
    print()
    print(f"Done in {m} min {s:02d} s.")
    if jogo == "bt3" and alvos == ["bt3-x360.iso"]:
        print(f"Copy bt3-x360.iso from {saida} into the game folder on the console (next to default.xex).")
    elif jogo == "bt3":
        print(f"Copy the {len(alvos)} files in {saida} ({', '.join(alvos)}) into the game folder on the console "
              "(next to default.xex). Nothing else is needed.")
    else:
        # PROPOSTA, pendente da auditoria do Lucas (frente D do conversor global): o número de partes do BT4 vem da
        # imagem (duas na B14 Rev2, mais num mod que cresce). O texto da 1.2.0 era "Copy the 3 files in {saida}
        # (bt4-x360.000, .001 and .idx) into the game folder on the console (next to default.xex). Nothing else is
        # needed."
        print(f"Copy the {len(alvos)} files in {saida} ({', '.join(alvos)}) into the game folder on the console "
              "(next to default.xex). Nothing else is needed.")
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("iso", type=Path, nargs="?", help="your ISO (asked for when missing)")
    p.add_argument("saida", type=Path, nargs="?", metavar="OUTPUT_FOLDER",
                   help="where to write the files (default: x360-bt3 or x360-bt4 next to the ISO)")
    p.add_argument("--conv-tool", type=Path, help="the conv_tool program (default: next to the scripts)")
    p.add_argument("--conversor", type=Path, help="the converter library for BT4 (default: conv_bt4.dll on Windows, conv_bt4.so on Linux if present)")
    p.add_argument("--catalogo", type=Path, help="the BT4 catalogue (default: catalogo-bt4.cat next to the converter, if present)")
    a = p.parse_args()
    sys.stdout.reconfigure(line_buffering=True)
    try:
        return executar(a)
    except Recusa as e:
        print(f"\nERROR: {e}", file=sys.stderr, flush=True)
        return 1
    except KeyboardInterrupt:
        print("\nstopped; nothing usable was left behind", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(main())
