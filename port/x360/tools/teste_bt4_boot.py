#!/usr/bin/env python3
"""Confere o aceite do boot com um log completo e dois logs reais reprovados."""
from pathlib import Path
import sys
import subprocess
import tempfile
raiz = Path(__file__).resolve().parents[3]
integro, falho_gdb, falho_ppc = map(Path, sys.argv[1:])
ferramenta = raiz/'port/x360/tools/bt4_boot.sh'
positivo = integro.read_bytes()
negativos = [
    ('PPC real sem desbloqueio', falho_ppc.read_bytes(), 2),
    ('GDB real mascarando saída', falho_gdb.read_bytes(), 0),
    ('fim ausente', b'\n'.join(l for l in positivo.split(b'\n') if b' fim vblank ' not in l), 0),
    ('menu ausente', b'\n'.join(l for l in positivo.split(b'\n') if b'ok tela 4 ' not in l), 0),
    ('erro antes do fim', positivo+b'\nroteiro: FALHA: erro proposital\n', 0),
    ('erro de processo com fim', positivo, 2),
    ('fim de outro roteiro', positivo.replace(b'f9_bt4_menu.txt:', b'outro.txt:'), 0),
    ('log vazio', b'', 0),
]
with tempfile.TemporaryDirectory(prefix='bt4-aceite-', dir=Path.home()) as tmp:
    log=Path(tmp)/'copia.log'
    def confere(nome, blob, rc, esperado):
        log.write_bytes(blob)
        r=subprocess.run(['bash',str(ferramenta),'--confere',str(log),str(rc)],capture_output=True,text=True)
        assert r.returncode == esperado, (nome,r.returncode,r.stdout,r.stderr)
        print(nome+': '+('conforme' if esperado==0 else 'recusado'),flush=True)
    confere('boot completo preservado',positivo,0,0)
    for nome,blob,rc in negativos: confere(nome,blob,rc,1)
    confere('cópia restaurada',positivo,0,0)
    for codigo in (0,2):
        r=subprocess.run(['gdb','--return-child-result','-batch','-nx','-ex','run','--args','/bin/sh','-c','exit '+str(codigo)],capture_output=True,text=True)
        assert r.returncode==codigo,(codigo,r.returncode,r.stdout,r.stderr)
        print('GDB propaga saída '+str(codigo)+': conforme',flush=True)
print('TUDO CERTO: oito recusas e restauração; GDB com saída real')
