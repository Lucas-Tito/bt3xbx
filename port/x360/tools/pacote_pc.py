#!/usr/bin/env python3
"""Monta o pacote do conversor de PC, para Windows ou para Linux: converter a própria ISO do BT3 USA ou do BT4 B14
Rev2 inglês sem instalar nada (no Linux, só o python3 que a distro já traz).

    pacote_pc.py --sistema windows|linux [--saida DIR] [--cache-python DIR] [--cache-zig DIR]

  --saida         onde gravar a pasta e o zip (padrão: local/pc-<sistema> desta árvore, fora do git)
  --cache-python  onde guardar o Python embutido baixado, só no Windows (padrão: local/pc-cache/python)
  --cache-zig     o venv do zig, o mesmo nos dois sistemas (padrão: local/pc-cache/zig-venv)

O pacote.py usa montar() deste arquivo para pôr as duas pastas na release (pc-converter/windows e pc-converter/linux).
O conteúdo de cada uma:

  converter.bat | converter.sh        o que o jogador roda (Windows: arrasta a ISO em cima; Linux: sh converter.sh ISO)
  LICENSE.txt, THIRD-PARTY.txt, licenses/
  python/                             (só Windows) o Python embutido oficial para Windows x86_64, com a licença dele
  tools/port/x360/tools/*.py          converter_pc.py, convert_iso.py, imagem_bt4.py e o que ele importa
  tools/port/x360/conv/*.c, *.h       os fontes do conversor: o convert_iso.py guarda na marca o hash deles
  tools/port/tools/                   extract_bt4.py, native_tables.py (e receitas), menu_font.py, do upstream
  tools/port/build/                   Windows: conv_tool.exe, conv_bt4.dll e conversor.exe; Linux: conv_tool e
                                      conversor (estáticos) e conv_bt4.so, compilados agora pelo conv_windows.sh ou
                                      pelo conv_linux.sh; e o catalogo-bt4.cat (o catálogo do BT4: só tamanhos, SHA256
                                      e nomes de formato, gerado pelo gerar_catalogo_bt4.py a partir da B14 Rev2 de quem
                                      monta e conferido pelo SHA256 fixado no imagem_bt4.py)

Os scripts e os fontes vão byte a byte como estão na árvore (o mesmo leiaute do repositório: os scripts acham o resto
por ele). Nenhum byte do jogo: só código, as receitas de tabelas do upstream (deslocamentos, não dados) e a arte de
botões do Kenney que já vai nos fontes. O zip sai com data e permissões fixas (no Linux, converter.sh e conv_tool 0755).
"""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[2]
sys.path.insert(0, str(AQUI))
import pacote_confere  # noqa: E402

PYTHON_VERSAO = "3.14.10"
PYTHON_ZIP = f"python-{PYTHON_VERSAO}-embed-amd64.zip"
PYTHON_URL = f"https://www.python.org/ftp/python/{PYTHON_VERSAO}/{PYTHON_ZIP}"
# O mesmo SHA-256 do SBOM publicado pelo python.org ao lado do zip (PYTHON_ZIP + ".spdx.json").
PYTHON_SHA256 = "90905e64a840557d8c1bc4f5b74db3d7ee85e3ffb217611cac1c7813acea4159"
ZIG_VERSAO = "0.17.1"  # o mesmo que conv_windows.sh e conv_linux.sh instalam
DATA_FIXA = (2026, 1, 1, 0, 0, 0)
SISTEMAS = ("windows", "linux")
# O que sai executável no zip do Linux (o resto é 0644).
EXECUTAVEIS = {"linux": ("converter.sh", "tools/port/build/conv_tool", "tools/port/build/conversor")}

# A lista branca é do verificador: o que o empacotador põe e o que o pacote_confere aceita são a mesma lista.
SCRIPTS = pacote_confere.PC_SCRIPTS

BAT = r"""@echo off
setlocal
rem Converts your own BT3 USA or BT4 Beta 14 Rev2 English ISO for the Xbox 360 port.
rem Drag the ISO onto this file, or run it and give the path. Optional second argument: the output folder.
title ISO converter for the Xbox 360 port
"%~dp0python\python.exe" -X utf8 "%~dp0tools\port\x360\tools\converter_pc.py" %*
set RC=%ERRORLEVEL%
if not defined NOPAUSE pause
exit /b %RC%
"""

SH = """#!/bin/sh
# Converts your own BT3 USA or BT4 Beta 14 Rev2 English ISO for the Xbox 360 port.
# Usage: sh converter.sh ISO [OUTPUT_FOLDER]   (without ISO it asks for the path)
AQUI=$(cd "$(dirname "$0")" && pwd)
if ! command -v python3 >/dev/null 2>&1; then
    echo "ERROR: python3 was not found. Install Python 3 with your system's package manager" >&2
    echo "(for example: sudo apt install python3, sudo pacman -S python or sudo dnf install python3)" >&2
    echo "and run this again." >&2
    exit 1
fi
chmod +x "$AQUI/tools/port/build/conv_tool" "$AQUI/tools/port/build/conversor" 2>/dev/null || true
exec python3 -X utf8 "$AQUI/tools/port/x360/tools/converter_pc.py" "$@"
"""

