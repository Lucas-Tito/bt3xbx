#!/usr/bin/env python3
"""Teste das receitas de TESTE do BT4 B14 (cenário aliasado e câmera com chaves truncadas).

Uso: teste_conversao_teste_b14.py DADOS [--imagem] [--iso ISO] [--pasta PASTA] [--manter]

Sem dados do jogo no git: DADOS é a pasta extraída (fora do git). Prova, nesta ordem:
  1. positivo da câmera (pzs4us2/02209): contagem 158 trocada como u32 e só as chaves completas convertidas;
  2. positivo das quatro arenas (01533, 01568, 01632, 01667): a lista aliasada deixa de ser a recusa e, se a
     receita converter por inteiro, os bytes batem com a conversão como dois u16 e com as marcas (pela receita com
     rebase, a referência é o arquivo reparado como o Port_TagStageRepair nativo);
  3. negativos vistos recusando (metades diferentes na lista aliasada; receita de teste em recurso bom dá os bytes da
     base; a base continua recusando os cinco), cada um com o positivo restaurado depois;
  4. controle: cenários 1522..1719 e efeitos 2000..2249 com os mesmos bytes, marcas e mensagens na base e no teste,
     fora os cinco recursos;
  5. (--imagem) imagem_bt4.py --teste sobre a ISO: flags, json, rodapé e as demais entradas iguais ao modo normal.
"""
import argparse
import re
import struct
import sys
import tempfile
import time
from pathlib import Path

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[2]
sys.path.insert(0, str(AQUI))

import bt4_censo_formatos as censo  # noqa: E402

ARENAS = (1533, 1568, 1632, 1667)
EFEITO = 2209
MSG_LISTA = 'lista de partes da célula'


class Falha(AssertionError):
    pass


def exigir(ok, msg):
    if not ok:
        raise Falha(msg)


def tentar(cv, bruto, formato, rel):
    """('ok', bytes, marcas) ou ('erro', mensagem)."""
    try:
        o, m = cv.converter(bruto, formato, rel)
        return ('ok', o, m)
    except ValueError as e:
        return ('erro', str(e))


def conferir_marcas(entrada, saida, marcas, rel):
    """Cada byte da saída é o da entrada trocado conforme a marca (largura 2, 4 ou 8; 1 = igual; cauda igual)."""
    exigir(len(entrada) == len(saida) == len(marcas), rel+': tamanhos')
    i, n = 0, len(entrada)
    while i < n:
        w = marcas[i]
        if w == 1:
            exigir(saida[i] == entrada[i], f'{rel}: byte 0x{i:X} marcado como byte mudou')
            i += 1
        elif w in (2, 4, 8):
            exigir(all(marcas[i+k] == 0x80 for k in range(1, w)), f'{rel}: continuação em 0x{i:X}')
            exigir(saida[i:i+w] == entrada[i:i+w][::-1], f'{rel}: número de {w} bytes em 0x{i:X} mal trocado')
            i += w
        else:
            raise Falha(f'{rel}: marca {w} em 0x{i:X}')


def u32(b, p):
    return struct.unpack_from('<I', b, p)[0]


