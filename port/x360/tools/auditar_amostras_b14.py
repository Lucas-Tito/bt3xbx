#!/usr/bin/env python3
"""Compara os leitores reais de todas as animações B14, sem iniciar o jogo.

Cada grupo ocupa uma vaga externa de vez.sh. Só a entrada PPC preparada
chega ao emulador; o original e o filtro nativo servem de referência PC.
Os registros são comparados por fluxos, sem guardar gigabytes de amostras.
"""
import argparse
import ctypes
import hashlib
import json
import re
from pathlib import Path
import struct
import subprocess
import time

from bt4_censo_formatos import Conversor, construir, identificar
from teste_pose_vistas_b14 import preparar_amostradores, funcao


def preparar(raiz, saida):
    preparar_amostradores(raiz, saida)
    fonte = (raiz/'port/src/plat_game.c').read_text()
    filtro = '#include <stdint.h>\nint PortGame_AnimationCapacity(void) {return 65536;}\n'
    filtro += funcao(fonte, 'u32(')+funcao(fonte, 'PortGame_CheckAnimation(')
    (saida/'filtro.c').write_text(filtro)
    subprocess.run(['gcc', '-std=gnu89', '-O2', '-shared', '-fPIC', str(saida/'filtro.c'), '-o', str(saida/'filtro.so')], check=True)
    construir(saida/'conv.so')
    for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char', '-DPORT_BIG_ENDIAN'])):
        subprocess.run(cc+['-std=gnu89', '-O2', '-ffp-contract=off', '-fno-strict-aliasing', '-Wno-sign-compare',
                          '-Wall', '-Wextra', '-Werror', '-I'+str(raiz/'include'), '-include', str(saida/'tipos.h'),
                          str(saida/'amostradores.c'), str(raiz/'port/x360/headless/amostra_animacao_lote.c'),
                          '-lm', '-o', str(saida/('amostra_'+v))], check=True)
    subprocess.run(['gcc', '-std=c89', '-pedantic-errors', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-Wdeclaration-after-statement', str(raiz/'port/x360/headless/confere_amostras_animacao.c'),
                    '-o', str(saida/'comparador')], check=True)


def provar_comparador(saida):
    base = struct.pack('<4I8f', 1, 3, 4, 5, *([0.5]*8))
    a, b = saida/'prova-a.bin', saida/'prova-b.bin';a.write_bytes(base)
    recusas = 0
    def rodar(d, esperado):
        b.write_bytes(d)
        r = subprocess.run([str(saida/'comparador'), str(a), str(b)], capture_output=True, text=True)
        assert r.returncode == esperado, (r.returncode, r.stdout, r.stderr)
    rodar(base, 0)
    for d in (base[:8]+struct.pack('<I', 99)+base[12:], base[:16]+struct.pack('<f', 3)+base[20:],
              base[:16]+struct.pack('<f', float('nan'))+base[20:], base[:-1], base+base, b''):
        rodar(d, 1);recusas += 1;rodar(base, 0)
    print('COMPARADOR', recusas, 'estragos recusados e positivos restaurados', flush=True)
    a.unlink();b.unlink()
    return recusas


