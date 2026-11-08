"""Deslocamentos do contexto de memória, extraídos do DWARF das builds julgadas."""
import functools
import json
from pathlib import Path
import subprocess


CAMPOS = {
    'Bracket': ('imageRes', 'loadState', 'texVs'),
    'MTexRes': ('tex',),
    'ViewProgress': ('mode',),
    'BtlPool': ('slots', 'arenaMem', 'arenaMask'),
    'BtlPoolSlot': ('base', 'cur', 'size', 'used'),
    'BtlObjWork': ('table.objs', 'table.usedObjs.head', 'table.usedObjs.tail', 'table.usedObjs.count'),
    'BtlObjNode': ('obj', 'link.prev', 'link.next'),
    'BObj': ('push',),
    'SndMgr': ('bank', 'iopBuf'),
    'SndBank': ('seqIop', 'hdIop'),
    'ChrView': ('loading', 'stageOn', 'visible', 'cur', 'slot'),
    'ChrViewSlot': ('file',),
    'ChrViewFile': ('buf', 'size', 'id'),
}


@functools.lru_cache(maxsize=16)
def _extrair(programa, tamanho, instante):
    codigo = '''
import gdb, json
gdb.execute('set max-value-size unlimited')
saida = {}
for nome, campos in ESPEC.items():
    t = gdb.lookup_type(nome)
    reg = {'tamanho': t.sizeof}
    for campo in campos:
        expr = '((%s*)0)->%s' % (nome, campo)
        tipo = gdb.parse_and_eval(expr).type.strip_typedefs()
        n = tipo.sizeof
        passo = tipo.target().sizeof if tipo.code == gdb.TYPE_CODE_ARRAY else n
        reg[campo] = [int(gdb.parse_and_eval('&(' + expr + ')')), n, passo]
    saida[nome] = reg
print('LAYOUT_VIVO ' + json.dumps(saida, sort_keys=True))
'''.replace('ESPEC', repr(CAMPOS))
    r = subprocess.run(['gdb-multiarch', '-batch', '-nx', programa, '-ex', 'python\n' + codigo],
                       capture_output=True, text=True)
    linhas = [l.removeprefix('LAYOUT_VIVO ') for l in r.stdout.splitlines() if l.startswith('LAYOUT_VIVO ')]
    if r.returncode or len(linhas) != 1 or 'Traceback' in r.stderr:
        raise ValueError('DWARF do contexto ausente ou inválido: ' + r.stderr)
    return json.loads(linhas[0])


def extrair(programa):
    p = Path(programa).resolve()
    st = p.stat()
    return _extrair(str(p), st.st_size, st.st_mtime_ns)


def pareados(programas):
    a, b = map(extrair, programas)
    if a != b:
        raise ValueError('layout vivo diferente entre x86 e PPC')
    return a