def positivo_camera(cv, D):
    rel = f'pzs4us2/{EFEITO:05d}.bin'
    bruto = (D/rel).read_bytes()
    base = tentar(cv, bruto, 'bt4_personagem_efeitos', rel)
    exigir(base[0] == 'erro' and 'canal 5 com 158 chaves' in base[1], f'base deveria recusar: {base[:2]}')
    a = int(re.search(r'câmera em 0x([0-9A-F]+)', base[1]).group(1), 16)
    t = tentar(cv, bruto, 'bt4_personagem_efeitos_teste', rel)
    exigir(t[0] == 'ok', f'teste recusou: {t[1]}')
    _, saida, marcas = t
    corpo = len(saida)
    conferir_marcas(bruto, saida, marcas, rel)
    # o verificador visto falhando: um byte da saída trocado, e uma marca estragada
    ruim = bytearray(saida)
    ruim[a+8] ^= 1
    try:
        conferir_marcas(bruto, bytes(ruim), marcas, rel)
    except Falha as e:
        print(f'  [verificador visto falhando] byte trocado: {e}', flush=True)
    else:
        raise Falha('conferir_marcas aceitou byte estragado')
    m2 = bytearray(marcas)
    m2[a+8] = 2
    try:
        conferir_marcas(bruto, saida, bytes(m2), rel)
    except Falha as e:
        print(f'  [verificador visto falhando] marca estragada: {e}', flush=True)
    else:
        raise Falha('conferir_marcas aceitou marca estragada')
    canais, n = u32(bruto, a+8), u32(bruto, a+12)
    ch = a+canais+5*0x10
    chaves, k = u32(bruto, ch+4), u32(bruto, ch+8)
    exigir(k == 158 and n > 5, f'canal 5: k={k} n={n}')
    exigir(struct.unpack_from('>I', saida, ch+8)[0] == 158, 'contagem 158 não foi trocada como u32')
    exigir(marcas[ch+8] == 4, 'contagem sem marca de u32')
    ini = a+chaves
    # o bloco só tem chaves completas até onde as marcas de u32 seguem; o resto até b é byte e cabe menos de uma chave
    j = 0
    while marcas[ini+j*4] == 4 and marcas[ini+j*4+1] == 0x80:
        j += 1
    exigir(j % 8 == 0, 'chave convertida pela metade')
    completas = j//8
    exigir(0 < completas < 158 and marcas[ini+completas*0x20] == 1, f'{completas} chaves; a seguinte não é byte')
    exigir(completas == 114, f'esperadas 114 chaves completas (a especificação dizia 115): {completas}')
    print(f'  [ok] {rel}: contagem 158 como u32, {completas} chaves completas convertidas, a seguinte (incompleta) fica como bytes (câmera em 0x{a:X})', flush=True)
    return rel, bruto, base[1], t


def positivo_arenas(cv, D):
    resultados = {}
    for ind in ARENAS:
        rel = f'pzs4us1/{ind:05d}.bin'
        bruto = (D/rel).read_bytes()
        base = tentar(cv, bruto, 'bt4_cenario', rel)
        exigir(base[0] == 'erro' and MSG_LISTA in base[1], f'{rel}: base deveria recusar a lista: {base[:2]}')
        l = int(re.search(r'em 0x([0-9A-F]+)', base[1]).group(1), 16)
        for f in ('bt4_cenario_rebase',):
            exigir(tentar(cv, bruto, f, rel)[0] == 'erro', f'{rel}: {f} deveria recusar')
        res = [tentar(cv, bruto, f, rel) for f in ('bt4_cenario_teste', 'bt4_cenario_rebase_teste')]
        ok = [r for r in res if r[0] == 'ok']
        if ok:
            _, saida, marcas = ok[0]
            # a receita com rebase antecipa o Port_TagStageRepair (malhas removidas e zonas redirecionadas): a
            # referência de cada palavra é o arquivo reparado, provado igual ao nativo em teste_reparo_nativo_b14.py
            if res[0][0] == 'ok':
                ref = bruto
            else:
                ref = cv.converter(bruto, 'bt4_cenario_reparo_diag', rel)[0]
            conferir_marcas(ref, saida, marcas, rel)
            exigir(marcas[l] == 2 and marcas[l+2] == 2, f'{rel}: lista aliasada sem marca u16')
            exigir(saida[l:l+4] == bruto[l:l+2][::-1]+bruto[l+2:l+4][::-1], f'{rel}: lista aliasada difere de dois u16')
            print(f'  [ok] {rel}: converteu; lista 0x{l:X} igual a dois u16', flush=True)
        else:
            exigir(all(MSG_LISTA not in r[1] for r in res), f'{rel}: o teste ainda recusa na lista: {res[0][1]}')
            print(f'  [BLOQUEADO] {rel}: passou da lista 0x{l:X}, mas a receita de teste ainda recusa: '
                  f'{res[0][1]}', flush=True)
        resultados[rel] = (l, bruto, base[1], res)
    return resultados