KENNEY = """3. Kenney Input Prompts
   The Xbox button art that the converter puts into the game's button sheet comes from
   Kenney's Input Prompts (CC0); see licenses/Kenney-Input-Prompts-License.txt.
"""

TERCEIROS = {
    "windows": """Third-party parts of the ISO converter for Windows
==================================================

The converter's own code is under the GNU Affero General Public License version 3 (AGPL-3.0) in
LICENSE.txt. Earlier versions were under the MIT licence; that notice is kept in
licenses/LICENSE-MIT.txt. The parts below were made by others and keep their own terms.

1. Python
   The python folder is the official embeddable Python {versao} for Windows x86_64, from
   python.org, unchanged. Its licence is python/LICENSE.txt.

2. Zig and MinGW-w64
   conv_tool.exe, conversor.exe and conv_bt4.dll were built with Zig {zig} (clang and the MinGW-w64 runtime
   it ships). Zig's licence is licenses/zig-LICENSE.txt; the parts of the MinGW-w64 runtime
   linked into the programs are in the public domain.

""" + KENNEY + """
This package contains none of the game's data: the converter reads it from your own ISO.
""",
    "linux": """Third-party parts of the ISO converter for Linux
================================================

The converter's own code is under the GNU Affero General Public License version 3 (AGPL-3.0) in
LICENSE.txt. Earlier versions were under the MIT licence; that notice is kept in
licenses/LICENSE-MIT.txt. The parts below were made by others and keep their own terms.

1. Zig and musl
   conv_tool, conversor and conv_bt4.so were built with Zig {zig} (clang and the compiler runtime it
   ships). Zig's licence is licenses/zig-LICENSE.txt. conv_tool and conversor are linked statically with the musl C
   library (MIT licence, licenses/musl-COPYRIGHT.txt). conv_bt4.so uses the C library of your
   system and the python3 of your system loads it; nothing of either is included here.

2. Kenney Input Prompts
   The Xbox button art that the converter puts into the game's button sheet comes from
   Kenney's Input Prompts (CC0); see licenses/Kenney-Input-Prompts-License.txt.

This package contains none of the game's data: the converter reads it from your own ISO.
""",
}


def baixar_python(cache):
    cache.mkdir(parents=True, exist_ok=True)
    zipado = cache / PYTHON_ZIP
    if not zipado.is_file() or hashlib.sha256(zipado.read_bytes()).hexdigest() != PYTHON_SHA256:
        print(f"baixando {PYTHON_URL}", flush=True)
        tmp = zipado.with_suffix(".tmp")
        with urllib.request.urlopen(PYTHON_URL, timeout=120) as r, tmp.open("wb") as f:
            shutil.copyfileobj(r, f)
        if hashlib.sha256(tmp.read_bytes()).hexdigest() != PYTHON_SHA256:
            tmp.unlink()
            raise SystemExit(f"{PYTHON_ZIP}: SHA-256 diferente do publicado; nada gravado")
        tmp.replace(zipado)
    return zipado


def compilar(sistema, venv, pasta, raiz):
    """Roda o conv_<sistema>.sh e devolve a versão do zig e os textos de licença que vão no pacote."""
    subprocess.run(["sh", str(raiz / f"port/x360/tools/conv_{sistema}.sh"), str(pasta), str(venv)], check=True)
    zig = subprocess.run([str(venv / "bin/python"), "-m", "ziglang", "version"], check=True,
                         capture_output=True, text=True).stdout.strip()
    pacote = next(venv.glob("lib/python*/site-packages/ziglang"))
    licencas = {"licenses/zig-LICENSE.txt": (pacote / "LICENSE").read_bytes()}
    if sistema == "linux":
        # o musl vai linkado estático no conv_tool: a licença dele acompanha o binário
        licencas["licenses/musl-COPYRIGHT.txt"] = (pacote / "lib/libc/musl/COPYRIGHT").read_bytes()
    return zig, licencas


def catalogo_bt4(raiz=RAIZ):
    """O catálogo do BT4 que o pacote leva: port/build/catalogo-bt4.cat da árvore (ou desta), gerado uma vez por
    gerar_catalogo_bt4.py a partir da B14 Rev2 de quem monta; só vale o do SHA256 fixado no imagem_bt4.py."""
    import imagem_bt4
    for base in (raiz, RAIZ):
        p = base / "port/build" / imagem_bt4.CATALOGO_NOME
        if p.is_file():
            b = p.read_bytes()
            if hashlib.sha256(b).hexdigest() != imagem_bt4.CATALOGO_SHA256:
                raise SystemExit(f"{p}: catálogo do BT4 com SHA256 diferente do fixado no imagem_bt4.py")
            return b
    raise SystemExit("falta port/build/catalogo-bt4.cat: gere com port/x360/tools/gerar_catalogo_bt4.py ISO_B14_REV2 "
                     "port/build/catalogo-bt4.cat")


