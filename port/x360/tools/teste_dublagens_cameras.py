#!/usr/bin/env python3
"""Câmeras com última chave sem cauda: bytes inteiros e leitores reais.

Com --ppc, executar pela vez do emulador. A página após cada câmera é
inacessível. Não inicia uma luta nem aprova a ISO inteira.
"""
import argparse
import ctypes as C
from pathlib import Path
import resource
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def u32(b, a):
    return struct.unpack_from('<I', b, a)[0]


def esperado(b):
    exigir(len(b) >= 36, 'cabeçalho curto')
    canais, n, pose = u32(b, 8), u32(b, 12), u32(b, 24)
    exigir(n <= 64 and canais + n*16 <= len(b) and pose + 32 <= len(b), 'canais/pose fora')
    campos = set(range(4, 36, 4)) | set(range(pose, pose+32, 4))
    for c in range(canais, canais+n*16, 16):
        campos.update(range(c, c+16, 4))
        inicio, k = u32(b, c+4), u32(b, c+8)
        exigir(k <= 4096 and inicio <= len(b) and
                (not k or inicio + (k-1)*32 + 12 <= len(b)), 'chaves fora')
        for j in range(k):
            a = inicio + j*32
            # As completas conservam a receita USA. Na última incompleta,
            # só flags/time/value são números; os bytes restantes são opacos.
            campos.update(range(a, a+(32 if a+32 <= len(b) else 12), 4))
    saida = bytearray(b)
    for a in campos:
        saida[a:a+4] = b[a:a+4][::-1]
    return bytes(saida)


def comparar(b, saida):
    exigir(saida == esperado(b), 'câmera inteira diferente')


def cameras(b, modelo=False):
    if modelo:
        return [(u32(b, j*4), u32(b, (j+1)*4)) for j in range(37, 44)
                if u32(b, j*4) != u32(b, (j+1)*4)]
    a = u32(b, 24)
    x = a + u32(b, a+32)
    n = u32(b, x)
    exigir(n == 4, 'pacote de câmera diferente')
    return [(x+u32(b, x+j*4), x+u32(b, x+(j+1)*4)) for j in range(1, n+1)
            if u32(b, x+j*4) != u32(b, x+(j+1)*4)]