def negativos(cv, D, arenas, efeito):
    # 1. metades diferentes na lista aliasada de 01533: a receita de teste volta ao erro de hoje
    rel = f'pzs4us1/{ARENAS[0]:05d}.bin'
    l, bruto, _, res_bom = arenas[rel]
    ruim = bytearray(bruto)
    ruim[l+2] ^= 2
    for f in ('bt4_cenario_teste', 'bt4_cenario_rebase_teste', 'bt4_cenario'):
        r = tentar(cv, bytes(ruim), f, rel)
        if f == 'bt4_cenario_rebase_teste':
            exigir(r[0] == 'erro', 'rebase_teste aceitou lista com metades diferentes')
        else:
            exigir(r[0] == 'erro' and MSG_LISTA in r[1], f'{f} deveria recusar na lista: {r[:2]}')
        print(f'  [negativo ok] {f} com metades diferentes em 0x{l+2:X}: {r[1]}', flush=True)
    # restaurado: o positivo volta como era
    r = [tentar(cv, bruto, f, rel) for f in ('bt4_cenario_teste', 'bt4_cenario_rebase_teste')]
    exigir(r == res_bom, 'positivo restaurado difere')
    print('  [ok] positivo da 01533 restaurado igual ao de antes', flush=True)
    # 2. receita de teste em recurso bom: iguais à base
    for rel2, fb, ft in ((f'pzs4us1/01522.bin', 'bt4_cenario', 'bt4_cenario_teste'),
                         (f'pzs4us2/02000.bin', 'bt4_personagem_efeitos', 'bt4_personagem_efeitos_teste')):
        b = (D/rel2).read_bytes()
        rb, rt = tentar(cv, b, fb, rel2), tentar(cv, b, ft, rel2)
        exigir(rb[0] == 'ok' and rb == rt, f'{rel2}: teste difere da base')
        print(f'  [ok] {rel2}: receita de teste = receita base ({len(rb[1])} bytes e marcas iguais)', flush=True)
    # 3. a base continua recusando os cinco
    for ind in ARENAS:
        rel2 = f'pzs4us1/{ind:05d}.bin'
        exigir(tentar(cv, (D/rel2).read_bytes(), 'bt4_cenario', rel2)[0] == 'erro', rel2+': base aceitou')
    rel2, bruto2 = efeito[0], efeito[1]
    exigir(tentar(cv, bruto2, 'bt4_personagem_efeitos', rel2)[0] == 'erro', rel2+': base aceitou')
    print('  [ok] a base continua recusando os cinco', flush=True)
    # 4. a câmera: sem chaves truncadas, o modo teste não muda nada; com chave 0x20 a menos recusa igual
    #    (modo teste só vale com a+chaves <= b < a+chaves+k*0x20)
    estrago = bytearray(bruto2)
    a = int(re.search(r'câmera em 0x([0-9A-F]+)', efeito[2]).group(1), 16)
    ch = a+u32(bruto2, a+8)+5*0x10
    struct.pack_into('<I', estrago, ch+4, 0xFFFFFF00)  # chaves além do bloco: nem o modo teste aceita
    r = tentar(cv, bytes(estrago), 'bt4_personagem_efeitos_teste', rel2)
    exigir(r[0] == 'erro', 'camera com ofset de chaves fora do bloco aceita no modo teste')
    print(f'  [negativo ok] câmera com chaves além do bloco, modo teste: {r[1]}', flush=True)
    r = tentar(cv, bruto2, 'bt4_personagem_efeitos_teste', rel2)
    exigir(r == efeito[3], 'câmera positiva restaurada difere')
    print('  [ok] positivo da 02209 restaurado igual ao de antes', flush=True)


