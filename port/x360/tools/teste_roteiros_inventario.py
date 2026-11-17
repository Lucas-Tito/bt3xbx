#!/usr/bin/env python3
"""Cruza o inventário real e sabota cópias das tabelas e da saída do conversor."""
import contextlib
import io
from pathlib import Path
import sys
import tempfile
from unittest.mock import patch

import roteiros


def main():
    with tempfile.TemporaryDirectory(prefix="roteiros-inventario-") as tmp:
        conv = Path(tmp) / "conv.txt"
        convertido = "pzs3us1/00960.bin@0x0#bpe: convertido; cobertura 16 de 16 bytes (100.0%)\n"
        conv.write_text(convertido)

        def conferir():
            saida = io.StringIO()
            args = ["roteiros.py", "confere", "log", "--prog", "prog", "--conv", str(conv)]
            with patch.object(sys, "argv", args), contextlib.redirect_stdout(saida), \
                    patch.object(roteiros, "chamadas", return_value=[(1, 0, "loading.c:Load_InitScreen:1")]):
                rc = roteiros.main()
            return rc, saida.getvalue()

        rc, texto = conferir()
        assert rc == 0 and "igual ao inventário" in texto, texto
        print("inventário real completo e folha convertida: tudo certo")
        velha = dict(roteiros.CONTEUDO)
        velha["loading.c:Load_InitScreen:9"] = velha.pop("loading.c:Load_InitScreen:1")
        with patch.object(roteiros, "CONTEUDO", velha):
            rc, texto = conferir()
            assert rc == 1 and "sem conteúdo cadastrado" in texto and "conteúdo sem chamada" in texto, texto
        print("cópia com linha antiga recusada antes do cruzamento")
        with patch.object(roteiros, "ESSENCIAL", roteiros.ESSENCIAL | {"loading.c:Load_InitScreen:9"}):
            rc, texto = conferir()
            assert rc == 1 and "essencial sem chamada" in texto, texto
        print("cópia com essencial antigo recusada")
        conv.write_text(convertido.replace("convertido; cobertura 16 de 16 bytes (100.0%)", "sem conversor"))
        rc, texto = conferir()
        assert rc == 1 and "não saiu convertido" in texto, texto
        print("cópia sem conversão da folha recusada pelo confere inteiro")
    print("tudo certo")


if __name__ == "__main__":
    main()
