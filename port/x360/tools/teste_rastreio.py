#!/usr/bin/env python3
"""Confere leituras e reescritas após reutilizar memória, sem dados do jogo.

--mutantes também exige a falha de cópias que consultam a origem tarde demais ou perdem a origem.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
FONTE = RAIZ / "port/x360/headless/rastreio.c"
CASO = r'''
#include "rastreio.c"
static uint32_t dado = 0x12345678, outro;
int main(int argc, char **argv) {
    uint32_t a = (uint32_t)(uintptr_t)&dado;
    uint64_t antiga = (uint64_t)arquivo("antiga") << 40;
    uint64_t nova = (uint64_t)arquivo("nova") << 40;
    int k;
    (void)argc;
    TAB = 1u << 16;
    sTabBits = 16;
    sAtivo = 1;
    marcar(a, antiga);
    if (strcmp(argv[1], "fim_curto") == 0) {
        setenv("BT3_RASTREIO", argv[2], 1);
        ler(a, 4, 0x1234);
        despejar();
        if (sTab == NULL || uso(antiga)->usos != 1) {
            fprintf(stderr, "FALHA: leitura final perdida no anel\n");
            return 1;
        }
        return 0;
    }
    if (strncmp(argv[1], "escrita_", 8) == 0) {
        int normal = strcmp(argv[1], "escrita_normal") == 0;
        uint64_t substituta = strcmp(argv[1], "escrita_deslocada") == 0 ? antiga | 9 : nova;
        ler(a, normal ? 4 : 2, 0x1234);
        if (!normal) marcar(a, strcmp(argv[1], "escrita_apagada") == 0 ? 0 : substituta);
        gravar(a, 4, 0x5678);
        dado = 0x3f800000;
        resolver();
        if (uso(antiga)->usos != 1 || uso(antiga)->tamanhos != (normal ? 4 : 2) ||
            uso(antiga)->escritas != (normal ? 1 : 0) || uso(substituta)->escritas ||
            uso(substituta)->tamanhos || origem(a) != (normal ? antiga : 0)) {
            fprintf(stderr, "FALHA: reescrita confundiu a origem ou perdeu o campo (%s)\n", argv[1]);
            return 1;
        }
        return 0;
    }
    ler(a, 4, 0x1234);
    /* O endereço recebe outro arquivo ou perde a origem antes de a leitura sair do anel. */
    if (strcmp(argv[1], "nova") == 0) marcar(a, nova);
    if (strcmp(argv[1], "apagada") == 0) marcar(a, 0);
    marcar((uint32_t)(uintptr_t)&outro, nova);
    for (k = 0; k < ANEL; k++) ler((uint32_t)(uintptr_t)&outro, 1, 0x5678);
    if (uso(antiga)->usos != 1 || uso(antiga)->pcs[0] != 0x1234 ||
        uso(antiga)->tamanhos != 4 || uso(nova)->usos != 0) {
        fprintf(stderr, "FALHA: origem ou largura da leitura pendente mudou (%s)\n", argv[1]);
        return 1;
    }
    return 0;
}
'''


def ensaia(pasta, fonte):
    (pasta / "rastreio.c").write_text(fonte)
    (pasta / "caso.c").write_text(CASO)
    exe = pasta / "caso"
    subprocess.run(["clang", "-m32", "-O2", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                    str(pasta / "caso.c"), "-o", str(exe)], check=True)
    ambiente = {k: v for k, v in os.environ.items() if k not in ("BT3_RASTREIO", "BT3_VISOES")}
    return [subprocess.run([str(exe), caso, str(pasta / 'curto.tsv')], capture_output=True, text=True, env=ambiente)
            for caso in ("normal", "nova", "apagada", "escrita_normal", "escrita_nova", "escrita_apagada",
                         "escrita_deslocada", "fim_curto")]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--mutantes", action="store_true")
    args = ap.parse_args()
    fonte = FONTE.read_text()
    with tempfile.TemporaryDirectory(prefix="bt4-rastreio-") as temporaria:
        pasta = Path(temporaria)
        resultados = ensaia(pasta, fonte)
        if any(r.returncode != 0 for r in resultados):
            for r in resultados:
                print(r.stderr, end="")
            return 1
        print("origem preservada: leituras e reescritas, normal, substituída e apagada")
        if args.mutantes:
            mutantes = {
                "origem consultada depois da leitura": fonte.replace(
                    "static void anotar_uso(uint32_t addr, uint32_t size, uint32_t pc, uint64_t o) {",
                    "static void anotar_uso(uint32_t addr, uint32_t size, uint32_t pc, uint64_t o) { o = origem(addr);"),
                "origem perdida": fonte.replace("sAnel[i].origem = origem(addr);", "sAnel[i].origem = 0;"),
                "reescrita com origem substituída": fonte.replace(
                    "if (sAnel[k].origem == origem(addr)) {", "if (1) {"),
                "anel final descartado": fonte.replace(
                    'if (caminho == NULL) {', 'if (caminho == NULL || sTab == NULL) {'),
            }
            for nome, mutante in mutantes.items():
                if mutante == fonte:
                    raise RuntimeError("a mutação não encontrou seu alvo: " + nome)
                resultados = ensaia(pasta, mutante)
                if not any(r.returncode == 1 and "FALHA:" in r.stderr for r in resultados):
                    print("FALHA: mutante aceito: " + nome)
                    return 1
                print("mutante recusado: " + nome)
    print("tudo certo")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