def controle(cv, D):
    """Receita a receita: onde a base converte, o teste dá os mesmos bytes e marcas. Onde a base recusa, o teste
    pode divergir (só a mensagem, ou converter); depois, no nível de decidir_entrada, o resultado efetivo só muda
    nos cinco recursos."""
    ler = censo._lerdir(D)
    fim = censo.fim_dos_modelos(censo.trajes_da_tabela(ler('pzs4us1/00003.bin')))
    exce = {f'pzs4us1/{i:05d}.bin' for i in ARENAS} | {f'pzs4us2/{EFEITO:05d}.bin'}
    base_ok = base_erro_igual = base_erro_outra = teste_converte = 0
    pares = [(f'pzs4us1/{i:05d}.bin', ('bt4_cenario', 'bt4_cenario_teste'), ('bt4_cenario_rebase', 'bt4_cenario_rebase_teste'))
             for i in range(1522, 1720)]
    pares += [(f'pzs4us2/{i:05d}.bin', ('bt4_personagem_efeitos', 'bt4_personagem_efeitos_teste'))
              for i in range(2000, 2250)]
    outras = []
    for rel, *fs in pares:
        bruto = (D/rel).read_bytes()
        for fb, ft in fs:
            rb, rt = tentar(cv, bruto, fb, rel), tentar(cv, bruto, ft, rel)
            if rb[0] == 'ok':
                exigir(rb == rt, f'{rel} {ft}: a base converte e o teste difere')
                base_ok += 1
            elif rb == rt:
                base_erro_igual += 1
            elif rt[0] == 'ok':
                teste_converte += 1
                exigir(rel in exce, f'{rel} {ft}: teste converte fora dos cinco')
            else:
                base_erro_outra += 1
                outras.append((rel, ft))
    print(f'  [ok] receita a receita ({len(pares)} recursos): base converte = {base_ok} (teste identico em bytes e marcas); '
          f'base recusa igual no teste = {base_erro_igual}; base recusa e o teste converte = {teste_converte}; '
          f'base recusa e o teste recusa com outra mensagem = {base_erro_outra}', flush=True)
    mudou = []
    for rel, *_ in pares:
        v, i = int(rel[6]), int(rel[8:13])
        r0 = censo.decidir_entrada(ler, v, i, fim, cv)
        r1 = censo.decidir_entrada(ler, v, i, fim, cv, teste=True)
        if r0 != r1:
            mudou.append((rel, r1[1]))
            exigir(rel in exce, f'{rel}: decidir_entrada muda com teste=True')
        if rel not in exce:
            exigir(r1[1] != 'teste', f'{rel}: estado teste fora dos cinco')
    print(f'  [ok] decidir_entrada sem e com teste nos {len(pares)} recursos: só mudam {mudou}', flush=True)
    esperado = sorted([(f'pzs4us1/{i:05d}.bin', 'teste') for i in ARENAS] + [(f'pzs4us2/{EFEITO:05d}.bin', 'teste')])
    exigir(sorted(mudou) == esperado, f'esperava mudar só os cinco: {mudou}')


