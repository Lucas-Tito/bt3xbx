#!/usr/bin/env python3
"""O complemento de equipamentos do BT4 corrompido chega ao gancho do 360 (decisão 40, 11/11/2026, à noite).

    teste_complemento_bt4.py [--raiz DIR]

Compila port/tests/bt4_custom_corrupto.c com port/src/plat_game.c (a x86 do host, sem o XDK nem emulador), com
-DPORT_TEST_X360 (o gancho existe e sai com 42) e sem a macro (o exit(2) do upstream). O arquivo é montado em pastas
BT3_DATA/BT3_SAVES novas:
  - complemento íntegro e ausente (save novo): não chegam ao gancho (saída 0);
  - truncado (no meio, só o cabeçalho, 7 bytes, vazio), com byte a mais, e de cabeçalho trocado (uma letra, e outro
    magic): chegam ao gancho (saída 42);
  - sem a macro, os mesmos defeitos saem com exit(2) e a mensagem do upstream; o íntegro e o ausente seguem.
Depois estraga o fonte em cópias (mutantes) e exige que o roteiro os acuse."""
import argparse, os, pathlib, subprocess, sys, tempfile

RAIZ = pathlib.Path(__file__).resolve().parents[3]
TAM = 8 + (250 - 97) * 56  # BT4CUST1 e 153 espaços de 56 bytes


def ambiente(pasta):
    dados = pasta / "dados"
    (dados / "pzs4us1").mkdir(parents=True)
    (dados / "native-disc.json").write_text('{"profile":"bt4","build":"b14-rev2","language":"en"}')
    (dados / "pzs4us1" / "00003.bin").write_bytes((8).to_bytes(4, "little") * 2 + bytes(250 * 60 + 64))
    saves = pasta / "saves"
    saves.mkdir()
    return dados, saves


def bom():
    return b"BT4CUST1" + bytes((i * 7 + 3) & 0xFF for i in range(TAM - 8))


