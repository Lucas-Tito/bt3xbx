#!/usr/bin/env bash
# Listagem de máquina do cl (-FAcs) de gs_gs_core.c e gs_gs_draw.c, com as opções da build_f2.sh.
#   port/x360/tools/cl_listagem.sh ENTRADA SAIDA     (ENTRADA: pasta do c89.py, dentro da raiz do repositório)
#   depois: python3 port/x360/tools/cl_regs.py SAIDA/gs_gs_core.cod gv_entra vram_rw_nuc ...
set -euo pipefail
RAIZ=$(cd "$(dirname "$0")/../../.." && pwd); cd "$RAIZ"
ENT=$1; SAI=$2; mkdir -p "$SAI"
XDK_DIR=${XDK_DIR:-$HOME/Documentos/CollectionUI/sdk/XDK}
docker run --rm -v "$RAIZ":/app -v "$XDK_DIR/lib/xbox":/xdk/lib/xbox:ro -w /app -e WINEDEBUG=-all collectionui-xdk:light bash -c "
 wineboot -i >/dev/null 2>&1 || true
 for n in gs_gs_core gs_gs_draw; do wine /xdk/bin/win32/cl.exe -nologo -TC -D _XBOX -c -Ox -Oi -fp:precise -fp:except- -GS- -Gy -GF -MT -W3 -Zi -FAcs -Fa$SAI/\$n.cod -Fo$SAI/\$n.obj -Fd$SAI/ $ENT/\$n.c > $SAI/\$n.txt 2>&1; done
 chown -R $(id -u):$(id -g) $SAI"
