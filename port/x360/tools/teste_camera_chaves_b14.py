#!/usr/bin/env python3
"""Confere que toda chave de camera que o jogo pode ler sai trocada (pendencia 33, a queda da tecnica 4 do Broly SSJ3).

Uso: teste_camera_chaves_b14.py DADOS

DADOS e a pasta extraida do BT4 (fora do git). O verificador NAO usa as marcas do conversor (o conferir_marcas dos
outros testes dava "ok" com a camera meio trocada, porque as marcas descreviam o mesmo erro): olha a assinatura CMAn
nos bytes originais, le os canais e, para cada chave alcancavel (as de tempo crescente, de 0 ate o primeiro tempo que
nao cresce; o laco de DemoCam_EvalAnim para na ultima chave real, que tem o tempo final), exige que as oito palavras
da chave na saida sejam as da entrada com os bytes invertidos.

Prova, nesta ordem:
  1. o conversor com a correcao: nenhuma chave alcancavel fica sem trocar em nenhuma entrada do disco que tenha camera
     (0..3), e as 02149 e 02209 estao entre as que tem camera de arrays sobrepostos;
  2. o MUTANTE (camera_chaves pulando o array quando a primeira palavra ja estava marcada, o comportamento de antes):
     o mesmo verificador acha chaves sem trocar na 02149 e na 02209, e so nelas (o verificador visto falhando);
  3. o verificador sobre uma saida estragada de proposito (um byte de uma chave do canal 2 destrocado) falha.
"""
import argparse
import struct
import sys
import tempfile
import time
from pathlib import Path

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[2]
sys.path.insert(0, str(AQUI))

import bt4_censo_formatos as censo  # noqa: E402

ESPERADAS_NO_MUTANTE = {'pzs4us2/02149.bin', 'pzs4us2/02209.bin'}
GUARDA = '    for (w = 0; w < palavras && !c->erro; w++) {\n        conv_u8 m = Conv_Marca'
MUTANTE = ('    if (Conv_Marca(c, ini) != CONV_LIVRE) {\n        return;\n    }\n' + GUARDA)


class Falha(AssertionError):
    pass


def u32(b, p):
    return struct.unpack_from('<I', b, p)[0]


def f32(b, p):
    return struct.unpack_from('<f', b, p)[0]


def cameras(bruto):
    """Os deslocamentos de DemoCamAnim ('CMAn') com cabecalho plausivel."""
    achados, p = [], bruto.find(b'CMAn')
    while p >= 0:
        if p % 4 == 0 and p + 0x30 <= len(bruto):
            canais, n = u32(bruto, p + 8), u32(bruto, p + 12)
            if u32(bruto, p + 4) == 6 and 0x20 <= canais < 0x1000 and 0 < n <= 64 and p + canais + n * 16 <= len(bruto):
                achados.append(p)
        p = bruto.find(b'CMAn', p + 1)
    return achados


def chaves_alcancaveis(bruto, a):
    """[(canal, indice, deslocamento)] das chaves que o laco de DemoCam_EvalAnim pode ler."""
    saida = []
    canais, n = u32(bruto, a + 8), u32(bruto, a + 12)
    for i in range(n):
        ch = a + canais + i * 16
        ini, k = a + u32(bruto, ch + 4), u32(bruto, ch + 8)
        if k > 4096 or ini + 0x20 > len(bruto):
            continue
        ant = None
        for j in range(k):
            p = ini + j * 0x20
            if p + 0x20 > len(bruto):
                break
            t = f32(bruto, p + 4)
            if ant is not None and not t > ant:
                break
            ant = t
            saida.append((i, j, p))
    return saida


def convertida(bruto, saida, a):
    """A camera foi tratada pelo conversor: o deslocamento dos canais (a+8) saiu trocado. Uma assinatura CMAn que as
    tabelas do pacote nao referenciam (02059: a terceira, na sobra do bloco da segunda) fica toda como bytes, de
    proposito da receita, e nao conta."""
    w = bruto[a + 8:a + 12]
    return w != w[::-1] and saida[a + 8:a + 12] == w[::-1]


def conferir(bruto, saida, rel):
    """Devolve a lista de (camera, canal, chave) alcancaveis com alguma palavra sem trocar."""
    ruins = []
    for a in cameras(bruto):
        if not convertida(bruto, saida, a):
            continue
        for canal, j, p in chaves_alcancaveis(bruto, a):
            for w in range(8):
                q = p + w * 4
                if saida[q:q + 4] != bruto[q:q + 4][::-1]:
                    ruins.append((a, canal, j))
                    break
    return ruins


