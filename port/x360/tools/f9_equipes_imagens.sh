#!/usr/bin/env bash
# Capturas das equipes BT3: DADOS SAIDA. Rodar na raiz, dentro de vez.sh.
set -euo pipefail
test "$#" = 2 || { echo 'Uso: f9_equipes_imagens.sh DADOS SAIDA'; exit 2; }
dados=$(realpath "$1")
saida=$(realpath -m "$2")
test ! -e "$saida" || { echo 'FALHA: saída já existe'; exit 1; }
mkdir -p "$saida"
termina() {
    local rc=$?
    trap - EXIT
    printf '%s\n' "$rc" > "$saida/resultado.rc"
    exit "$rc"
}
trap termina EXIT
while IFS= read -r chave; do
    case "$chave" in BT3_*|PPC|SEMMAPA) unset "$chave";; esac
done < <(compgen -e)
export DEBUGINFOD_URLS= BT3_GS=1 BT3_GS_FROM=1000000000 BT3_IMAGENS_JANELA=8
export BT3_NOMOVIE=1 BT3_SETTINGS= BT3_SOUND_TICKS=1 BT3_WIDE=1 BT3_SEM_DOBRA=1
export BT3_DEMO=1 BT3_TAG_TEAM=1 BT3_TAG_ROSTER=2,2 BT3_TAG_INPUT_TRACE=1 BT3_TAG_TRACE=1
# A fila rápida usa 2 ms do host por atualização, variáveis entre x86 e qemu.
# O passo legado permite comparar também os quadros absolutos das âncoras.
export BT3_TAG_LEGACY_LOADING=1
printf 'Carregamento das equipes: legado, um passo da fila por atualização\n' | tee "$saida/resumo.txt"
test -z "$(git status --porcelain)"
carimbo="$(git rev-parse --short HEAD) diff:da39a3ee5e"
for alvo in x86 ppc; do test "$(cat "port/build/$alvo/CARIMBO")" = "$carimbo"; done
for humanos in 1 2 4; do
    export BT3_TAG_PLAY=$humanos BT3_TAG_VIEWS=$humanos
    export BT3_ROTEIRO="$PWD/port/x360/roteiros/f9_equipe$humanos.txt"
    pasta="$saida/equipe$humanos"
    for alvo in x86 ppc; do
        mkdir -p "$pasta/$alvo"
        python3 port/x360/tools/f9_equipes.py lista "$humanos" > "$pasta/$alvo/lista.txt"
    done
    rc=0
    env BT3_DATA="$dados" BT3_SAVES="$pasta/x86/saves" BT3_IMAGENS="$pasta/x86/lista.txt" \
        timeout 1200 gdb --return-child-result -batch -nx \
        -ex 'set pagination off' -ex 'set confirm off' \
        -ex 'dprintf Port_FileReadAt,"LEU %s\n",rel' -ex run \
        --args port/build/x86/bt3_x86 > "$pasta/x86/output.txt" 2>&1 || rc=$?
    printf 'equipe%s x86 rc=%s\n' "$humanos" "$rc" | tee -a "$saida/resumo.txt"
    python3 port/x360/tools/f9_equipes.py confere "$humanos" "$pasta/x86/output.txt" "$rc"
done
# União das três leituras, inclusive o cenário próprio da vista única.
python3 - "$saida" "$dados" <<'PY'
from pathlib import Path, PurePosixPath
import sys
saida, dados = map(Path, sys.argv[1:])
nomes = sorted({l.split()[1] for h in (1, 2, 4)
                for l in (saida/f'equipe{h}/x86/output.txt').read_text(errors='replace').splitlines()
                if l.startswith('LEU ') and not l.startswith('LEU disc/')})
assert nomes and 'pzs3us1/00369.bin' in nomes, 'sem cenário da equipe de uma vista'
for nome in nomes:
    p = PurePosixPath(nome)
    assert len(p.parts) == 2 and p.parts[0] in {'pzs3us0', 'pzs3us1', 'pzs3us2'}, nome
    assert p.suffix == '.bin' and p.stem.isdigit(), nome
(saida/'lidos.txt').write_text('\n'.join(nomes)+'\n')
destino = saida/'dados'
destino.mkdir()
for p in dados.iterdir():
    if p.name not in {'mods', 'saves'}:
        (destino/p.name).symlink_to(p.resolve(), target_is_directory=p.is_dir())
PY
gcc -std=c89 -O2 -w -o "$saida/conv_tool" \
    $(find port/x360/conv -name '*.c' ! -name conv_jogo.c)
mapfile -t arquivos < "$saida/lidos.txt"
"$saida/conv_tool" --saida "$saida/dados/mods" "$dados" "${arquivos[@]}" \
    2>&1 | tee "$saida/conversao.log"
sort "$saida/dados/mods/convertidos.txt" > "$saida/convertidos.txt"
cmp "$saida/lidos.txt" "$saida/convertidos.txt"
falhas=0
for humanos in 1 2 4; do
    export BT3_TAG_PLAY=$humanos BT3_TAG_VIEWS=$humanos
    export BT3_ROTEIRO="$PWD/port/x360/roteiros/f9_equipe$humanos.txt"
    pasta="$saida/equipe$humanos"
    rc=0
    env SEMMAPA=1 BT3_DATA="$saida/dados" BT3_CONVERTIDOS="$saida/dados/mods/convertidos.txt" \
        BT3_LEU=1 BT3_SAVES="$pasta/ppc/saves" BT3_IMAGENS="$pasta/ppc/lista.txt" \
        timeout 3600 qemu-ppc port/build/ppc/bt3_ppc > "$pasta/ppc/output.txt" 2>&1 || rc=$?
    printf 'equipe%s ppc rc=%s\n' "$humanos" "$rc" | tee -a "$saida/resumo.txt"
    if ! python3 port/x360/tools/f9_equipes.py confere "$humanos" "$pasta/ppc/output.txt" "$rc"; then
        falhas=$((falhas+1))
        continue
    fi
    for alvo in x86 ppc; do
        python3 port/x360/tools/roteiros.py telas "$pasta/$alvo/output.txt" > "$pasta/$alvo/telas.txt"
    done
    python3 port/x360/tools/roteiros.py compara "$pasta/x86/telas.txt" "$pasta/ppc/telas.txt" \
        2>&1 | tee "$pasta/telas-compara.log" || falhas=$((falhas+1))
    python3 port/x360/tools/roteiros.py compara_imagens "$pasta/x86/lista.txt" \
        "$pasta/x86" "$pasta/ppc" --saidas "$pasta/x86/output.txt" "$pasta/ppc/output.txt" \
        --telas "$pasta/x86/telas.txt" 2>&1 | tee "$pasta/imagens-compara.log" || falhas=$((falhas+1))
done
if [ "$falhas" -ne 0 ]; then
    printf 'FALHA: %s critérios de equipes BT3 reprovados\n' "$falhas" | tee -a "$saida/resumo.txt"
    exit 1
fi
printf 'TUDO CERTO: equipes BT3 com 1, 2 e 4 humanos, telas e imagens iguais; seleção por menu e D3D9 pendentes\n' \
    | tee -a "$saida/resumo.txt"
