#!/usr/bin/env python3
"""Monta o pacote de PC para Windows: converter a própria ISO do BT3 USA ou do BT4 B14 Rev2 inglês sem instalar nada.

    pacote_pc_windows.py [--saida DIR] [--cache DIR]

  --saida  onde gravar a pasta e o zip (padrão: local/pc-windows desta árvore, fora do git)
  --cache  onde guardar o Python embutido baixado e o venv do zig (padrão: SAIDA/.cache)

O conteúdo, com a pasta raiz bt3xbx-conversor-windows/:

  converter.bat                       o que o jogador roda: arrasta a ISO em cima, ou abre e cola o caminho
  LICENSE.txt, THIRD-PARTY.txt, licenses/
  python/                             o Python embutido oficial para Windows x86_64 (python.org), com a licença dele
  tools/port/x360/tools/*.py          converter_pc.py, convert_iso.py, imagem_bt4.py e o que ele importa
  tools/port/x360/conv/*.c, *.h       os fontes do conversor: o convert_iso.py guarda na marca o hash deles
  tools/port/tools/                   extract_bt4.py, native_tables.py (e receitas), menu_font.py, do upstream
  tools/port/build/conv_tool.exe      o conversor e a biblioteca do BT4, compilados agora pelo conv_windows.sh
  tools/port/build/conv_bt4.dll

Os scripts e os fontes vão byte a byte como estão na árvore (o mesmo leiaute do repositório: os scripts acham o resto
por ele). Nenhum byte do jogo: só código, as receitas de tabelas do upstream (deslocamentos, não dados) e a arte de
botões do Kenney que já vai nos fontes. O zip sai com data e permissões fixas.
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

PYTHON_VERSAO = "3.14.10"
PYTHON_ZIP = f"python-{PYTHON_VERSAO}-embed-amd64.zip"
PYTHON_URL = f"https://www.python.org/ftp/python/{PYTHON_VERSAO}/{PYTHON_ZIP}"
# O mesmo SHA-256 do SBOM publicado pelo python.org ao lado do zip (PYTHON_ZIP + ".spdx.json").
PYTHON_SHA256 = "90905e64a840557d8c1bc4f5b74db3d7ee85e3ffb217611cac1c7813acea4159"
NOME = "bt3xbx-conversor-windows"
DATA_FIXA = (2026, 1, 1, 0, 0, 0)

SCRIPTS = ["port/x360/tools/" + n for n in (
    "converter_pc.py", "convert_iso.py", "imagem_bt4.py", "bt4_censo_formatos.py", "bt4_sonda_formatos.py",
    "dividir_imagem.py")] + ["port/tools/" + n for n in (
        "extract_bt4.py", "native_tables.py", "native_table_recipes.json", "menu_font.py")]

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

TERCEIROS = """Third-party parts of the ISO converter for Windows
==================================================

The converter's own code is under the MIT licence in LICENSE.txt. The parts below were made by
others and keep their own terms.

1. Python
   The python folder is the official embeddable Python {versao} for Windows x86_64, from
   python.org, unchanged. Its licence is python/LICENSE.txt.

2. Zig and MinGW-w64
   conv_tool.exe and conv_bt4.dll were built with Zig {zig} (clang and the MinGW-w64 runtime
   it ships). Zig's licence is licenses/zig-LICENSE.txt; the parts of the MinGW-w64 runtime
   linked into the programs are in the public domain.

3. Kenney Input Prompts
   The Xbox button art that the converter puts into the game's button sheet comes from
   Kenney's Input Prompts (CC0); see licenses/Kenney-Input-Prompts-License.txt.

This package contains none of the game's data: the converter reads it from your own ISO.
"""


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


def compilar(cache, pasta):
    subprocess.run(["sh", str(AQUI / "conv_windows.sh"), str(pasta), str(cache / "zig-venv")], check=True)
    zig = subprocess.run([str(cache / "zig-venv/bin/python"), "-m", "ziglang", "version"], check=True,
                         capture_output=True, text=True).stdout.strip()
    venv = cache / "zig-venv"
    licenca = next(venv.glob("lib/python*/site-packages/ziglang/LICENSE"))
    return zig, licenca.read_bytes()


def montar(cache, binarios):
    itens = {}
    for rel in SCRIPTS:
        itens[f"tools/{rel}"] = (RAIZ / rel).read_bytes()
    for c in sorted((RAIZ / "port/x360/conv").glob("*.[ch]")):
        itens[f"tools/port/x360/conv/{c.name}"] = c.read_bytes()
    zig, zig_licenca = compilar(cache, binarios)
    for n in ("conv_tool.exe", "conv_bt4.dll"):
        itens[f"tools/port/build/{n}"] = (binarios / n).read_bytes()
    with zipfile.ZipFile(baixar_python(cache)) as z:
        for n in z.namelist():
            itens[f"python/{n}"] = z.read(n)
    itens["converter.bat"] = BAT.replace("\n", "\r\n").encode("ascii")
    itens["LICENSE.txt"] = (RAIZ / "LICENSE").read_bytes()
    itens["THIRD-PARTY.txt"] = TERCEIROS.format(versao=PYTHON_VERSAO, zig=zig).replace("\n", "\r\n").encode("ascii")
    itens["licenses/zig-LICENSE.txt"] = zig_licenca
    itens["licenses/Kenney-Input-Prompts-License.txt"] = (RAIZ / "port/x360/arte/kenney/License.txt").read_bytes()
    return itens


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


def gravar(itens, saida):
    pasta = saida / NOME
    destino = saida / f"{NOME}.zip"
    if pasta.exists():
        shutil.rmtree(pasta)
    for rel, b in sorted(itens.items()):
        p = pasta / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(b)
    tmp = destino.with_suffix(".zip.tmp")
    with zipfile.ZipFile(tmp, "w") as z:
        for rel in sorted(itens):
            info = zipfile.ZipInfo(f"{NOME}/{rel}", DATA_FIXA)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            z.writestr(info, itens[rel], compresslevel=9)
    tmp.replace(destino)
    return pasta, destino


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--saida", type=Path, default=RAIZ / "local/pc-windows")
    p.add_argument("--cache", type=Path)
    a = p.parse_args()
    saida = a.saida.resolve()
    cache = (a.cache or saida / ".cache").resolve()
    saida.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="conv-win-", dir=saida) as tmp:
        itens = montar(cache, Path(tmp))
    conferir(itens)
    pasta, destino = gravar(itens, saida)
    for rel in ("converter.bat", "tools/port/build/conv_tool.exe", "tools/port/build/conv_bt4.dll"):
        print(f"  {hashlib.sha256(itens[rel]).hexdigest()}  {rel}")
    print(f"{pasta}: {len(itens)} arquivos, {sum(map(len, itens.values()))} bytes")
    print(f"{destino}: {destino.stat().st_size} bytes, sha256 {hashlib.sha256(destino.read_bytes()).hexdigest()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
