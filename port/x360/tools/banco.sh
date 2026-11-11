#!/bin/bash
# Banco B14 pela imagem, dentro de uma única chamada de ~/vez.sh por grupo.
set -euo pipefail
exec python3 port/x360/tools/banco_imagem_bt4.py "$@"
