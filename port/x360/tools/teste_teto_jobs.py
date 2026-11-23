#!/usr/bin/env python3
"""O teto de compilações simultâneas (BT3_JOBS, padrão 8) vale nos scripts de shell (cl_jogo.sh, survey.sh, com um
docker falso que registra o -P do xargs) e nas filas Python (c89.py, headless.py usam teto_jobs.jobs()).

--raiz PASTA confere outra árvore (por exemplo a de antes da mudança, que tem de falhar).
"""
import argparse
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile

DOCKER = '#!/bin/sh\nprintf "%s\\n" "$@" > "$DOCKER_SAIDA"\n'


def xargs_p(raiz, script, env_extra, pasta):
    docker = pasta / "bin" / "docker"
    docker.parent.mkdir(exist_ok=True)
    docker.write_text(DOCKER)
    docker.chmod(docker.stat().st_mode | stat.S_IEXEC)
    saida = pasta / "docker.txt"
    saida.write_text("")
    env = {k: v for k, v in os.environ.items() if k not in ("BT3_JOBS", "JOBS")}
    env.update(PATH=f"{docker.parent}:{env['PATH']}", DOCKER_SAIDA=str(saida), XDK_DIR=str(pasta / "xdk"))
    env.update(env_extra)
    args = ["bash", str(raiz / "port/x360/tools" / script)]
    args += ["entrada", "saida"] if script == "cl_jogo.sh" else ["saida"]
    r = subprocess.run(args, capture_output=True, text=True, env=env, cwd=pasta)
    texto = saida.read_text()
    i = texto.find("xargs -P ")
    return r.returncode, (texto[i:].split()[2] if i >= 0 else None), r.stderr


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--raiz", default=str(Path(__file__).resolve().parents[3]))
    raiz = Path(ap.parse_args().raiz)
    erros = []
    with tempfile.TemporaryDirectory(prefix="teto-jobs-") as t:
        pasta = Path(t)
        for script, padrao_antigo in (("cl_jogo.sh", "12"), ("survey.sh", "8")):
            casos = [({}, "8"), ({"BT3_JOBS": "3"}, "3"), ({"JOBS": "12", "BT3_JOBS": "4"}, "4"), ({"JOBS": "2"}, "2"),
                     ({"JOBS": "12"}, "8")]
            for env, esperado in casos:
                rc, p, _ = xargs_p(raiz, script, env, pasta)
                if p != esperado:
                    erros.append(f"{script} {env}: xargs -P {p}, esperado {esperado}")
            rc, p, err = xargs_p(raiz, script, {"BT3_JOBS": "abc"}, pasta)
            if rc == 0 or p is not None:
                erros.append(f"{script}: BT3_JOBS=abc devia recusar sem chamar o docker")
        # filas Python: a função e o uso nos dois arquivos
        codigo = ("import sys; sys.path.insert(0, %r); import teto_jobs as t, os; "
                  "print(t.jobs(), t.jobs(64), t.jobs(2))" % str(raiz / "port/x360/tools"))
        for env, esperado in (({}, f"{min(os.cpu_count(), 8)} 8 2"), ({"BT3_JOBS": "3"}, "3 3 2"),
                              ({"BT3_JOBS": "12"}, f"{os.cpu_count()} 12 2")):
            e = {k: v for k, v in os.environ.items() if k != "BT3_JOBS"}
            e.update(env)
            r = subprocess.run([sys.executable, "-c", codigo], capture_output=True, text=True, env=e)
            if r.returncode != 0:
                erros.append("teto_jobs.py: " + (r.stderr.strip().splitlines() or ["não rodou"])[-1])
            elif env.get("BT3_JOBS") == "12":
                got = r.stdout.split()
                if int(got[1]) != 12 or int(got[0]) != min(os.cpu_count(), 12):
                    erros.append(f"teto_jobs com BT3_JOBS=12: {r.stdout.strip()}")
            elif r.stdout.strip() != esperado:
                erros.append(f"teto_jobs {env}: {r.stdout.strip()}, esperado {esperado}")
    for arq in ("c89.py", "headless.py"):
        fonte = (raiz / "port/x360/tools" / arq).read_text()
        if "ProcessPoolExecutor(teto_jobs.jobs())" not in fonte or "ProcessPoolExecutor(os.cpu_count())" in fonte:
            erros.append(f"{arq}: a fila ainda usa os.cpu_count() sem o teto")
    if erros:
        print("FALHA:\n  " + "\n  ".join(erros))
        return 1
    print("tudo certo: teto respeitado em cl_jogo.sh, survey.sh, c89.py e headless.py")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