CASOS = [  # (nome, conteúdo ou None para ausente, chega ao gancho)
    ("ausente (save novo)", None, False),
    ("íntegro", bom(), False),
    ("truncado no meio", bom()[:TAM // 2], True),
    ("truncado um byte antes do fim", bom()[:-1], True),
    ("só o cabeçalho", b"BT4CUST1", True),
    ("menor que o cabeçalho (7 bytes)", b"BT4CUST", True),
    ("vazio", b"", True),
    ("byte a mais no fim", bom() + b"\0", True),
    ("cabeçalho com uma letra trocada", b"BT4CUST2" + bom()[8:], True),
    ("outro magic (BT3 save)", b"BT3CUST1" + bom()[8:], True),
]


def compilar(fonte_game, saida, macro, quieto=False):
    cc = [os.environ.get("CC", "gcc"), "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
          "-I" + str(RAIZ / "port/include")] + (["-DPORT_TEST_X360"] if macro else []) + \
         [str(RAIZ / "port/tests/bt4_custom_corrupto.c"), str(fonte_game), "-o", str(saida)]
    subprocess.run(cc, check=True, stderr=subprocess.DEVNULL if quieto else None)


def rodar(exe, pasta, conteudo):
    dados, saves = ambiente(pasta)
    if conteudo is not None:
        (saves / "native-bt4-custom.bin").write_bytes(conteudo)
    env = dict(os.environ, BT3_DATA=str(dados), BT3_SAVES=str(saves))
    r = subprocess.run([str(exe)], env=env, capture_output=True, text=True, timeout=20)
    return r


def conferir(exe, base, macro, rotulo):
    """Devolve a lista de divergências (vazia = tudo como se espera)."""
    erros = []
    for i, (nome, conteudo, defeito) in enumerate(CASOS):
        r = rodar(exe, base / f"{rotulo}{i}", conteudo)
        esperado = (42 if macro else 2) if defeito else 0
        if r.returncode != esperado:
            erros.append(f"{nome}: saída {r.returncode}, esperada {esperado} ({r.stdout.strip()} | {r.stderr.strip()})")
        elif defeito and macro and "GANCHO" not in r.stdout:
            erros.append(f"{nome}: sem a linha do gancho")
        elif defeito and not macro and "Invalid BT4 equipment save" not in r.stderr:
            erros.append(f"{nome}: sem a mensagem do upstream")
        elif not defeito and ("GANCHO" in r.stdout or "LEU" not in r.stdout):
            erros.append(f"{nome}: o complemento bom ou ausente não devia chegar ao gancho")
        elif not defeito and macro and "invalid" in r.stderr.lower():
            erros.append(f"{nome}: mensagem de erro com o complemento bom")
    return erros


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--raiz", type=pathlib.Path, default=RAIZ)
    args = ap.parse_args()
    fonte = (args.raiz / "port/src/plat_game.c").read_text()
    with tempfile.TemporaryDirectory(prefix="compl-bt4-") as t:
        base = pathlib.Path(t)
        (base / "ok").mkdir()
        for macro in (True, False):
            exe = base / "ok" / ("com_gancho" if macro else "sem_gancho")
            compilar(args.raiz / "port/src/plat_game.c", exe, macro)
            erros = conferir(exe, base / "ok", macro, "c" if macro else "s")
            if erros:
                print("FALHA:\n  " + "\n  ".join(erros), file=sys.stderr)
                return 1
            print(("com PORT_TEST_X360 (o gancho do 360)" if macro else "sem a macro (PC, x86, PPC sem janela)") +
                  f": {len(CASOS)} casos como esperado ({sum(1 for c in CASOS if c[2])} defeitos, {sum(1 for c in CASOS if not c[2])} sem defeito)", flush=True)
        # Mutantes: o roteiro tem de acusar cada estrago em cópia do plat_game.c.
        gancho = "Port_X360ComplementoBT4Corrompido();\n"
        mutantes = [
            ("sem a chamada do gancho", gancho, "", True),
            ("o gancho chamado também com o complemento íntegro", "            fclose(f);\n        }\n        customLoaded=1;",
             "            fclose(f);\n        }\n        Port_X360ComplementoBT4Corrompido();\n        customLoaded=1;", True),
            ("o gancho chamado com o arquivo ausente", "        f=fopen(path,\"rb\");\n        if(f) {\n#if defined(PORT_X360)",
             "        f=fopen(path,\"rb\");\n        if(!f) Port_X360ComplementoBT4Corrompido();\n        if(f) {\n#if defined(PORT_X360)", True),
            ("byte a mais aceito (sem o fgetc)", "sizeof(extraCustom) || fgetc(f)!=EOF) {", "sizeof(extraCustom)) {", True),
            ("cabeçalho aceito sem conferir", "memcmp(header,\"BT4CUST1\",8) ||\n               fread(extraCustom,1,sizeof(extraCustom),f)!=sizeof(extraCustom) || fgetc(f)!=EOF) {",
             "0 ||\n               fread(extraCustom,1,sizeof(extraCustom),f)!=sizeof(extraCustom) || fgetc(f)!=EOF) {", True),
            ("o gancho fora da macro (PC passa a chamá-lo)", "#if defined(PORT_X360) || defined(PORT_TEST_X360)\n            /* No 360",
             "#if 1\n            /* No 360", False),
        ]
        for i, (nome, de, para, macro) in enumerate(mutantes):
            if nome == "sem a chamada do gancho":
                n = fonte.count("                " + gancho)
                if n != 1:
                    raise SystemExit(f"mutação {nome}: trecho não é único ({n})")
                mutado = fonte.replace("                " + gancho, "")
            else:
                if fonte.count(de) < 1:
                    raise SystemExit(f"mutação {nome}: trecho ausente")
                mutado = fonte.replace(de, para, 1)
            d = base / f"m{i}"
            d.mkdir()
            f = d / "plat_game.c"
            f.write_text(mutado)
            try:
                exe = d / "teste"
                # a mutação "fora da macro" compila sem a macro e sem a definição do gancho no teste: o link tem de falhar
                compilar(f, exe, macro, quieto=True)
            except subprocess.CalledProcessError:
                print(f"ok: mutante acusado já na compilação: {nome}", flush=True)
                continue
            erros = conferir(exe, d, macro, "x")
            if not erros:
                print(f"FALHA: mutante não acusado: {nome}", file=sys.stderr)
                return 1
            print(f"ok: mutante acusado: {nome}: {erros[0][:90]}", flush=True)
    print("teste_complemento_bt4: tudo certo", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