def comparar(saida, le, be, nome):
    with (saida/(nome+'-pc.err')).open('wb') as epc, (saida/(nome+'-ppc.err')).open('wb') as eppc:
        pc = subprocess.Popen([str(saida/'amostra_pc'), str(le)], stdout=subprocess.PIPE, stderr=epc)
        ppc = subprocess.Popen(['qemu-ppc', str(saida/'amostra_ppc'), str(be)], stdout=subprocess.PIPE, stderr=eppc)
        try:
            fds = (pc.stdout.fileno(), ppc.stdout.fileno())
            r = subprocess.run([str(saida/'comparador'), *(f'/proc/self/fd/{n}' for n in fds)], pass_fds=fds,
                               capture_output=True, text=True, timeout=1800)
            if r.returncode:
                raise ValueError(r.stderr.strip() or 'comparador recusou')
            pc.stdout.close();ppc.stdout.close()
            assert pc.wait(timeout=10) == ppc.wait(timeout=10) == 0, 'leitor sem saída normal'
            return r.stdout.strip()
        finally:
            for proc in (pc, ppc):
                if proc.poll() is None:proc.terminate()
            for proc in (pc, ppc):
                try:proc.wait(timeout=10)
                except subprocess.TimeoutExpired:proc.kill();proc.wait()
                if proc.stdout and not proc.stdout.closed:proc.stdout.close()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path);p.add_argument('saida', type=Path)
    p.add_argument('--grupo', type=int, default=0);p.add_argument('--grupos', type=int, default=4)
    p.add_argument('--max-bancos', type=int)
    a = p.parse_args()
    if not 0 <= a.grupo < a.grupos:p.error('grupo fora do intervalo')
    a.saida = a.saida.resolve();a.dados = a.dados.resolve()
    identificar(a.dados)
    a.saida.mkdir(parents=True, exist_ok=False)
    raiz = Path(__file__).resolve().parents[3]
    preparar(raiz, a.saida)
    res = {'grupo':a.grupo, 'grupos':a.grupos, 'commit':subprocess.check_output(['git', '-C', str(raiz), 'rev-parse', 'HEAD'], text=True).strip(),
           'limite_bancos':a.max_bancos, 'bancos':[], 'falhas':[], 'BPE':0, 'trilhas_filtradas':0,
           'verificador_recusas':provar_comparador(a.saida),
           'sha256_amostradores':hashlib.sha256((a.saida/'amostradores.c').read_bytes()).hexdigest(),
           'sha256_filtro':hashlib.sha256((a.saida/'filtro.c').read_bytes()).hexdigest(),
           'limites':'Prova isolada, sem jogo, imagem, renderização, retarget ou banco oficial; libm 2e-6; NaN compara por classe e é contado.'}
    c = Conversor(a.saida/'conv.so')
    abrir = c.lib.Conv_BpeAbrir
    abrir.argtypes, abrir.restype = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_ulong], ctypes.c_int
    filtro = ctypes.CDLL(str(a.saida/'filtro.so')).PortGame_CheckAnimation
    filtro.argtypes, filtro.restype = [ctypes.c_void_p, ctypes.c_int], ctypes.c_int
    inicio = time.monotonic()
    for ind in list(range(1750,2000))[a.grupo::a.grupos]:
        rel = f'pzs4us2/{ind:05}.bin';d = (a.dados/rel).read_bytes()
        if not any(d) or d[:2] == b'\x80\0':continue
        le, be = a.saida/f'{ind}-le.bin', a.saida/f'{ind}-be.bin'
        t0 = time.monotonic()
        try:
            preparado, _ = c.converter(d, 'bt4_personagem_anim', rel)
            n, = struct.unpack_from('<I', d)
            ent = struct.unpack_from('<'+str(n+1)+'I', d, 4)
            contagem = filtradas = amostras = eventos = 0
            with le.open('wb') as fle, be.open('wb') as fbe:
                for j, (at, fim) in enumerate(zip(ent, ent[1:]), 1):
                    if at == fim:continue
                    raw, pack = struct.unpack_from('<II', d, at)
                    if not raw:continue
                    original = ctypes.create_string_buffer(raw);normal = ctypes.create_string_buffer(raw)
                    assert abrir(d[at+8:at+8+pack], pack, original, raw) == 1
                    novo_pack = struct.unpack_from('>I', preparado, at+4)[0]
                    assert abrir(preparado[at+8:at+8+novo_pack], novo_pack, normal, raw) == 1
                    fb, fn = filtro(original, raw), filtro(normal, raw)
                    assert fb == fn and fb >= 0, (rel, j, 'filtro alterado pelo preparo')
                    marcas, msg = ctypes.create_string_buffer(raw), ctypes.create_string_buffer(512)
                    assert c.fn(b'bt4_pose', rel.encode(), normal, raw, marcas, msg, 512) == 1, (rel, j, msg.value)
                    cab = struct.pack('<4I', raw, ind, j, 0)
                    fle.write(cab);fle.write(original.raw[:raw]);fbe.write(cab);fbe.write(normal.raw[:raw])
                    frames = struct.unpack_from('<H', original.raw, 2)[0]
                    trilhas = sum(struct.unpack_from('<H', original.raw, 6+2*i)[0] != 0 for i in range(71))
                    amostras += 2*trilhas*(2*frames+5);eventos += 2*frames+5;contagem += 1;filtradas += fb
            print('INÍCIO', rel, contagem, 'animações', amostras, 'amostras previstas', flush=True)
            resultado = comparar(a.saida, le, be, str(ind))
            medidas = {k:int(v) for k,v in re.findall(r'(\w+)=(\d+)', resultado)}
            assert medidas.get('amostras') == amostras and medidas.get('eventos') == eventos and medidas.get('animacoes') == contagem, (rel, medidas, 'cobertura incompleta')
            res['bancos'].append({'caminho':rel, 'BPE':contagem, 'amostras_previstas':amostras,
                                  'resultado':resultado, 'segundos':time.monotonic()-t0})
            res['BPE'] += contagem;res['trilhas_filtradas'] += filtradas
            le.unlink();be.unlink()
            print('CONFORME', rel, resultado, 'segundos', round(time.monotonic()-t0, 2), flush=True)
        except (ValueError, AssertionError, subprocess.SubprocessError) as erro:
            res['falhas'].append({'caminho':rel, 'erro':str(erro), 'segundos':time.monotonic()-t0})
            print('FALHA', rel, str(erro), flush=True)
        res['segundos'] = time.monotonic()-inicio
        (a.saida/'resumo.json').write_text(json.dumps(res, ensure_ascii=False, indent=2)+'\n')
        if a.max_bancos and len(res['bancos'])+len(res['falhas']) >= a.max_bancos:break
    print('RESUMO', 'BPE', res['BPE'], 'bancos', len(res['bancos']), 'falhas', len(res['falhas']), 'segundos', res.get('segundos'), flush=True)
    return int(bool(res['falhas']))


if __name__ == '__main__':raise SystemExit(main())
