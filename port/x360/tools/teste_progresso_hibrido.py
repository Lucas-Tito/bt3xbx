#!/usr/bin/env python3
"""A porcentagem do instalador híbrido, sem nenhum byte do jogo (origem sintética de zeros, E/S em memória): anda na
conferência da origem, nunca volta e fecha em 100. Cópias estragadas do núcleo precisam falhar com saída 1.

    teste_progresso_hibrido.py
"""
import os
from pathlib import Path
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
CONV = RAIZ / "port/x360/conv"
TESTE = RAIZ / "port/x360/src/teste_instalar/teste_progresso_hibrido.c"


def compilar(pasta, trocas=None):
    """Compila o núcleo real; trocas = {arquivo: texto novo} põe uma cópia estragada no lugar de um arquivo do núcleo."""
    trocas = trocas or {}
    fontes = []
    for f in sorted(CONV.glob("*.c")):
        if f.name in ("conv_tool.c", "conv_jogo.c"):
            continue
        if f.name in trocas:
            (pasta / f.name).write_text(trocas[f.name])
            f = pasta / f.name
        fontes.append(str(f))
    exe = pasta / "teste_progresso_hibrido"
    cc = os.environ.get("CC", "gcc")
    base = [cc, "-std=gnu89", "-O2", "-Wall", "-Wextra", "-Werror", "-Wdeclaration-after-statement",
            "-Wno-unused-function", "-Wno-stringop-truncation", "-Wno-unused-parameter", "-I" + str(CONV)]
    # O inventário real exige a ISO; o ensaio põe uma tabela no lugar (o nome do real sai do caminho, só neste objeto).
    real = pasta / "iso_imagem_real.o"
    subprocess.run(base + ["-DIsoImagem_Inventariar=IsoImagem_InventariarReal_", "-c", str(CONV / "iso_imagem.c"), "-o",
                           str(real)], check=True)
    fontes = [f for f in fontes if not f.endswith("iso_imagem.c")]
    subprocess.run(base + [str(TESTE), *fontes, str(real), "-o", str(exe)], check=True)
    return exe


def rodar(exe):
    return subprocess.run([str(exe)], capture_output=True, text=True, timeout=300)


def main():
    with tempfile.TemporaryDirectory(prefix="prog-hibrido-") as tmp:
        pasta = Path(tmp)
        r = rodar(compilar(pasta))
        if r.returncode:
            raise SystemExit(f"FALHA: o núcleo real foi recusado: {r.stdout}{r.stderr}")
        print(r.stdout.strip(), flush=True)
        texto = (CONV / "iso_conv.c").read_text()
        hib = (CONV / "hibrido_instalar.c").read_text()
        mutantes = [
            ("conferência sem progresso (o código de antes)", "iso_conv.c",
             "        Hb_Progresso(io, IC_IDENTIFICAR, 0, pos, tamanho);\n", "", "não andou durante a conferência"),
            ("cópia recomeça do zero (porcentagem crua volta)", "hibrido_instalar.c",
             "io->progresso(io->ctx,fase,parte*terco+", "io->progresso(io->ctx,fase,(parte>1?parte:0)*terco+",
             "porcentagem crua do núcleo voltou"),
            ("verificação sem avançar de fase", "hibrido_instalar.c", "Hb_Progresso(io,IC_VERIFICAR,2,pos+z,tamanho);",
             "Hb_Progresso(io,IC_CONVERTER,2,pos+z,tamanho);",
             "faltou alguma fase"),
            ("sem a fase de publicar", "hibrido_instalar.c", "Hb_Progresso(io,IC_PUBLICAR,2,tamanho,tamanho);", "",
             "faltou alguma fase"),
        ]
        for i, (nome, arq, de, para, acusacao) in enumerate(mutantes):
            fonte = texto if arq == "iso_conv.c" else hib
            if de not in fonte:
                raise SystemExit(f"FALHA: o mutante '{nome}' não achou o alvo")
            d = pasta / f"m{i}"
            d.mkdir()
            r = rodar(compilar(d, {arq: fonte.replace(de, para)}))
            if r.returncode != 1 or "FALHA:" not in r.stderr or (acusacao and acusacao not in r.stderr):
                if acusacao is None and r.returncode == 0:
                    print(f"aviso: o mutante '{nome}' não é pego por este ensaio", flush=True)
                    continue
                raise SystemExit(f"FALHA: mutante '{nome}' não foi recusado (código {r.returncode}): {r.stderr}")
            print(f"ok: mutante '{nome}' recusado com saída 1: {r.stderr.strip()}", flush=True)
    print("teste_progresso_hibrido: tudo certo", flush=True)


if __name__ == "__main__":
    main()
