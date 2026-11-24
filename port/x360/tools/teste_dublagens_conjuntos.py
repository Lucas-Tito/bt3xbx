#!/usr/bin/env python3
"""Emissores e câmera final do caso da mod2, pelos leitores reais e sem completar a origem.

Com --ppc, executar pela vez. Os recursos anteriores usam a referência
normalizada privada; índices, cabeçalho vazio, chaves finais e câmera têm
interpretação independente. Não executa partículas ou aprova uma ISO inteira.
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
    a = u32(b, 24)
    x, y, z = (a + u32(b, a+i*4) for i in (2, 3, 4))
    cam = a + u32(b, a+32)
    return x, y, z, cam, cam+64


def palavras(b):
    exigir(len(b) % 4 == 0, 'palavras incompletas')
    return b''.join(b[i:i+4][::-1] for i in range(0, len(b), 4))


def cabecalho(b):
    exigir(len(b) >= 64 and b[4:8] == bytes(4), 'cabeçalho não vazio')
    return palavras(b[:4])+b[4:8]+palavras(b[8:32])+b[32:40]+palavras(b[40:64])+b[64:]


def referencia(b, anterior):
    x, y, z, cam, ini = limites(b)
    n, h, ultimo = u32(b, x), x+u32(b, x+4), x+u32(b, x+u32(b, x)*4)
    saida = bytearray(anterior)
    saida[x:h] = palavras(b[x:h])
    saida[ultimo:ultimo+0x114] = palavras(b[ultimo:ultimo+0x114])
    saida[ultimo+0x114:y] = b[ultimo+0x114:y]
    saida[y:z] = cabecalho(b[y:z])
    saida[cam:ini] = palavras(b[cam:ini])
    saida[ini:] = esperado(b[ini:])
    exigir(n == 37 and ultimo+0x114 <= y and u32(b, x+(n+1)*4) == y-x+16,
           'amostra fora do escopo')
    return bytes(saida)


def conferir_leitor(b, texto):
    h = u32(b, 4)
    grupos, partes = b[h+4:h+6]
    esperadas, corpo = [], [f'cabecalho {h} {u32(b, h):x} {grupos} {partes}']
    k, par, res, chaves = 2, 0, 0, 0
    for g in range(grupos):
        tipo, np, nr = b[h+64+g*32:h+64+g*32+3]
        corpo.append(f'grupo {tipo} {np} {nr}')
        if tipo == 0:
            continue
        for _ in range(nr):
            p = u32(b, k*4) & ~3
            esperadas.append(f'textura {p} {u32(b, p)}')
            corpo.append(f'recurso {res} {p}')
            k, res = k+1, res+1
        for _ in range(np):
            p = u32(b, k*4) & ~3
            k += 1
            q = -1
            if tipo not in (2, 14):
                q = u32(b, k*4) & ~3
                k += 1
            corpo.append(f'par {par} {p} {q}')
            par += 1
        if tipo == 18:
            chaves += np*3
    linhas = texto.decode().splitlines()
    exigir(linhas[:len(esperadas+corpo)] == esperadas+corpo, 'seleção real diferente')
    resto = linhas[len(esperadas+corpo):]
    exigir(len(resto) == chaves and all(l.startswith('chave ') for l in resto), 'chaves não avaliadas')


def main():
    casos = carregar('conjuntos')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--conv-anterior', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho dentro do repositório')
    p.mkdir(parents=True)
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p/'conjuntos.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'conjuntos.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_FormatoBits.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    nome_conv = f"pzs3us1/{casos['mod2']['id']:05d}.bin"

    def converter(b, bits=False, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        mapa = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        msg = C.create_string_buffer(256)
        params = [nome_conv.encode(), buf, len(b), mapa, msg, 256]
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
    # Tipos do port, com a alocação comum do processo isolado da sonda.
    (p/'malloc_sonda.h').write_text('#undef malloc\n')
    for alvo, cc, _ in comandos:
        for sonda, fs in [('conjuntos', ['teste_conjuntos_dublagens.c', 'eft_h.c', 'eft_s.c', 'btl_scene.c']),
                           ('indices', ['teste_indices_cameras.c', 'eft_k.c', 'btl_scene.c']),
                           ('camera', ['teste_cameras_dublagens.c', 'btl_demo_cam.c'])]:
            arquivos = [str(RAIZ/'port/x360/headless'/fs[0])]+[str(RAIZ/'src/battle'/f) for f in fs[1:]]
            subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffp-contract=off',
                            '-fno-strict-aliasing', '-ffunction-sections', '-fdata-sections',
                            '-I', str(RAIZ/'include'), '-include', str(RAIZ/'port/include/port_compat.h'),
                            '-include', str(p/'malloc_sonda.h'),
                            '-Wl,--gc-sections', '-o', str(p/(sonda+'-'+alvo)), *arquivos], check=True)
    b = (args.dados_mod2/nome_conv).read_bytes()
    x, y, z, cam, ini = limites(b)
    n, ultimo = u32(b, x), x+u32(b, x+u32(b, x)*4)
    origem, ref = p/'origem', p/'referencia'
    (origem/'pzs3us1').mkdir(parents=True); ref.mkdir()
    nome = nome_conv
    (origem/nome).write_bytes(b)
    antes = subprocess.run([str(args.conv_anterior), str(origem), nome], capture_output=True)
    exigir(antes.returncode == 1 and casos['mod2']['recusa'].encode() in antes.stdout, 'recusa anterior diferente')
    # Referência dos recursos anteriores: consertos só em cópia privada,
    # sem afirmar que essa cópia seja uma ISO intacta ou uma conversão aceita.
    normal = bytearray(b)
    struct.pack_into('<I', normal, x+(n+1)*4, y-x)
    normal[y:z] = bytes(z-y)
    struct.pack_into('<3I', normal, y, 1, 64, 64)
    normal[cam:u32(b, 28)] = bytes(u32(b, 28)-cam)
    struct.pack_into('<6I', normal, cam, 4, 64, 64, 64, 64, 64)
    (origem/nome).write_bytes(normal)
    subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(origem), nome], check=True)
    esperado_inteiro = referencia(b, (ref/nome).read_bytes())
    saida = converter(b)
    exigir(saida == esperado_inteiro and converter(b, bits=True) == saida, 'arquivo inteiro/mapas diferentes')
    for pos in (x+(n+1)*4, ultimo+0x110, y+0x10, z-1, ini+0x10, len(b)-32):
        ruim = bytearray(saida); ruim[pos] ^= 1
        try:
            exigir(ruim == esperado_inteiro, 'arquivo inteiro diferente')
        except ValueError:
            print('comparador integral recusou byte adulterado', flush=True)
        else:
            raise ValueError('comparador aceitou byte adulterado')

    def executar(sonda, cru, convertido, nome, conferir=None):
        (p/'cru.bin').write_bytes(cru); (p/'convertido.bin').write_bytes(convertido)
        a = subprocess.run([str(p/(sonda+'-x86')), str(p/'cru.bin')], check=True, capture_output=True).stdout
        if conferir:
            conferir(cru, a)
        for alvo, _, prefixo in comandos:
            r = subprocess.run([*prefixo, str(p/(sonda+'-'+alvo)),
                                str(p/('cru.bin' if alvo == 'x86' else 'convertido.bin'))], check=True, capture_output=True)
            exigir(r.stdout == a, 'leitor real diferente: '+nome)
            if conferir:
                conferir(cru, r.stdout)
            (p/f'{nome}-{alvo}.txt').write_bytes(r.stdout)
        return a

    executar('conjuntos', b[x:y], saida[x:y], 'mod2-carga', conferir_leitor)
    executar('conjuntos', b[y:z], saida[y:z], 'mod2-vazio', conferir_leitor)
    executar('camera', b[ini:], saida[ini:], 'mod2-camera')
    a = u32(b, 24)
    selecao = executar('indices', b[a:], saida[a:], 'mod2-indices')
    exigir(selecao.decode().splitlines() == ['camera 1 -1 -1', f'camera 2 {ini-a} {ini-a}',
                                            'camera 3 -1 -1'], 'gerenciadores selecionaram outra câmera')
    alvo, _, prefixo = comandos[-1]
    ruim = bytearray(b[a:] if alvo == 'x86' else saida[a:])
    ruim[cam-a+8+(0 if alvo == 'x86' else 3)] ^= 4
    (p/'mutante.bin').write_bytes(ruim)
    r = subprocess.run([*prefixo, str(p/('indices-'+alvo)), str(p/'mutante.bin')], check=True, capture_output=True)
    try:
        exigir(r.stdout == selecao, 'câmera selecionada diferente')
    except ValueError:
        print('gerenciadores reais recusaram índice de câmera adulterado', flush=True)
    else:
        raise ValueError('seleção aceitou índice adulterado')
    # Controles USA aceitos antes: saída inteira idêntica à versão anterior,
    # carregador e chaves avaliados com a mesma guarda nas duas arquiteturas.
    for i in (1482, 1782):
        controle = (RAIZ/f'gamedata/pzs3us1/{i:05d}.bin').read_bytes()
        convertido = converter(controle)
        nome_usa = f'pzs3us1/{i:05d}.bin'
        (origem/nome_usa).write_bytes(controle)
        subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(origem), nome_usa], check=True)
        exigir((ref/nome_usa).read_bytes() == convertido, 'controle USA alterado')
        cx, cy, _, _, _ = limites(controle)
        executar('conjuntos', controle[cx:cy], convertido[cx:cy], f'usa-{i}', conferir_leitor)

    h = x+u32(b, x+4)
    grupo2 = h+64+32
    for pos, valor, motivo in [(x+n*4, y-x, 'início fora'), (x+(n+1)*4, y-x+64, 'fora de ordem'),
                               (x+n*4, y-x-0x110, 'últimas chaves'), (y+4, 1, '0 entradas'),
                               (y+4, 0x100, '0 entradas'),
                               (grupo2, (u32(b, grupo2) & 0xffffff00) | 5, 'grupos não determinados'),
                               (grupo2, (u32(b, grupo2) & 0xffffff00) | 19, 'grupos não determinados'),
                               (h, u32(b, h) ^ 1, 'últimas chaves'),
                               (cam+12, u32(b, cam+12)-4, 'chaves')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, motivo=motivo)
    # As duas tabelas de fora de ordem (chave `fora_de_ordem` de cada mod) ainda começam a última chave fora do conjunto.
    for dados, s in ((args.dados_mod2, 'mod2'), (args.dados_mod1, 'mod1')):
        converter((dados/f"pzs3us1/{casos[s]['fora_de_ordem']:05d}.bin").read_bytes(), motivo='fora de ordem')

    # Negativos dos leitores: índice dentro da origem, valor final e máscara
    # do vazio. Exigem que o comparador correspondente veja a alteração.
    for nome, cru, convertido, pos, selecao in [
            ('índice', b[x:y], saida[x:y], 8, True),
            ('chave final', b[x:y], saida[x:y], ultimo-x+0x110, False),
            ('máscara vazia', b[y:z], saida[y:z], 0, True)]:
        alvo, _, prefixo = comandos[-1]
        ruim = bytearray(cru if alvo == 'x86' else convertido)
        ruim[pos+(0 if alvo == 'x86' else 3)] ^= 4 if pos == 8 else 1
        (p/'mutante.bin').write_bytes(ruim)
        r = subprocess.run([*prefixo, str(p/('conjuntos-'+alvo)), str(p/'mutante.bin')], capture_output=True)
        a = executar('conjuntos', cru, convertido, 'negativo-base', conferir_leitor)
        try:
            exigir(r.returncode == 0, 'leitor interrompido')
            if selecao:
                conferir_leitor(cru, r.stdout)
            else:
                exigir(r.stdout == a, 'chave diferente')
        except ValueError:
            print('leitor real recusou '+nome+' adulterado', flush=True)
        else:
            raise ValueError('leitor aceitou mutante: '+nome)

    # A avaliação da câmera também deve denunciar o valor de uma chave.
    canais = u32(b, ini+8)
    canal = next(c for c in range(canais, canais+u32(b, ini+12)*16, 16) if u32(b, ini+c+8))
    pos = u32(b, ini+canal+4)+8
    alvo, _, prefixo = comandos[-1]
    ruim = bytearray(b[ini:] if alvo == 'x86' else saida[ini:])
    ruim[pos+(0 if alvo == 'x86' else 3)] ^= 1
    (p/'mutante.bin').write_bytes(ruim)
    r = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(p/'mutante.bin')], check=True, capture_output=True)
    a = executar('camera', b[ini:], saida[ini:], 'camera-negativo-base')
    try:
        exigir(r.stdout == a, 'avaliação diferente')
    except ValueError:
        print('avaliação real recusou chave de câmera adulterada', flush=True)
    else:
        raise ValueError('avaliação aceitou chave adulterada')

    ultima = max(u32(b, ini+c+4)+(u32(b, ini+c+8)-1)*32
                 for c in range(canais, canais+u32(b, ini+12)*16, 16) if u32(b, ini+c+8))
    converter(b[:ini+ultima+8], motivo='chaves')
    for sonda, cru, convertido in [('conjuntos', b[x:ultimo+0x110], saida[x:ultimo+0x110]),
                                  ('camera', b[ini:ini+ultima+8], saida[ini:ini+ultima+8])]:
        (p/'cru.bin').write_bytes(cru); (p/'convertido.bin').write_bytes(convertido)
        for alvo, _, prefixo in comandos:
            r = subprocess.run([*prefixo, str(p/(sonda+'-'+alvo)),
                                str(p/('cru.bin' if alvo == 'x86' else 'convertido.bin'))], capture_output=True)
            exigir(r.returncode in (-11, 139), 'guarda não acusou campo ausente')
            print(alvo+': guarda acusou campo ausente em '+sonda, flush=True)
    print('Conjuntos: caso da mod2, dois controles USA, três chaves e câmera na cauda; tudo certo', flush=True)


if __name__ == '__main__':
    main()