def candidatas(D):
    ler = censo._lerdir(D)
    achadas = []
    for volume, n in enumerate(censo.CONTAGENS):
        for indice in range(n):
            rel = f'pzs4us{volume}/{indice:05d}.bin'
            bruto = ler(rel)
            if b'CMAn' in bruto and cameras(bruto):
                achadas.append((volume, indice, rel))
    return ler, achadas


def rodar(D, ler, achadas, cv):
    fim = censo.fim_dos_modelos(censo.identificar(D))
    ruins, convertidas, chaves, soltas = {}, 0, 0, 0
    for volume, indice, rel in achadas:
        formato, estado, motivo, saida = censo.decidir_entrada(ler, volume, indice, fim, cv, teste=True)
        if saida is None:
            continue
        bruto = ler(rel)
        convertidas += 1
        chaves += sum(len(chaves_alcancaveis(bruto, a)) for a in cameras(bruto) if convertida(bruto, saida, a))
        soltas += sum(1 for a in cameras(bruto) if not convertida(bruto, saida, a))
        r = conferir(bruto, saida, rel)
        if r:
            ruins[rel] = r
    print(f'  assinaturas CMAn que a receita nao trata como camera (nao referenciadas): {soltas}', flush=True)
    return ruins, convertidas, chaves


def main():
    pa = argparse.ArgumentParser(description=__doc__)
    pa.add_argument('dados', type=Path)
    a = pa.parse_args()
    t0 = time.time()
    fonte = (RAIZ / 'port/x360/conv/personagem.c').read_text(encoding='utf-8')
    exigir_guarda = GUARDA in fonte
    if not exigir_guarda:
        raise Falha('camera_chaves nao tem a forma esperada: o mutante nao pode ser montado')
    ler, achadas = candidatas(a.dados)
    print(f'entradas com assinatura de camera: {len(achadas)}', flush=True)
    with tempfile.TemporaryDirectory(prefix='bt4-camchaves-', dir=Path.home()) as tmp:
        tmp = Path(tmp)
        print('== 1. conversor com a correcao', flush=True)
        censo.construir(tmp / 'bom.so')
        bom = censo.Conversor(tmp / 'bom.so')
        ruins, conv, chaves = rodar(a.dados, ler, achadas, bom)
        if ruins:
            raise Falha(f'chaves alcancaveis sem trocar: {ruins}')
        for rel in ESPERADAS_NO_MUTANTE:
            if rel not in {r for _, _, r in achadas}:
                raise Falha(f'{rel} sem camera detectada: a assinatura nao pegou')
        print(f'  [ok] {conv} entradas convertidas com camera, {chaves} chaves alcancaveis, todas trocadas', flush=True)

        print('== 2. mutante (o comportamento de antes)', flush=True)
        copia = tmp / 'conv'
        copia.mkdir()
        for f in (RAIZ / 'port/x360/conv').iterdir():
            if f.is_file():
                (copia / f.name).write_bytes(f.read_bytes())
        (copia / 'personagem.c').write_text(fonte.replace(GUARDA, MUTANTE, 1), encoding='utf-8')
        import subprocess
        fontes = sorted(p for p in copia.glob('*.c') if p.stem not in {'conv_jogo', 'conv_tool'})
        subprocess.run(['gcc', '-shared', '-fPIC', '-std=c89', '-O2', '-w', '-o', str(tmp / 'mut.so'), *map(str, fontes)],
                       check=True)
        mut = censo.Conversor(tmp / 'mut.so')
        ruins_m, _, _ = rodar(a.dados, ler, achadas, mut)
        if set(ruins_m) != ESPERADAS_NO_MUTANTE:
            raise Falha(f'o mutante devia falhar so em {sorted(ESPERADAS_NO_MUTANTE)}: {sorted(ruins_m)}')
        for rel, r in sorted(ruins_m.items()):
            print(f'  [mutante visto falhando] {rel}: {len(r)} chaves sem trocar, canais {sorted({c for _, c, _ in r})}',
                  flush=True)

        print('== 3. saida estragada de proposito', flush=True)
        rel = 'pzs4us2/02209.bin'
        fim = censo.fim_dos_modelos(censo.identificar(a.dados))
        _, _, _, saida = censo.decidir_entrada(ler, 2, 2209, fim, bom, teste=True)
        bruto = ler(rel)
        cam = cameras(bruto)[0]
        _, _, p = [x for x in chaves_alcancaveis(bruto, cam) if x[0] == 2][5]
        ruim = bytearray(saida)
        ruim[p + 4:p + 8] = bruto[p + 4:p + 8]  # o tempo da chave fica little-endian
        if not conferir(bruto, bytes(ruim), rel):
            raise Falha('o verificador aceitou uma chave destrocada')
        print('  [verificador visto falhando] chave 5 do canal 2 destrocada', flush=True)
    print(f'== tudo certo ({time.time() - t0:.0f} s)', flush=True)


if __name__ == '__main__':
    main()