def main():
    casos = carregar('cameras')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ/'gamedata')
    ap.add_argument('--conv-anterior', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True)
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p/'cameras.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'cameras.so'))
    class Ctx(C.Structure):
        # espelho do começo de ConvCtx (conv.h): medidas vem antes de buf; o resto (tolerante, crus, aliases) vira folga
        _fields_ = [('medidas', C.c_void_p), ('buf', C.c_void_p), ('tam', C.c_ulong), ('nome', C.c_char_p),
                    ('feito', C.c_void_p), ('bits', C.c_int), ('erro', C.c_int), ('msg', C.c_char*240),
                    ('resto', C.c_char*4096)]
    lib.Conv_Iniciar.argtypes = [C.POINTER(Ctx), C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p]
    lib.Conv_Camera.argtypes = [C.POINTER(Ctx), C.c_ulong, C.c_ulong]
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]

    def converter(b, motivo=None, bits=False):
        buf = C.create_string_buffer(bytes(b), len(b))
        marcas = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        c = Ctx()
        lib.Conv_Iniciar(C.byref(c), b'camera', buf, len(b), marcas)
        c.bits = int(bits)
        lib.Conv_Camera(C.byref(c), 0, len(b))
        if motivo:
            exigir(c.erro and motivo in c.msg.decode(), f'negativo: {c.erro}, {c.msg!r}')
            print('cópia recusada por '+motivo, flush=True)
        else:
            cobertura = marcas.raw
            exigir(not c.erro and (all((cobertura[i//8] >> (i%8)) & 1 for i in range(len(b)))
                                   if bits else all(cobertura)), f'conversão/cobertura: {c.msg!r}')
        return buf.raw

    comandos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-msse2', '-mfpmath=sse'])]
    if args.ppc:
        comandos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char', '-DPORT_BIG_ENDIAN']))
    for alvo, cc in comandos:
        subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffp-contract=off',
                        '-ffunction-sections', '-fdata-sections', '-I', str(RAIZ/'include'),
                        '-Wl,--gc-sections', '-o', str(p/alvo),
                        str(RAIZ/'port/x360/headless/teste_cameras_dublagens.c'),
                        str(RAIZ/'src/battle/btl_demo_cam.c')], check=True)

    raw, out = p/'crua.bin', p/'convertida.bin'
    total = 0
    origens = [('usa', args.dados_usa, [1473, 1482]),
               ('mod1', args.dados_mod1, casos['mod1']['ids']),
               ('mod2', args.dados_mod2, casos['mod2']['ids'])]
    dados, ref = p/'origem', p/'referencia'
    (dados/'pzs3us1').mkdir(parents=True); ref.mkdir()
    for iso, origem, ids in origens:
        for i in ids:
            nome = f'pzs3us1/{i:05d}.bin'
            b = (origem/nome).read_bytes()
            trechos = cameras(b, i == 1473)
            exigir(trechos, 'nenhuma câmera testada')
            normal = bytearray(b)
            saida_esperada = {}
            for a, z in trechos:
                camera = b[a:z]
                convertido = converter(camera)
                comparar(camera, convertido)
                exigir(converter(camera, bits=True) == convertido, 'mapas divergentes')
                saida_esperada[a, z] = convertido
                raw.write_bytes(camera); out.write_bytes(convertido)
                x = subprocess.run([str(p/'x86'), str(raw)], check=True, capture_output=True).stdout
                if args.ppc:
                    y = subprocess.run(['qemu-ppc', str(p/'ppc'), str(out)], check=True, capture_output=True).stdout
                    exigir(x == y, f'{iso}/{i}: avaliação real divergente')
                (p/f'{iso}-{i}-{a}-leitor.txt').write_bytes(x)
                # Referência dos outros recursos: versão r9 sobre uma cópia
                # cuja câmera é vazia e válida, sem alterar índices ou posições.
                normal[a:z] = bytes(z-a)
                struct.pack_into('<I', normal, a+8, 0x50)
                struct.pack_into('<I', normal, a+24, 0x30)
                total += 1
            (dados/nome).write_bytes(b)
            antigo = subprocess.run([str(args.conv_anterior), str(dados), nome], capture_output=True)
            exigir(antigo.returncode == ({'usa': 0, 'mod1': casos['mod1']['antes'], 'mod2': casos['mod2']['antes']}[iso]),
                    'resultado anterior mudou')
            (dados/nome).write_bytes(normal)
            subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(dados), nome],
                           check=True, stdout=subprocess.DEVNULL)
            referencia = bytearray((ref/nome).read_bytes())
            for (a, z), convertido in saida_esperada.items():
                referencia[a:z] = convertido
            buf = C.create_string_buffer(b, len(b)); marcas = C.create_string_buffer(len(b))
            msg = C.create_string_buffer(256)
            rc = lib.Conv_Arquivo(nome.encode(), buf, len(b), marcas, msg, 256)
            exigir(rc == 1 and all(marcas.raw) and buf.raw == referencia,
                    f'{iso}/{i}: arquivo completo/cobertura divergente: {msg.value!r}')
            print(f'{iso}/{i}: arquivo inteiro e câmeras conformes', flush=True)

    b = (args.dados_mod2/f"pzs3us1/{casos['mod2']['negativo']:05d}.bin").read_bytes()
    a, z = cameras(b)[0]; b = b[a:z]
    fim_vivo = u32(b, 8) + 5*16
    chave = u32(b, fim_vivo+4) + (u32(b, fim_vivo+8)-1)*32
    exigir(len(b)-chave == 16, 'a última chave não perdeu 16 bytes')
    saida = converter(b)
    for pos in (12, chave+8, len(b)-1):
        ruim = bytearray(saida); ruim[pos] ^= 1
        try:
            comparar(b, ruim)
        except ValueError:
            print(f'comparador recusou byte adulterado em {pos}', flush=True)
        else:
            raise ValueError('comparador aceitou alteração')
    if args.ppc:
        raw.write_bytes(b)
        x = subprocess.run([str(p/'x86'), str(raw)], check=True, capture_output=True).stdout
        ruim = bytearray(saida); ruim[chave+8] ^= 1; out.write_bytes(ruim)
        y = subprocess.run(['qemu-ppc', str(p/'ppc'), str(out)], check=True, capture_output=True).stdout
        exigir(x != y, 'leitor aceitou valor de chave adulterado')
        print('leitor real recusou valor da última chave adulterado', flush=True)
    for pos, valor, motivo in [(8, len(b), 'canais'), (12, 65, 'canais'),
                               (24, len(b)-31, 'canais'), (fim_vivo+4, 0xffffffff, 'chaves'),
                               (fim_vivo+8, 4097, 'chaves'), (fim_vivo+8, 35, 'chaves')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, motivo)
    converter(b[:35], 'cabeçalho curto')
    converter(b[:chave+11], 'chaves')
    # Confirmar que a página de guarda acusa um campo lido ausente,
    # em vez de completar a fonte com memória que o arquivo não fornece.
    raw.write_bytes(b[:chave+8]); out.write_bytes(saida[:chave+8])
    for alvo, comando in [('x86', [str(p/'x86'), str(raw)])] + (
            [('ppc', ['qemu-ppc', str(p/'ppc'), str(out)])] if args.ppc else []):
        r = subprocess.run(comando, capture_output=True, timeout=15)
        exigir(r.returncode in (-11, 139), f'{alvo}: guarda não acusou campo ausente: {r.returncode}')
        print(f'{alvo}: guarda acusou valor da última chave ausente', flush=True)
    for cauda in range(5):
        curto = b[:chave+12+cauda]
        comparar(curto, converter(curto))
    print(f'Câmeras: seis arquivos, {total} recursos, leitores e negativos; tudo certo', flush=True)


if __name__ == '__main__':
    main()