def montar(sistema, cache_python, cache_zig, binarios, raiz=RAIZ):
    """Os arquivos de uma pasta de sistema, como {caminho relativo: bytes}; binarios é uma pasta de trabalho e raiz a
    árvore de onde vêm scripts, fontes e licenças (e o conv_<sistema>.sh que compila)."""
    itens = {}
    import imagem_bt4
    itens["tools/port/build/" + imagem_bt4.CATALOGO_NOME] = catalogo_bt4(raiz)
    for rel in SCRIPTS:
        itens[f"tools/{rel}"] = (raiz / rel).read_bytes()
    for c in sorted((raiz / "port/x360/conv").glob("*.[ch]")):
        itens[f"tools/port/x360/conv/{c.name}"] = c.read_bytes()
    zig, licencas = compilar(sistema, cache_zig, binarios, raiz)
    nomes = ("conv_tool.exe", "conv_bt4.dll", "conversor.exe") if sistema == "windows" else \
        ("conv_tool", "conv_bt4.so", "conversor")
    for n in nomes:
        itens[f"tools/port/build/{n}"] = (binarios / n).read_bytes()
    nl = "\r\n" if sistema == "windows" else "\n"
    if sistema == "windows":
        with zipfile.ZipFile(baixar_python(cache_python)) as z:
            nomes_py = sorted(z.namelist())
            if nomes_py != sorted(pacote_confere.PYTHON_NOMES):
                raise SystemExit("o zip do Python embutido tem nomes diferentes dos de pacote_confere.PYTHON_NOMES")
            for n in nomes_py:
                itens[f"python/{n}"] = z.read(n)
    itens["converter.bat" if sistema == "windows" else "converter.sh"] = \
        (BAT.replace("\n", "\r\n") if sistema == "windows" else SH).encode("ascii")
    itens["LICENSE.txt"] = (raiz / "LICENSE").read_bytes()
    itens["THIRD-PARTY.txt"] = TERCEIROS[sistema].format(versao=PYTHON_VERSAO, zig=zig).replace("\n", nl).encode("ascii")
    itens.update(licencas)
    itens["licenses/LICENSE-MIT.txt"] = (raiz / "LICENSE-MIT").read_bytes()
    itens["licenses/Kenney-Input-Prompts-License.txt"] = (raiz / "port/x360/arte/kenney/License.txt").read_bytes()
    return itens


def modo(sistema, rel):
    return 0o100755 if rel in EXECUTAVEIS.get(sistema, ()) else 0o100644


def conferir(itens):
    """O que não pode ir: dado do jogo, caminho da máquina de quem monta, script que não compila."""
    problemas = []
    for rel, b in itens.items():
        if rel.endswith(".py"):
            try:
                compile(b, rel, "exec")
            except SyntaxError as e:
                problemas.append(f"{rel}: {e}")
        if rel.lower().endswith((".iso", ".afs", ".elf", ".bin")):
            problemas.append(f"{rel}: extensão de dado do jogo")
        if not rel.startswith("python/") and str(Path.home()).encode() in b:
            problemas.append(f"{rel}: contém o caminho da pasta pessoal de quem monta")
    if problemas:
        raise SystemExit("pacote recusado:\n  " + "\n  ".join(problemas))


def entrada_zip(nome, b, modo_unix):
    info = zipfile.ZipInfo(nome, DATA_FIXA)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3  # Unix, para as permissões valerem igual em toda máquina
    info.external_attr = modo_unix << 16
    return info


def gravar(sistema, itens, saida):
    nome = f"bt3xbx-conversor-{sistema}"
    pasta = saida / nome
    destino = saida / f"{nome}.zip"
    if pasta.exists():
        shutil.rmtree(pasta)
    for rel, b in sorted(itens.items()):
        p = pasta / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(b)
        p.chmod(modo(sistema, rel) & 0o777)
    tmp = destino.with_suffix(".zip.tmp")
    with zipfile.ZipFile(tmp, "w") as z:
        for rel in sorted(itens):
            z.writestr(entrada_zip(f"{nome}/{rel}", itens[rel], modo(sistema, rel)), itens[rel], compresslevel=9)
    tmp.replace(destino)
    return pasta, destino


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--sistema", choices=SISTEMAS, required=True)
    p.add_argument("--saida", type=Path)
    p.add_argument("--cache-python", type=Path, default=RAIZ / "local/pc-cache/python")
    p.add_argument("--cache-zig", type=Path, default=RAIZ / "local/pc-cache/zig-venv")
    a = p.parse_args()
    saida = (a.saida or RAIZ / f"local/pc-{a.sistema}").resolve()
    saida.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="conv-pc-", dir=saida) as tmp:
        itens = montar(a.sistema, a.cache_python.resolve(), a.cache_zig.resolve(), Path(tmp))
    conferir(itens)
    pasta, destino = gravar(a.sistema, itens, saida)
    for rel in sorted(itens):
        if rel.startswith("tools/port/build/") or "/" not in rel:
            print(f"  {hashlib.sha256(itens[rel]).hexdigest()}  {rel}")
    print(f"{pasta}: {len(itens)} arquivos, {sum(map(len, itens.values()))} bytes")
    print(f"{destino}: {destino.stat().st_size} bytes, sha256 {hashlib.sha256(destino.read_bytes()).hexdigest()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
