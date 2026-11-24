#!/usr/bin/env python3
"""Três câmeras pelos gerenciadores reais, com limites antigos preservados.

Com --ppc, executar pela vez. Confere arquivos inteiros e campos de câmeras
independentemente; os demais recursos usam a referência anterior normalizada.
Não aprova uma ISO inteira nem executa partículas ou técnicas numa luta.
"""
import argparse
import ctypes as C
from pathlib import Path
import resource
import struct
import subprocess
from teste_menus_iso import RAIZ, exigir
from teste_dublagens_cameras import esperado, u32
from dublagens_casos import carregar


def limites(b):
    a, fim = u32(b, 24), u32(b, 28)
    x = a + u32(b, a+32)
    exigir(u32(b, x) == 4 and u32(b, x+4) == 64, 'tabela diferente')
    t = [u32(b, x+j*4) for j in range(1, 6)]
    # Só três pares têm consumidor. O início seguinte só reconhece ausência.
    ativos = [(j+1, x+(t[j] & ~3)) for j in range(3) if t[j] != t[j+1]]
    inicios = [a for _, a in ativos]
    exigir(inicios == sorted(set(inicios)) and all(x+64 <= a < fim for a in inicios),
           'início ativo fora ou repetido')
    trechos = [(j, a, inicios[k+1] if k+1 < len(inicios) else fim)
               for k, (j, a) in enumerate(ativos)]
    return a, x, fim, t, trechos


def conferir_indices(b, texto):
    a, x, fim, t, trechos = limites(b)
    ativos = {j: ini-a for j, ini, _ in trechos}
    exigir(texto.decode().splitlines() == [f'camera {j} {ativos.get(j, -1)} {ativos.get(j, -1)}'
                                           for j in range(1, 4)], 'seleção real diferente')


def referencia(b, anterior):
    a, x, fim, t, trechos = limites(b)
    saida = bytearray(anterior)
    saida[x:x+64] = b''.join(b[i:i+4][::-1] for i in range(x, x+64, 4))
    saida[x+64:fim] = b[x+64:fim]
    for _, ini, z in trechos:
        saida[ini:z] = esperado(b[ini:z])
    return bytes(saida)


def comparar(saida, referencia):
    exigir(saida == referencia, 'arquivo inteiro diferente')


