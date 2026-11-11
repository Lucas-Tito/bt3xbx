#!/usr/bin/env python3
"""Estraga uma ISO para o teste negativo do leitor (roteiros.sh com ISO=).

Uso: estraga_iso.py ISO_ENTRADA ISO_SAIDA ENTRADA [--bytes N]

Copia a ISO e inverte (XOR 0xFF) N bytes (padrão 16) no meio da entrada nomeada (por exemplo pzs3us1/00449.bin
ou disc/DATA/ARQUIVO), localizada pelo inventário de ISO 9660 e AFS do convert_iso.py (importado, não copiado).
Recusa uma saída que já existe. Imprime o deslocamento absoluto alterado, o tamanho da entrada e o md5 dos bytes
antes e depois. A ISO de entrada nunca é alterada. Funciona com python3 -I (não depende do diretório atual).
"""

import argparse
import hashlib
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import convert_iso as ci  # noqa: E402


def copiar(origem, destino):
    """Cópia que não materializa os blocos zerados (a ISO tem 3 GB e a sintética é quase só zeros)."""
    total = 0
    while bloco := origem.read(ci.BLOCO):
        if bloco.count(0) == len(bloco):
            destino.seek(len(bloco), os.SEEK_CUR)
        else:
            destino.write(bloco)
        total += len(bloco)
    destino.truncate(total)
    return total


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("entrada", type=Path, metavar="ISO_ENTRADA")
    p.add_argument("saida", type=Path, metavar="ISO_SAIDA")
    p.add_argument("nome", metavar="ENTRADA", help="por exemplo pzs3us1/00449.bin")
    p.add_argument("--bytes", type=int, default=16, metavar="N", help="quantos bytes inverter (16)")
    args = p.parse_args()
    criada = False
    try:
        ci.exigir(args.bytes > 0, "--bytes tem de ser positivo")
        ci.exigir(not os.path.lexists(args.saida), f"{args.saida} já existe: recusado")
        with open(args.entrada, "rb") as f:
            entradas = ci.inventario(f)
            ci.exigir(args.nome in entradas, f"entrada {args.nome} não existe na ISO "
                      f"({len(entradas)} entradas; exemplos: {', '.join(sorted(entradas)[:3])})")
            ini, tam = entradas[args.nome]
            ci.exigir(args.bytes <= tam, f"{args.nome} tem {tam} bytes, menos que os {args.bytes} pedidos")
            pos = ini + (tam - args.bytes) // 2
            antes = ci.ler(f, pos, args.bytes)
            depois = bytes(b ^ 0xFF for b in antes)
            fd = os.open(args.saida, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644)
            criada = True
            with os.fdopen(fd, "wb") as g:
                f.seek(0)
                copiar(f, g)
                g.seek(pos)
                g.write(depois)
        print(f"entrada {args.nome}: início 0x{ini:X}, tamanho {tam} bytes")
        print(f"deslocamento absoluto alterado: 0x{pos:X} ({pos}), {args.bytes} bytes, "
              f"no deslocamento {pos - ini} da entrada")
        print(f"md5 antes  {hashlib.md5(antes).hexdigest()}")
        print(f"md5 depois {hashlib.md5(depois).hexdigest()}")
    except (OSError, ValueError, UnicodeError) as e:
        print(f"estraga_iso: {e}", file=sys.stderr)
        if criada:
            try:
                os.unlink(args.saida)
            except OSError:
                pass
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
