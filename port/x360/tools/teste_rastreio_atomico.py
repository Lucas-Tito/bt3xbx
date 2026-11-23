#!/usr/bin/env python3
"""O despejo do rastreio (BT3_RASTREIO) é atômico: interrompido no meio da gravação, deixa o arquivo anterior inteiro
ou nenhum, nunca truncado. A interrupção é de verdade: o limite de tamanho de arquivo (RLIMIT_FSIZE) mata o processo
com SIGXFSZ no meio do fprintf; num segundo caso o sinal é ignorado e a gravação falha com EFBIG.

Roda onde há clang/gcc de 32 bits (o WSL): CC=clang por padrão. Sem dados do jogo.
--mutante confere que o despejo antigo (fopen direto no destino) é recusado por este teste.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
FONTE = RAIZ / "port/x360/headless/rastreio.c"
ANTIGO = b"ANTIGO\n"
CASO = r'''
#include "rastreio.c"
#include <sys/resource.h>
int main(int argc, char **argv) {
    uint32_t a = (uint32_t)(uintptr_t)&argc;
    uint64_t base = (uint64_t)arquivo("dados") << 40;
    struct rlimit rl;
    int i;
    TAB = 1u << 16;
    sTabBits = 16;
    sAtivo = 1;
    for (i = 0; i < 600; i++) { marcar(a, base + 4u * i); ler(a, 4, 0x1000 + i); }
    setenv("BT3_RASTREIO", argv[2], 1);
    if (strcmp(argv[1], "morre") == 0 || strcmp(argv[1], "efbig") == 0) {
        if (strcmp(argv[1], "efbig") == 0) signal(SIGXFSZ, SIG_IGN);
        rl.rlim_cur = rl.rlim_max = 8192; /* a tabela passa de 60 KB: estoura no meio */
        setrlimit(RLIMIT_FSIZE, &rl);
    }
    despejar();
    return 0;
}
'''


def mutante(fonte):
    """O despejo antigo: grava direto no destino."""
    velho = fonte.replace('return fopen(tmp, "w");', 'return fopen(caminho, "w");')
    velho = velho.replace("if (ok && rename(tmp, caminho) == 0) {", "if (ok) {")
    velho = velho.replace("remove(tmp);\n    return 0;", "return 0;")
    if velho == fonte:
        raise RuntimeError("o mutante não achou o alvo")
    return velho


def roda(fonte, pasta):
    (pasta / "rastreio.c").write_text(fonte)
    (pasta / "caso.c").write_text(CASO)
    exe = pasta / "caso"
    cc = os.environ.get("CC", "clang")
    subprocess.run([cc, "-m32", "-O2", "-w", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                    str(pasta / "caso.c"), "-o", str(exe)], check=True)
    env = {k: v for k, v in os.environ.items() if k not in ("BT3_RASTREIO", "BT3_VISOES")}
    erros = []
    saida = pasta / "saida.tsv"

    def caso(nome, antigo):
        for f in pasta.glob("saida.tsv*"):
            f.unlink()
        if antigo:
            saida.write_bytes(ANTIGO)
        r = subprocess.run([str(exe), nome, str(saida)], capture_output=True, text=True, env=env)
        return r, (saida.read_bytes() if saida.exists() else None), (pasta / "saida.tsv.tmp").exists()

    # sem interrupção: arquivo inteiro, nenhum .tmp sobrando
    r, dado, tmp = caso("normal", True)
    if r.returncode != 0 or dado is None or dado == ANTIGO or dado.count(b"\n") < 100 or tmp:
        erros.append("normal: arquivo novo incompleto ou .tmp sobrando")
    # morto no meio da gravação (SIGXFSZ), com arquivo anterior: ele fica como estava
    r, dado, tmp = caso("morre", True)
    if r.returncode == 0:
        erros.append("morre: a interrupção não aconteceu (o teste não prova nada)")
    elif dado != ANTIGO:
        erros.append("morre com arquivo anterior: ficou %r, esperado o arquivo anterior inteiro" % (dado or b"")[:40])
    # morto no meio, sem arquivo anterior: nenhum arquivo final
    r, dado, tmp = caso("morre", False)
    if dado is not None:
        erros.append("morre sem arquivo anterior: apareceu um arquivo final truncado de %d bytes" % len(dado))
    # gravação falha (EFBIG) e o processo segue: arquivo anterior intacto, .tmp removido, aviso na saída
    r, dado, tmp = caso("efbig", True)
    if dado != ANTIGO or tmp or "FALHOU" not in r.stderr:
        erros.append("efbig: anterior alterado, .tmp sobrando ou sem aviso")
    return erros


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--mutante", action="store_true")
    args = ap.parse_args()
    fonte = FONTE.read_text()
    with tempfile.TemporaryDirectory(prefix="rastreio-atomico-") as t:
        erros = roda(fonte, Path(t))
        if erros:
            print("FALHA: " + "; ".join(erros))
            return 1
        print("despejo atômico: arquivo anterior intacto em interrupção e em falha de gravação, nenhum .tmp sobrando")
        if args.mutante:
            erros = roda(mutante(fonte), Path(t))
            if not erros:
                print("FALHA: o despejo antigo passou no teste")
                return 1
            print("mutante (despejo antigo) recusado: " + "; ".join(erros))
    print("tudo certo")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