def imagem(D, iso, pasta, manter):
    import imagem_bt4 as im
    import teste_imagem_bt4 as ti
    t0 = time.time()
    base = pasta/'bt4-x360'
    origem = im.Origem(iso)
    try:
        # sem --diagnostico: recusa se sobrar pendente, e não deixa arquivo
        sem_diag = None
        try:
            im.construir_imagem(origem, pasta/'sem-diag'/'bt4-x360', log=lambda m: None, teste=True)
        except im.Pendencias as e:
            sem_diag = sorted(rel for rel, *_ in e.pendentes)
        print(f'  sem --diagnostico: {"zero pendentes" if sem_diag is None else "recusou com pendentes " + str(sem_diag)}', flush=True)
        r = im.construir_imagem(origem, base, diagnostico=sem_diag is not None, log=lambda m: print('   ', m, flush=True), teste=True)
        p = ti.Partes(str(base)+'.idx')
        try:
            rodape = p.ler(p.total-2048, 2048)
            flags = struct.unpack_from('<I', rodape, 20)[0]
            exigir(flags == (2 | (1 if sem_diag else 0)), f'flags {flags}')
            conv, cru, vazio, pend = struct.unpack_from('<IIII', rodape, 44)
            import json
            pos_json = struct.unpack_from('<Q', rodape, 96)[0]
            tam_json = struct.unpack_from('<I', rodape, 104)[0]
            j = json.loads(p.ler(pos_json, tam_json))
            img = j['image']
            exigir(img['test'] is True, 'json sem test')
            testes = img['test_entries']
            print(f'  flags={flags}; test_entries={testes}; rodape convertido={conv} cru={cru} vazio={vazio} pend={pend}', flush=True)
            dbz4 = im.Iso9660(origem).ler_arquivo('/BIN/DBZ4.BIN')
            vol = im.Volumes(im.Iso9660(origem), dbz4)
            ler = censo._lerdir(D)
            trajes = censo.identificar(D)
            fim = censo.fim_dos_modelos(trajes)
            import tempfile as _t
            with _t.TemporaryDirectory(prefix='.conv-', dir=pasta) as tmp:
                lib = Path(tmp)/'conv.so'
                censo.construir(lib)
                cv = censo.Conversor(lib)
                iguais = 0
                for v, n in enumerate(censo.CONTAGENS):
                    for i in range(n):
                        rel = f'pzs4us{v}/{i:05d}.bin'
                        pos, tam = vol.desloc[v][i]
                        if rel in testes:
                            f, est, mot, dados = censo.decidir_entrada(ler, v, i, fim, cv, teste=True)
                            exigir(est == 'teste', f'{rel}: estado {est}')
                            esperado = dados
                        else:
                            f, est, mot, dados = censo.decidir_entrada(ler, v, i, fim, cv)
                            esperado = dados if est == 'convertido' else ler(rel)
                            iguais += 1
                        exigir(p.ler(pos, tam) == esperado, f'{rel}: bytes da imagem diferem')
            exigir(iguais == sum(censo.CONTAGENS)-len(testes), 'contagem de iguais')
            print(f'  [ok] {iguais} entradas fora das de teste iguais às de decidir_entrada sem teste; '
                  f'{len(testes)} de teste iguais a decidir_entrada(teste=True)', flush=True)
            print(f'  imagem lógica {r["total"]} bytes, partes {r["partes"]}; {time.time()-t0:.0f} s', flush=True)
        finally:
            p.fechar()
    finally:
        origem.fechar()
        if not manter:
            for f in pasta.glob('bt4-x360.*'):
                f.unlink()
    return sem_diag


def main():
    pa = argparse.ArgumentParser(description=__doc__)
    pa.add_argument('dados', type=Path)
    pa.add_argument('--imagem', action='store_true')
    pa.add_argument('--iso', type=Path, default=Path('/srv/bt3/dados/iso/bt4-b14rev2-eng.iso'))
    pa.add_argument('--pasta', type=Path, default=RAIZ/'port/build/bt4-etapas34/imagem-teste5')
    pa.add_argument('--manter', action='store_true')
    a = pa.parse_args()
    t0 = time.time()
    with tempfile.TemporaryDirectory(prefix='bt4-teste5-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        censo.construir(lib)
        cv = censo.Conversor(lib)
        print('== 1. câmera 02209', flush=True)
        efeito = positivo_camera(cv, a.dados)
        print('== 2. arenas', flush=True)
        arenas = positivo_arenas(cv, a.dados)
        print('== 3. negativos', flush=True)
        negativos(cv, a.dados, arenas, efeito)
        print('== 4. controle', flush=True)
        controle(cv, a.dados)
    if a.imagem:
        print('== 5. imagem', flush=True)
        a.pasta.mkdir(parents=True, exist_ok=True)
        imagem(a.dados, a.iso, a.pasta, a.manter)
    print(f'== tudo certo ({time.time()-t0:.0f} s)', flush=True)


if __name__ == '__main__':
    main()