def main():
    casos = carregar('indices_cameras')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ/'gamedata')
    ap.add_argument('--conv-anterior', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    controle = casos['mod2']['controle']
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho dentro do repositório')
    p.mkdir(parents=True)
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p/'cameras.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'cameras.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_FormatoBits.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    def converter(b, bits=False, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        mapa = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        msg = C.create_string_buffer(256)
        params = [f'pzs3us1/{controle:05d}.bin'.encode(), buf, len(b), mapa, msg, 256]
        rc = lib.Conv_FormatoBits(b'personagem_efeitos', *params) if bits else lib.Conv_Arquivo(*params)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo diferente: {rc}, {msg.value!r}')
            print('conversor recusou cópia: '+motivo, flush=True)
        else:
            m = mapa.raw
            exigir(rc == 1 and (all((m[i//8] >> (i%8)) & 1 for i in range(len(b))) if bits else all(m)),
                   f'conversão/cobertura: {rc}, {msg.value!r}')
        return buf.raw

    comandos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-msse2', '-mfpmath=sse'], [])]
    if args.ppc:
        comandos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char',
                                  '-DPORT_BIG_ENDIAN'], ['qemu-ppc']))
    (p/'malloc_sonda.h').write_text('#undef malloc\n')
    for alvo, cc, _ in comandos:
        for sonda, fontes in [('indices', ['teste_indices_cameras.c', 'eft_k.c', 'btl_scene.c']),
                              ('camera', ['teste_cameras_dublagens.c', 'btl_demo_cam.c'])]:
            arquivos = [str(RAIZ/'port/x360/headless'/fontes[0])]+[str(RAIZ/'src/battle'/f) for f in fontes[1:]]
            subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffp-contract=off',
                            '-ffunction-sections', '-fdata-sections', '-I', str(RAIZ/'include'),
                            '-include', str(RAIZ/'port/include/port_compat.h'), '-include', str(p/'malloc_sonda.h'),
                            '-Wl,--gc-sections', '-o', str(p/(sonda+'-'+alvo)), *arquivos], check=True)
    origem, ref = p/'origem', p/'referencia'
    (origem/'pzs3us1').mkdir(parents=True); ref.mkdir()
    total = 0
    for iso, dados, ids in [('usa', args.dados_usa, [1482, 2012]),
                           ('mod2', args.dados_mod2, casos['mod2']['ids'])]:
        for i in ids:
            nome = f'pzs3us1/{i:05d}.bin'
            b = (dados/nome).read_bytes()
            a, x, fim, t, trechos = limites(b)
            (origem/nome).write_bytes(b)
            r = subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(origem), nome], capture_output=True)
            exigir(r.returncode == (0 if iso == 'usa' else 1), 'resultado anterior diferente')
            if iso != 'usa': exigir(b'[sub 8]' in r.stdout+r.stderr, 'recusa anterior fora das câmeras')
            if iso != 'usa':
                normal = bytearray(b)
                struct.pack_into('<5I', normal, x+4, *([64]*5))
                normal[x+64:fim] = bytes(fim-x-64)
                (origem/nome).write_bytes(normal)
                subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(origem), nome],
                               check=True, stdout=subprocess.DEVNULL)
            antes = (ref/nome).read_bytes()
            saida = converter(b)
            esperado_inteiro = antes if iso == 'usa' else referencia(b, antes)
            comparar(saida, esperado_inteiro)
            exigir(converter(b, bits=True) == saida, 'mapas diferentes')
            for pos in [x+12, x+20, x+64, fim-1]:
                ruim = bytearray(saida); ruim[pos] ^= 1
                try:
                    comparar(ruim, esperado_inteiro)
                except ValueError:
                    print(f'comparador integral recusou cópia em {pos}', flush=True)
                else: raise ValueError('comparador aceitou byte adulterado')
            cru, conv = p/'cru.bin', p/'convertido.bin'
            cru.write_bytes(b[a:fim]); conv.write_bytes(saida[a:fim])
            nativo = None
            for alvo, _, prefixo in comandos:
                r = subprocess.run([*prefixo, str(p/('indices-'+alvo)), str(cru if alvo == 'x86' else conv)],
                                   check=True, capture_output=True).stdout
                conferir_indices(b, r)
                if nativo is not None: exigir(r == nativo, 'gerenciadores PPC diferentes')
                nativo = r
                (p/f'{iso}-{i}-{alvo}-indices.txt').write_bytes(r)
            # Ver o próprio verificador da seleção falhar com um índice ativo alterado.
            ruim = bytearray(b if comandos[-1][0] == 'x86' else saida)
            pos = x+8+(0 if comandos[-1][0] == 'x86' else 3)
            ruim[pos] ^= 4
            conv.write_bytes(ruim[a:fim])
            alvo, _, prefixo = comandos[-1]
            r = subprocess.run([*prefixo, str(p/('indices-'+alvo)), str(conv)], capture_output=True)
            try:
                exigir(r.returncode == 0, 'leitor interrompido')
                conferir_indices(b, r.stdout)
            except ValueError:
                print('seleção real recusou índice adulterado', flush=True)
            else: raise ValueError('seleção aceitou índice adulterado')
            for j, ini, z in trechos:
                cru.write_bytes(b[ini:z]); conv.write_bytes(saida[ini:z])
                nativo = subprocess.run([str(p/'camera-x86'), str(cru)], check=True, capture_output=True).stdout
                for alvo, _, prefixo in comandos:
                    r = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(cru if alvo == 'x86' else conv)],
                                       check=True, capture_output=True).stdout
                    comparar(r, nativo)
                    (p/f'{iso}-{i}-{j}-{alvo}-camera.txt').write_bytes(r)
                # O comparador da avaliação também precisa acusar um valor
                # numérico adulterado, executado pelo mesmo leitor real.
                camera = b[ini:z]
                canais = u32(camera, 8)
                canal = next(c for c in range(canais, canais+u32(camera, 12)*16, 16) if u32(camera, c+8))
                chave = u32(camera, canal+4)
                alvo, _, prefixo = comandos[-1]
                ruim = bytearray(camera if alvo == 'x86' else saida[ini:z])
                ruim[chave+8+(0 if alvo == 'x86' else 3)] ^= 1
                conv.write_bytes(ruim)
                r = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(conv)], check=True, capture_output=True)
                try:
                    comparar(r.stdout, nativo)
                except ValueError:
                    print('avaliação real recusou valor adulterado', flush=True)
                else: raise ValueError('avaliação aceitou chave adulterada')
                total += 1
            print(f'{iso}/{i}: arquivo inteiro, três pares e avaliação real conformes', flush=True)
    b = (args.dados_mod2/f'pzs3us1/{controle:05d}.bin').read_bytes()
    a, x, fim, t, trechos = limites(b)
    for pos, valor, motivo in [(x+8, len(b)-x+4, 'início ativo'), (x+8, 0, 'início ativo'),
                               (x+64+12, 65, 'canais'), (x+64+8, 0xffffffff, 'canais'),
                               (x+64+24, 0xffffffff, 'canais')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, motivo=motivo)
    # O limite disponível é o da origem externa, nunca uma reserva de heap.
    ini = trechos[0][1]
    camera = b[ini:fim]
    canais = u32(camera, 8)
    chave = max(u32(camera, c+4)+(u32(camera, c+8)-1)*32
                for c in range(canais, canais+u32(camera, 12)*16, 16) if u32(camera, c+8))
    ruim = bytearray(b[:ini+chave+8])
    struct.pack_into('<I', ruim, 28, len(ruim))
    converter(ruim, motivo='chaves')
    cru.write_bytes(camera[:chave+8]); conv.write_bytes(esperado(camera)[:chave+8])
    for alvo, _, prefixo in comandos:
        r = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(cru if alvo == 'x86' else conv)], capture_output=True)
        exigir(r.returncode in (-11, 139), 'guarda não acusou campo ausente')
        print(alvo+': guarda acusou chave ausente', flush=True)
    for dados, i in [(args.dados_mod1, casos['mod1']['final']), (args.dados_mod2, casos['mod2']['final'])]:
        b = (dados/f'pzs3us1/{i:05d}.bin').read_bytes()
        exigir(converter(b) == converter(b, bits=True), 'mapas das câmeras finais diferentes')
        print(f'{i:05d}: câmera final presente aceita; prova integral no teste dos limites', flush=True)
    converter((args.dados_mod1/f"pzs3us1/{casos['mod1']['inicio_ativo']:05d}.bin").read_bytes(), motivo='início ativo')
    print(f'Índices de câmeras: {total} câmeras, recusas antigas; tudo certo', flush=True)


if __name__ == '__main__':
    main()
