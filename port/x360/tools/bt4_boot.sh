#!/usr/bin/env bash
# Boot B14 sem mapa: DADOS SAIDA [--imagens]. Executar dentro de uma vaga de vez.sh.
# --confere LOG RC permite testar o aceite sem executar o jogo.
set -euo pipefail

confere() {
    test "$2" = 0 || { echo "FALHA: execução saiu com $2"; return 1; }
    if grep -aq '^roteiro: FALHA:' "$1"; then
        echo 'FALHA: roteiro registrou erro'; return 1
    fi
    grep -aq '^roteiro: boot.txt:[0-9][0-9]* ok tela 4 ' "$1" || {
        echo 'FALHA: menu principal não confirmado'; return 1;
    }
    grep -aq '^roteiro: f9_bt4_menu.txt:[0-9][0-9]* fim vblank ' "$1" || {
        echo 'FALHA: roteiro não chegou ao fim'; return 1;
    }
}

if [ "${1:-}" = --confere ]; then confere "$2" "$3"; exit; fi
test "$#" = 2 || { test "$#" = 3 && test "$3" = --imagens; } || {
    echo 'Uso: bt4_boot.sh DADOS SAIDA [--imagens]'; exit 2;
}
imagens=${3:-}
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
export DEBUGINFOD_URLS= BT3_GS=none BT3_NOMOVIE=1 BT3_SETTINGS=
export BT3_SOUND_TICKS=1 BT3_DESBLOQUEIO=1 BT3_WIDE=1 BT3_SEM_DOBRA=1
export BT3_ROTEIRO="$PWD/port/x360/roteiros/f9_bt4_menu.txt"
test -z "$(git status --porcelain)"
carimbo="$(git rev-parse --short HEAD) diff:da39a3ee5e"
for alvo in x86 ppc; do
    test "$(cat "port/build/$alvo/CARIMBO")" = "$carimbo"
done
if [ -n "$imagens" ]; then
    export BT3_GS=1 BT3_GS_FROM=1000000000 BT3_IMAGENS_JANELA=8
    for alvo in x86 ppc; do
        mkdir -p "$saida/img/$alvo"
        cat > "$saida/img/$alvo/lista.txt" <<'LISTA'
titulo 180 tela 1
cartao 45 ok mcflow 10
menu 60 ok tela 4
LISTA
    done
    export BT3_IMAGENS="$saida/img/x86/lista.txt"
fi

executa() {
    local nome=$1 rc=0; shift
    "$@" > "$saida/$nome.log" 2>&1 || rc=$?
    printf '%s rc=%s\n' "$nome" "$rc" | tee -a "$saida/resumo.txt"
    tail -4 "$saida/$nome.log"
    confere "$saida/$nome.log" "$rc"
}

# O GDB normalmente devolve 0 mesmo quando o inferior sai com erro.
executa x86 env BT3_DATA="$dados" BT3_SAVES="$saida/saves-x86" \
    timeout 900 gdb --return-child-result -batch -nx \
    -ex 'set pagination off' -ex 'set confirm off' \
    -ex 'dprintf Port_FileReadAt,"LEU %s\n",rel' -ex run \
    --args port/build/x86/bt3_x86

python3 - "$dados" "$saida" <<'PY'
from pathlib import Path
import sys
dados, saida = map(Path, sys.argv[1:])
nomes = sorted({l.split()[1] for l in (saida/'x86.log').read_text(errors='replace').splitlines()
                if l.startswith('LEU pzs4')})
assert nomes, 'sem arquivos do boot BT4'
formatos = {1:'bt4_comum1', 2:'comum2', 3:'comum3', 4:'comum4', 5:'hud', 6:'hud',
            329:'bt4_som', 330:'bt4_som', 331:'bt4_som', 332:'bt4_som',
            448:'menu_pacote', 449:'menu_pacote', 473:'menu_pacote', 477:'menu_bpe',
            960:'folha_bpe', 961:'folha_bpe', 962:'folha_bpe'}
receita, faltam = [], []
for rel in nomes:
    volume, arquivo = rel.split('/')
    formato = formatos.get(int(Path(arquivo).stem)) if volume == 'pzs4us1' else None
    if formato: receita.append(rel+'\t'+formato)
    else: faltam.append(rel)
(saida/'receita.tsv').write_text('\n'.join(receita)+'\n')
(saida/'sem-formato.txt').write_text('\n'.join(faltam)+'\n')
assert not faltam, 'boot com arquivo sem formato explícito: '+str(faltam)
destino = saida/'dados'
destino.mkdir()
for p in dados.iterdir():
    if p.name not in {'mods', 'saves'}:
        (destino/p.name).symlink_to(p.resolve(), target_is_directory=p.is_dir())
print('RECEITA:', len(receita), 'arquivos com formato explícito')
PY
gcc -std=c89 -O2 -w -o "$saida/conv_tool" \
    $(find port/x360/conv -name '*.c' ! -name conv_jogo.c)
python3 port/x360/tools/bt4_sonda_formatos.py "$dados" "$saida/dados/mods" \
    "$saida/receita.tsv" "$saida/conv_tool" 2>&1 | tee "$saida/conversao.log"
cut -f1 "$saida/receita.tsv" | sort > "$saida/esperados.txt"
sort "$saida/dados/mods/convertidos.txt" > "$saida/convertidos.txt"
cmp "$saida/esperados.txt" "$saida/convertidos.txt"
if [ -n "$imagens" ]; then export BT3_IMAGENS="$saida/img/ppc/lista.txt"; fi
executa ppc env SEMMAPA=1 BT3_DATA="$saida/dados" BT3_LEU=1 \
    BT3_CONVERTIDOS="$saida/dados/mods/convertidos.txt" BT3_SAVES="$saida/saves-ppc" \
    timeout 1800 qemu-ppc port/build/ppc/bt3_ppc
for alvo in x86 ppc; do
    python3 port/x360/tools/roteiros.py telas "$saida/$alvo.log" > "$saida/$alvo.telas"
done
python3 port/x360/tools/roteiros.py compara "$saida/x86.telas" "$saida/ppc.telas" \
    2>&1 | tee "$saida/compara.log"
if [ -n "$imagens" ]; then
    python3 port/x360/tools/roteiros.py compara_imagens "$saida/img/x86/lista.txt" \
        "$saida/img/x86" "$saida/img/ppc" --saidas "$saida/x86.log" "$saida/ppc.log" \
        --telas "$saida/x86.telas" 2>&1 | tee "$saida/imagens-compara.log"
fi
printf 'TUDO CERTO: boot BT4 completo e telas iguais; sem prova de combate\n' \
    | tee -a "$saida/resumo.txt"
