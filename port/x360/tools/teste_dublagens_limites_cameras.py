#!/usr/bin/env python3
"""Limites antigos das câmeras finais, sem modificar índices nem completar bytes.

Só as câmeras e seus limites têm interpretação nova. Os recursos anteriores
usam a receita preservada sobre cópia privada sem câmeras. Com --ppc, rodar
pela vez. Não executa técnicas numa luta nem aprova a ISO inteira.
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


def cabe(b):
    try:
        esperado(b)
        return True
    except ValueError:
        return False


def limites(b):
    a, antigo = u32(b, 24), u32(b, 28)
    t = [u32(b, a+j*4) for j in range(12)]
    exigir(t[0] == 11 and t[1] in (48, 64) and t[8]+64 <= len(b)-a, 'pacote diferente')
    exigir(t[1:10] == sorted(t[1:10]), 'recursos anteriores fora de ordem')
    exigir(not u32(b, a+t[1]) & 0x380 and u32(b, a+t[1]+4) == 0, 'recursos finais ativos')
    exigir((t[1] == 48 and t[10:] == [0, 0]) or
           (t[1] == 64 and t[10:] == [t[9], t[9]] and
            t[8] <= u32(b, a+48) <= t[9] and not u32(b, a+48) % 4), 'índices finais diferentes')
    x = a+t[8]
    exigir(u32(b, x) == 4 and u32(b, x+4) == 64, 'tabela de câmeras diferente')
    indices = [u32(b, x+j*4) for j in range(1, 6)]
    ativos = [(j+1, x+(indices[j] & ~3)) for j in range(3) if indices[j] != indices[j+1]]
    inicios = [ini for _, ini in ativos]
    exigir(inicios == sorted(set(inicios)) and all(x+64 <= ini < len(b) for ini in inicios),
           'início ativo fora da origem')
    trechos = []
    for k, (j, ini) in enumerate(ativos):
        fim = inicios[k+1] if k+1 < len(inicios) else len(b)
        # Conservar o limite anterior quando seus campos já cabem. Isso
        # mantém a receita das chaves curtas antigas, inclusive o arquivo de controle do mod2.
        anterior = x+indices[j]
        if ini < anterior <= fim and cabe(b[ini:anterior]):
            fim = anterior
        exigir(cabe(b[ini:fim]), 'campos fora da origem')
        trechos.append((j, ini, fim))
    return a, antigo, t, x, trechos


def normalizar(b):
    a, _, t, x, _ = limites(b)
    r = bytearray(b)
    struct.pack_into('<I', r, 28, len(b))
    struct.pack_into('<I', r, a+36, t[8]+64)
    if t[1] == 64:
        struct.pack_into('<3I', r, a+40, *([t[8]+64]*3))
    struct.pack_into('<5I', r, x+4, *([64]*5))
    r[x+64:] = bytes(len(b)-x-64)
    return r


def referencia(b, antiga):
    a, _, t, x, trechos = limites(b)
    r = bytearray(antiga)
    for pos in [28, a+36]+([a+40, a+44, a+48] if t[1] == 64 else []):
        r[pos:pos+4] = b[pos:pos+4][::-1]
    r[x:x+64] = b''.join(b[p:p+4][::-1] for p in range(x, x+64, 4))
    r[x+64:] = b[x+64:]
    for _, ini, fim in trechos:
        r[ini:fim] = esperado(b[ini:fim])
    return bytes(r)


def main():
    casos = carregar('limites_cameras')
    m1, m2 = casos['mod1'], casos['mod2']
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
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
                    '-o', str(p/'cameras.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'cameras.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_FormatoBits.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    def converter(b, bits=False, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        mapa = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        msg = C.create_string_buffer(256)
        params = [f"pzs3us1/{m2['nome_conv']:05d}.bin".encode(), buf, len(b), mapa, msg, 256]
        rc = lib.Conv_FormatoBits(b'personagem_efeitos', *params) if bits else lib.Conv_Arquivo(*params)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'recusa: {rc}, {msg.value!r}')
            print('cópia recusada por '+motivo, flush=True)
        else:
            exigir(rc == 1 and (all((mapa.raw[i//8] >> (i%8)) & 1 for i in range(len(b)))
                                if bits else all(mapa.raw)), f'conversão/cobertura: {rc}, {msg.value!r}')
        return buf.raw

    comandos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-msse2', '-mfpmath=sse'], [])]
    if args.ppc:
        comandos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char',
                                  '-DPORT_BIG_ENDIAN'], ['qemu-ppc']))
    (p/'malloc_sonda.h').write_text('#undef malloc\n')
    for alvo, cc, _ in comandos:
        for sonda, fs in [('indices', ['teste_indices_cameras.c', 'eft_k.c', 'btl_scene.c']),
                           ('camera', ['teste_cameras_dublagens.c', 'btl_demo_cam.c'])]:
            arquivos = [str(RAIZ/'port/x360/headless'/fs[0])]+[str(RAIZ/'src/battle'/f) for f in fs[1:]]
            subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffp-contract=off',
                            '-ffunction-sections', '-fdata-sections', '-I', str(RAIZ/'include'),
                            '-include', str(RAIZ/'port/include/port_compat.h'), '-include', str(p/'malloc_sonda.h'),
                            '-Wl,--gc-sections', '-o', str(p/(sonda+'-'+alvo)), *arquivos], check=True)
    (p/'origem/pzs3us1').mkdir(parents=True); (p/'referencia').mkdir()
    total, cams = 0, 0
    for iso, dados, ids in [('usa', RAIZ/'gamedata', [1482]),
                           ('mod2-controle', args.dados_mod2, m2['controle']),
                           ('mod1', args.dados_mod1, m1['amostras']),
                           ('mod2', args.dados_mod2, m2['amostras'])]:
        for id in ids:
            nome = f'pzs3us1/{id:05d}.bin'; b = (dados/nome).read_bytes()
            a, antigo, t, x, trechos = limites(b)
            (p/'origem'/nome).write_bytes(b)
            anterior = subprocess.run([str(args.conv_anterior), str(p/'origem'), nome], capture_output=True)
            exigir(anterior.returncode == (0 if iso in ('usa', 'mod2-controle') else 1), 'resultado anterior diferente')
            (p/f'{iso}-{id}-antes.log').write_bytes(anterior.stdout+anterior.stderr)
            (p/'origem'/nome).write_bytes(normalizar(b))
            subprocess.run([str(args.conv_anterior), '--saida', str(p/'referencia'), str(p/'origem'), nome],
                           check=True, stdout=subprocess.DEVNULL)
            ref = referencia(b, (p/'referencia'/nome).read_bytes())
            saida = converter(b)
            exigir(saida == ref and converter(b, bits=True) == saida, 'arquivo inteiro/mapas diferentes')
            for pos in [28, a+36, x+8, len(b)-1]:
                ruim = bytearray(saida); ruim[pos] ^= 1
                exigir(ruim != ref, 'comparador integral aceitou byte adulterado')
            indices = {j: ini-a for j, ini, _ in trechos}
            selecao = '\n'.join(f'camera {j} {indices.get(j, -1)} {indices.get(j, -1)}' for j in range(1, 4))+'\n'
            for alvo, _, prefixo in comandos:
                entrada = p/'entrada.bin'; entrada.write_bytes((b if alvo == 'x86' else saida)[a:])
                r = subprocess.run([*prefixo, str(p/('indices-'+alvo)), str(entrada)], check=True, capture_output=True)
                exigir(r.stdout.decode() == selecao, 'seleção real diferente')
                (p/f'{iso}-{id}-{alvo}-indices.txt').write_bytes(r.stdout)
            for j, ini, fim in trechos:
                nativo = None
                # Até três bytes finais sem campos não participam da sonda
                # alinhada. A comparação integral continua cobrindo esses bytes.
                limite = fim//4*4
                exigir(cabe(b[ini:limite]), 'campo nos bytes finais não alinhados')
                for alvo, _, prefixo in comandos:
                    entrada = p/'entrada.bin'; camera = (b if alvo == 'x86' else saida)[ini:limite]
                    entrada.write_bytes(camera)
                    r = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(entrada)], check=True, capture_output=True)
                    if nativo is None: nativo = r.stdout
                    exigir(r.stdout == nativo, 'avaliação real diferente')
                    (p/f'{iso}-{id}-{j}-{alvo}-camera.txt').write_bytes(r.stdout)
                    canais = u32(b, ini+8)
                    ch = next(c for c in range(canais, canais+u32(b, ini+12)*16, 16) if u32(b, ini+c+8))
                    key = u32(b, ini+ch+4)
                    ruim = bytearray(camera); ruim[key+8+(0 if alvo == 'x86' else 3)] ^= 1
                    entrada.write_bytes(ruim)
                    r = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(entrada)], check=True, capture_output=True)
                    exigir(r.stdout != nativo, 'avaliação aceitou chave adulterada')
                cams += 1
            total += 1
            print(f'{iso}/{id}: arquivo inteiro, mapas, seleção e {len(trechos)} câmeras reais conformes', flush=True)
    # Negativos: início ativo fora da origem e última palavra lida ausente.
    b = (args.dados_mod2/f"pzs3us1/{m2['negativo']:05d}.bin").read_bytes()
    a, _, t, x, trechos = limites(b)
    ruim = bytearray(b); struct.pack_into('<I', ruim, x+8, len(b)-x+4)
    converter(ruim, motivo='início ativo')
    ini, fim = trechos[0][1:]; camera = b[ini:fim]
    canais = u32(camera, 8)
    chave = max(u32(camera, c+4)+(u32(camera, c+8)-1)*32
                for c in range(canais, canais+u32(camera, 12)*16, 16) if u32(camera, c+8))
    # Manter todos os limites originais força o conversor a conferir os
    # campos físicos, sem depender do motivo de recusa antigo.
    converter(b[:ini+chave+8], motivo='chaves')
    for alvo, _, prefixo in comandos:
        entrada = p/'entrada.bin'
        entrada.write_bytes((camera if alvo == 'x86' else esperado(camera))[:chave+8])
        r = subprocess.run([*prefixo, str(p/('camera-'+alvo)), str(entrada)], capture_output=True)
        exigir(r.returncode in (-11, 139), 'guarda não acusou valor ausente')
        print(alvo+': guarda acusou valor ausente na avaliação real', flush=True)
    converter((args.dados_mod1/f"pzs3us1/{m1['inicio_ativo']:05d}.bin").read_bytes(), motivo='início ativo')
    converter((args.dados_mod2/f"pzs3us1/{m2['inicio_ativo']:05d}.bin").read_bytes(), motivo='início ativo')
    print(f'Limites de câmeras: {total} arquivos, {cams} câmeras, nove recusas antigas; tudo certo', flush=True)


if __name__ == '__main__':
    main()
