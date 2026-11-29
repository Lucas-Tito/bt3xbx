#!/usr/bin/env python3
"""Tabelas compactas dos efeitos e caudas, com os leitores reais x86/PPC.

Só os índices, bits e caudas têm interpretação independente nova. Os demais
recursos são comparados à versão anterior sobre uma cópia normalizada privada.
Com --ppc, executar pela vez do emulador. Não aprova uma ISO inteira.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from teste_dublagens_cameras import esperado, cameras
from dublagens_casos import carregar


def u32(b, p):
    return struct.unpack_from('<I', b, p)[0]


def limites(b):
    a, z = u32(b, 24), u32(b, 28)
    t = struct.unpack_from('<12I', b, a)
    exigir(t[0] == 11 and t[1] in (48, 64), 'tabela diferente')
    exigir(t[1]+8 <= t[2] and list(t[1:10]) == sorted(t[1:10]) and t[9] <= z-a,
           'oito recursos fora de ordem ou do arquivo')
    exigir(not u32(b, a+t[1]) & 0x380, 'bits dos recursos ausentes ligados')
    exigir(u32(b, a+t[1]+4) == 0, 'bits indiretos fora do escopo')
    exigir((t[1] == 48 and t[10:] == (0, 0)) or
           (t[1] == 64 and t[10:] == (t[9], t[9]) and
            t[8] <= u32(b, a+48) <= t[9] and not u32(b, a+48) % 4),
           'índices finais diferentes')
    return a, z, t


def normalizar(b):
    a, z, t = limites(b)
    delta = 64-t[1]
    # A versão anterior recebe os mesmos recursos, com uma tabela canônica
    # e sem os bytes depois do fim. Nunca substituir a origem por esta cópia.
    tabela = [11, *(x+delta for x in t[1:9]), *([t[9]+delta]*4), 0, 0, 0]
    pacote = struct.pack('<16I', *tabela)+b[a+t[1]:a+t[9]]
    normal = bytearray(b[:a]+pacote+b[z:])
    struct.pack_into('<I', normal, 28, a+len(pacote))
    return bytes(normal)


def comparar(b, saida, referencia):
    a, z, t = limites(b)
    exigir(len(saida) == len(b), 'tamanho alterado')
    exigir(saida[:28] == referencia[:28], 'recursos anteriores alterados')
    exigir(saida[28:32] == b[28:32][::-1], 'fim externo alterado')
    exigir(saida[32:a] == referencia[32:a], 'recursos anteriores alterados')
    exigir(saida[a:a+t[1]] == b''.join(b[p:p+4][::-1] for p in range(a, a+t[1], 4)),
           'tabela original alterada')
    exigir(saida[a+t[1]:a+t[9]] == referencia[a+64:a+64+t[9]-t[1]], 'recursos alterados')
    exigir(saida[a+t[9]:] == b[a+t[9]:], 'cauda alterada')


def conferir_leitor(b, texto):
    a, z, t = limites(b)
    flags = u32(b, a+t[1])
    esperado = [f'indice {i} {t[i] & ~3} bit {int(bool(flags & (1 << (i-1))))}'
                for i in range(1, 12)]
    for variante in range(4):
        esperado.append(f'variante {variante}')
        for k in range(10):
            on = bool(flags & (1 << (2 if k == 3 else k))) and k != 6
            classe = 0
            if k == 1 and variante & 1:
                on, classe = True, 2
            if k == 2 and variante & 2:
                on, classe = True, 4
            if k == 3 and variante & 2:
                on = False
            if on:
                esperado.append(f'gerente {k} classe {classe}')
    exigir(texto.decode().splitlines() == esperado, 'índices/bits/gerentes diferentes')


def main():
    casos = carregar('pacotes')
    m1, m2 = casos['mod1'], casos['mod2']
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ/'gamedata')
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
                    '-o', str(p/'pacotes.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'pacotes.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_FormatoBits.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    def converter(b, bits=False, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        marcas = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        msg = C.create_string_buffer(256)
        params = [b'pzs3us1/02012.bin', buf, len(b), marcas, msg, 256]
        rc = lib.Conv_FormatoBits(b'personagem_efeitos', *params) if bits else lib.Conv_Arquivo(*params)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo: {rc}, {msg.value!r}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            m = marcas.raw
            exigir(rc == 1 and (all((m[i//8] >> (i%8)) & 1 for i in range(len(b))) if bits else all(m)),
                   f'conversão/cobertura: {rc}, {msg.value!r}')
        return buf.raw

    # A avaliação de câmera exige arredondamento float de 32 bits, como
    # nas demais sondas; a precisão intermediária x87 muda a interpolação.
    comandos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-msse2', '-mfpmath=sse'], [])]
    if args.ppc:
        comandos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char',
                                  '-DPORT_BIG_ENDIAN'], ['qemu-ppc']))
    (p/'malloc_sonda.h').write_text('#undef malloc\n')
    for alvo, cc, _ in comandos:
        subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffunction-sections',
                        '-fdata-sections', '-I', str(RAIZ/'include'),
                        '-include', str(RAIZ/'port/include/port_compat.h'), '-include', str(p/'malloc_sonda.h'),
                        '-Wl,--gc-sections',
                        '-o', str(p/alvo), str(RAIZ/'port/x360/headless/teste_pacote_personagem.c'),
                        str(RAIZ/'src/battle/btl_scene.c'), str(RAIZ/'src/battle/eft_q.c')], check=True)
    # O sentinela antigo do arquivo de câmera do mod2 fica dentro da câmera final, sem
    # participar da seleção. Conferir também seleção e avaliação reais.
    for alvo, cc, _ in comandos:
        for sonda, fs in [('indices', ['teste_indices_cameras.c', 'eft_k.c', 'btl_scene.c']),
                           ('camera', ['teste_cameras_dublagens.c', 'btl_demo_cam.c'])]:
            fontes_sonda = [str(RAIZ/'port/x360/headless'/fs[0])]+[str(RAIZ/'src/battle'/f) for f in fs[1:]]
            subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffp-contract=off',
                            '-ffunction-sections', '-fdata-sections', '-I', str(RAIZ/'include'),
                            '-include', str(RAIZ/'port/include/port_compat.h'), '-include', str(p/'malloc_sonda.h'),
                            '-Wl,--gc-sections', '-o', str(p/(sonda+'-'+alvo)), *fontes_sonda], check=True)
    origem, ref = p/'origem', p/'referencia'
    (origem/'pzs3us1').mkdir(parents=True); ref.mkdir()
    total = 0
    for iso, dados, ids in [('usa', args.dados_usa, [1482, 2012]),
                           ('mod1', args.dados_mod1, m1['amostras']),
                           ('mod2', args.dados_mod2, m2['amostras'])]:
        for i in ids:
            nome = f'pzs3us1/{i:05d}.bin'
            b = (dados/nome).read_bytes()
            a, z, t = limites(b)
            (origem/nome).write_bytes(b)
            antes = subprocess.run([str(args.conv_anterior), str(origem), nome], capture_output=True)
            exigir(antes.returncode == (0 if iso == 'usa' else 1), 'resultado anterior diferente')
            (origem/nome).write_bytes(normalizar(b))
            subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(origem), nome],
                           check=True, stdout=subprocess.DEVNULL)
            referencia = (ref/nome).read_bytes()
            saida = converter(b)
            exigir(converter(b, bits=True) == saida, 'mapas diferentes')
            comparar(b, saida, referencia)
            cru, conv = p/'cru.bin', p/'convertido.bin'
            cru.write_bytes(b[a:z]); conv.write_bytes(saida[a:z])
            x = subprocess.run([str(p/'x86'), str(cru)], check=True, capture_output=True).stdout
            conferir_leitor(b, x)
            for alvo, _, prefixo in comandos:
                arquivo = cru if alvo == 'x86' else conv
                y = subprocess.run([*prefixo, str(p/alvo), str(arquivo)], check=True, capture_output=True).stdout
                conferir_leitor(b, y)
                exigir(x == y, f'{iso}/{i}: leitor diferente')
                (p/f'{iso}-{i}-{alvo}.txt').write_bytes(y)
            if iso == 'mod2' and i == m2['camera']:
                for alvo, _, prefixo in comandos:
                    dados_cam = b if alvo == 'x86' else saida
                    cru.write_bytes(dados_cam[a:z])
                    selecao = subprocess.run([*prefixo, str(p/('indices-'+alvo)), str(cru)],
                                             check=True, capture_output=True).stdout
                    trechos = cameras(b)
                    exigir(len(trechos) == 1, 'câmera final diferente')
                    ini, fim = trechos[0]
                    pacote_cam = a+t[8]
                    esperados = []
                    for j in range(1, 4):
                        de, ate = u32(b, pacote_cam+j*4), u32(b, pacote_cam+(j+1)*4)
                        ofs = pacote_cam+(de & ~3)-a if de != ate else -1
                        esperados.append(f'camera {j} {ofs} {ofs}')
                    exigir(selecao.decode().splitlines() == esperados, 'seleção diferente')
                    exigir(saida[ini:fim] == esperado(b[ini:fim]), 'câmera inteira diferente')
                    cru.write_bytes(dados_cam[ini:fim])
                    leitura = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(cru)],
                                             check=True, capture_output=True).stdout
                    if alvo == 'x86':
                        camera_x86 = leitura
                    exigir(leitura == camera_x86, 'avaliação real diferente')
                    (p/f'mod2-{i}-{alvo}-camera.txt').write_bytes(leitura)
                    # O leitor não consulta a palavra 12. Alterá-la na cópia
                    # não muda os ponteiros devolvidos pelos dois gerenciadores.
                    ruim = bytearray(dados_cam[a:z])
                    struct.pack_into('<I' if alvo == 'x86' else '>I', ruim, 48, 0xffffffff)
                    cru.write_bytes(ruim)
                    outra = subprocess.run([*prefixo, str(p/('indices-'+alvo)), str(cru)],
                                           check=True, capture_output=True).stdout
                    exigir(outra == selecao, 'gerentes consumiram sentinela')
                    # Campo lido alterado precisa ser visto pelo comparador.
                    canal = u32(b, ini+8)
                    chave = u32(b, ini+canal+4)
                    ruim = bytearray(dados_cam[ini:fim]); ruim[chave+8] ^= 1
                    cru.write_bytes(ruim)
                    outra = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(cru)],
                                           check=True, capture_output=True).stdout
                    exigir(outra != leitura, 'avaliação aceitou chave adulterada')
                print(f'mod2/{i}: sentinela conservado, seleção e câmera reais conformes; chave adulterada recusada', flush=True)
            for pos in [a+4, a+t[1], a+t[9]-1]+([z-1] if z>a+t[9] else []):
                ruim = bytearray(saida); ruim[pos] ^= 1
                try:
                    comparar(b, ruim, referencia)
                except ValueError:
                    print(f'comparador recusou byte alterado em {pos}', flush=True)
                else:
                    raise ValueError('comparador aceitou alteração')
            print(f'{iso}/{i}: tabela/cauda independentes, recursos anteriores e gerentes conformes', flush=True)
            total += 1

    b = (args.dados_mod1/f"pzs3us1/{m1['base']:05d}.bin").read_bytes()
    a, z, t = limites(b)
    for pos, valor, motivo in [(a+8, 47, 'fora de ordem'), (a+36, t[8]-4, 'fora de ordem'),
                               (a+40, 4, 'fora de ordem'), (a+44, 4, 'fora de ordem'),
                               (a+t[1]+4, 4, 'fora de ordem'),
                               (a+t[1], u32(b, a+t[1]) | 0x80, 'fora de ordem'),
                               (a+t[1], u32(b, a+t[1]) | 0x100, 'fora de ordem'),
                               (a+t[1], u32(b, a+t[1]) | 0x200, 'fora de ordem')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, motivo=motivo)
    # O leitor real também precisa denunciar índice e bit adulterados.
    for pos in [4, t[1]]:
        alvo, _, prefixo = comandos[-1]
        ruim = bytearray(b[a:z] if alvo == 'x86' else converter(b)[a:z])
        ruim[pos+(0 if alvo == 'x86' else 3)] ^= 4 if pos == 4 else 1
        conv.write_bytes(ruim)
        y = subprocess.run([*prefixo, str(p/alvo), str(conv)], capture_output=True)
        try:
            exigir(y.returncode == 0, 'leitor falhou')
            conferir_leitor(b, y.stdout)
        except ValueError:
            print('leitor real recusou índice/bit adulterado', flush=True)
        else:
            raise ValueError('leitor aceitou alteração')
    # Duas caudas artificiais não nulas: tabela compacta e tabela canônica.
    for b in [(args.dados_mod1/f"pzs3us1/{m1['base']:05d}.bin").read_bytes(),
              (args.dados_usa/'pzs3us1/01482.bin').read_bytes()]:
        a, z, t = limites(b)
        cauda = bytes(range(64))
        ruim = bytearray(b[:z]+cauda+b[z:])
        struct.pack_into('<I', ruim, 28, z+len(cauda))
        nome = 'pzs3us1/02012.bin'
        (origem/nome).write_bytes(normalizar(ruim))
        subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(origem), nome],
                       check=True, stdout=subprocess.DEVNULL)
        saida = converter(ruim)
        comparar(ruim, saida, (ref/nome).read_bytes())
        exigir(converter(ruim, bits=True) == saida, 'mapas com cauda diferentes')
        saida = bytearray(saida); saida[z+20] ^= 1
        try:
            comparar(ruim, saida, (ref/nome).read_bytes())
        except ValueError:
            print('comparador recusou cauda opaca adulterada', flush=True)
        else:
            raise ValueError('comparador aceitou cauda alterada')
    b = (args.dados_mod2/f"pzs3us1/{m2['camera']:05d}.bin").read_bytes()
    a, z, t = limites(b)
    for valor in [t[8]-4, t[9]+4, t[8]+1]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, a+48, valor)
        converter(ruim, motivo='fora de ordem')
    # Uma mudança de diagnóstico não aprova arquivos com outra recusa.
    for dados, ids, motivo in [(args.dados_mod1, m1['recusa'], 'fora de ordem'),
                               (args.dados_mod2, m2['recusa'], 'fora de ordem')]:
        for i in ids:
            converter((dados/f'pzs3us1/{i:05d}.bin').read_bytes(), motivo=motivo)
    b = (args.dados_mod1/f"pzs3us1/{m1['camera_final']:05d}.bin").read_bytes()
    exigir(converter(b) == converter(b, bits=True), 'mapas da câmera final diferentes')
    converter((args.dados_mod1/f"pzs3us1/{m1['inicio_ativo']:05d}.bin").read_bytes(), motivo='início ativo')
    print(f'Pacotes: {total} arquivos, oito recusas antigas, leitores e negativos; tudo certo', flush=True)


if __name__ == '__main__':
    main()
