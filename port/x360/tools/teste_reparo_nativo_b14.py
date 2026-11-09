#!/usr/bin/env python3
"""Prova que o reparo antecipado na receita bt4_cenario_rebase é o Port_TagStageRepair nativo, byte a byte.

Uso: teste_reparo_nativo_b14.py DADOS. Compila a ferramenta nativa (stage_scale.cpp em C++03, como em
teste_cenario_rebase_b14.py) e a receita de diagnóstico bt4_cenario_reparo_diag (só o reparo, little-endian).
Em todos os cenários B14 (pzs4us1/01522..01719): onde o nativo muda bytes, o conversor dá os mesmos bytes; onde o
nativo não muda nada ou recusa, o conversor não repara. Negativos em cópias da arena 11: marcador quebrado num
triângulo de objeto removido, zona da malha inválida dentro do cilindro jogável e raio NaN; os dois lados recusam.
Por fim o próprio verificador é visto falhando com um byte trocado na saída nativa.
"""
import argparse, ctypes, struct, subprocess, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import teste_cenario_rebase_b14 as base_rebase
import bt4_censo_formatos as censo

RAIZ = Path(__file__).resolve().parents[3]
u32 = lambda b, o: struct.unpack_from('<I', b, o)[0]


def nativo(exe, d, dados):
    o, n = d/'o.bin', d/'n.bin'
    o.write_bytes(dados)
    if n.exists():
        n.unlink()
    rc = subprocess.run([str(exe), str(o), str(n)], capture_output=True).returncode
    return n.read_bytes() if rc == 0 else None


def diag(cv, dados, rel):
    try:
        corpo, cauda = censo.sem_cauda(dados, 'bt4_cenario')
    except ValueError:  # os índices de 2048 bytes que não são cenário (plano F9/05-arenas.md)
        corpo, cauda = dados, b''
    buf, marcas, msg = (ctypes.create_string_buffer(corpo), ctypes.create_string_buffer(len(corpo)),
                        ctypes.create_string_buffer(512))
    if cv.fn(b'bt4_cenario_reparo_diag', rel.encode(), buf, len(corpo), marcas, msg, 512) != 1:
        return None, msg.value.decode('utf-8', 'replace')
    return buf.raw[:len(corpo)]+cauda, ''


def julgar(nat, meu, orig):
    """'igual', 'nenhum' ou o motivo da divergência."""
    if nat is not None and nat != orig:
        return 'igual' if meu == nat else 'diverge: o nativo repara e o conversor não dá os mesmos bytes'
    if meu is not None and meu != orig:
        return 'diverge: o conversor repara sem o nativo'
    return 'nenhum'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    a = p.parse_args()
    with tempfile.TemporaryDirectory(prefix='bt4-reparo-', dir=Path.home()) as tmp:
        d = Path(tmp)
        cpp = d/'nativo.cpp'
        cpp.write_text('#define TAG_STAGE_SCALE_TOOL\n#define main teste_escala_original\n'+base_rebase.preparar())
        subprocess.run(['gcc', '-std=c89', '-O2', '-c', str(RAIZ/'port/x360/headless/reparo_cenario.c'),
                        '-o', str(d/'p.o')], check=True)
        subprocess.run(['g++', '-std=c++03', '-O2', str(cpp), str(d/'p.o'), '-o', str(d/'nativo')], check=True)
        lib = d/'conv.so'
        censo.construir(lib)
        cv = censo.Conversor(lib)
        iguais = nenhum = 0
        for i in range(1522, 1720):
            rel = f'pzs4us1/{i:05d}.bin'
            orig = (a.dados/rel).read_bytes()
            r = julgar(nativo(d/'nativo', d, orig), diag(cv, orig, rel)[0], orig)
            assert not r.startswith('diverge'), (rel, r)
            iguais += r == 'igual'
            nenhum += r == 'nenhum'
        assert iguais == 8, iguais
        print(f'cenários: {iguais} reparados iguais ao nativo, {nenhum} sem reparo dos dois lados')
        # negativos na arena 11 (01533): cada estrago numa cópia, os dois lados recusam
        rel = 'pzs4us1/01533.bin'
        orig = (a.dados/rel).read_bytes()
        e1 = u32(orig, 4)
        zonas = e1+u32(orig, e1+60)*4
        z7 = zonas+7*64
        removida = 0x478fc0
        tri = e1+u32(orig, removida+16)*4
        limites = e1+u32(orig, e1+64)*4
        estragos = [
            ('marcador quebrado num triângulo', tri+4, struct.pack('<I', 0xFFFF4784)),
            ('zona 7 dentro do cilindro', z7+32, struct.pack('<fff', 0.0, 0.0, 0.0)+struct.pack('<f', 0.0)),
            ('raio NaN', limites, struct.pack('<I', 0x7FC00000)),
        ]
        for nome, pos, novo in estragos:
            ruim = bytearray(orig)
            ruim[pos:pos+len(novo)] = novo
            ruim = bytes(ruim)
            nat = nativo(d/'nativo', d, ruim)
            meu, msg = diag(cv, ruim, rel)
            assert nat is None or nat == ruim, (nome, 'o nativo reparou a cópia estragada')
            assert meu is None, (nome, 'o conversor reparou a cópia estragada')
            print(f'negativo: {nome}: os dois recusam ({msg})')
        # positivo restaurado
        assert julgar(nativo(d/'nativo', d, orig), diag(cv, orig, rel)[0], orig) == 'igual'
        # o verificador visto falhando: um byte trocado na saída nativa tem de dar divergência
        nat = bytearray(nativo(d/'nativo', d, orig))
        nat[zonas+7*64+4] ^= 1
        assert julgar(bytes(nat), diag(cv, orig, rel)[0], orig).startswith('diverge')
        print('verificador: byte trocado na saída nativa visto divergindo; positivo restaurado')
    print('tudo certo')


if __name__ == '__main__':
    main()
