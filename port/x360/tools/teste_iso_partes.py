#!/usr/bin/env python3
"""Exercita o transporte FATX do iso360.c em imagens inventadas, sem dados do jogo."""
import argparse
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

from dividir_imagem import dividir, indice, MAX_PARTE
from teste_iso_avisos import imagem, TAMANHO, SETOR, RAIZ


def compilar(saida, cc, fonte=None):
    exe = saida / 'teste'
    # Inclui o leitor real para conferir também a travessia das fronteiras
    # pelas duas vias, sem expor acesso físico na API pública do título.
    src = saida / 'prova.c'
    src.write_text('''#define main prova_boot
#include "teste_iso/teste_iso.c"
#undef main
#include "''' + str(fonte or RAIZ / 'port/x360/src/iso360.c') + '''"
int main(int argc, char **argv) {
    unsigned char b[9];
    __int64 pos;
    unsigned i;
    if (argc != 3) return 2;
    if (strcmp(argv[1], "transporte") == 0) {
        if (partes_abrir(argv[2]) || !partes_leitora(argv[2])) return 5;
    } else {
        if (prova_boot(argc, argv)) return 1;
        if (atoi(argv[1]) != ISO_OK) return 0;
    }
    if (!sNPartes) return 2;
    for (i = 0; i < 2; i++) {
        pos = (__int64)sParteTam - 4;
        if (!partes_ler(i, pos, b, 9) || memcmp(b, "FRONTEIRA", 9)) return 3;
        if (partes_ler(i, -1, b, 1) || partes_ler(i, sIsoTam - 4, b, 9)) return 4;
    }
    puts("partes: fronteiras e limites conformes nas duas vias");
    return 0;
}
''')
    subprocess.run(cc + ['-D_FILE_OFFSET_BITS=64', '-std=gnu89', '-O2', '-Wall', '-Wextra', '-Werror', '-Wdeclaration-after-statement',
                         '-Wno-stringop-truncation', '-I'+str(RAIZ/'port/x360/src/som/teste/xtl'),
                         '-I'+str(RAIZ/'port/x360/src'), '-I'+str(RAIZ/'port/x360/conv'), str(src),
                         *(str(RAIZ/'port/x360/conv'/f) for f in ('iso_conjunto.c', 'iso_partes.c', 'iso_imagem.c', 'catalogo.c', 'iso_sha.c', 'hibrido.c', 'hibrido_ler.c', 'mods.c')),
                        str(RAIZ/'port/x360/src/teste_iso/mods_ausentes.c'), '-lpthread', '-o', str(exe)], check=True)
    return exe


def corrigir_crc(b):
    struct.pack_into('<I', b, 36, 0)
    struct.pack_into('<I', b, 36, zlib.crc32(b))
    return bytes(b)


def preparar(pasta, base='bt3-x360.iso'):
    # A ISO lógica inventada preserva o contrato USA da identificação.
    # Partes esparsas evitam escrever 3 GiB de zeros a cada negativo.
    original = pasta/'fonte.iso'
    imagem(original)
    parte = 1024**3
    partes = []
    for i in range(3):
        p = pasta/f'{base}.{i:03}'
        with p.open('wb') as f:
            f.truncate(min(parte, TAMANHO-i*parte))
        partes.append(p)
    with original.open('rb') as src, partes[0].open('r+b') as dst:
        dst.write(src.read(4*1024*1024))
    for p, off, b in ((partes[0], parte-4, b'FRON'), (partes[1], 0, b'TEIRA')):
        with p.open('r+b') as f:
            f.seek(off)
            f.write(b)
    idx = pasta/f'{base}.idx'
    idx.write_bytes(indice(TAMANHO, parte))
    original.unlink()
    return idx, partes


def rodar(exe, prefixo, idx, pasta, motivo=0, mensagem=None, auto=False, nome_auto='game:\\bt3-x360.iso.idx'):
    env = {k:v for k,v in os.environ.items() if k != 'BT3_ISO'}
    env['TESTE_GAME'] = str(pasta)
    nome = nome_auto if auto else str(idx)
    if not auto:
        env['BT3_ISO'] = str(idx)
    r = subprocess.run(prefixo+[str(exe), str(motivo), nome], env=env, capture_output=True, text=True, timeout=30)
    if r.returncode or (mensagem and mensagem not in r.stdout):
        raise ValueError(f'resultado inesperado: rc={r.returncode}\n{r.stdout}\n{r.stderr}')
    return r.stdout


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--ppc', action='store_true', help='chame dentro de ~/vez.sh')
    a = p.parse_args()
    recusas = mutantes = 0
    with tempfile.TemporaryDirectory(prefix='bt4-partes-', dir=Path.home()) as tmp:
        t = Path(tmp)
        cc = ['powerpc-linux-gnu-gcc', '-static'] if a.ppc else ['gcc']
        prefixo = ['qemu-ppc'] if a.ppc else []
        exe = compilar(t, cc)
        idx, partes = preparar(t)
        bom = idx.read_bytes()
        rodar(exe, prefixo, idx, t)
        rodar(exe, prefixo, idx, t, auto=True)
        print('CONFORME explícita, busca automática, duas vias, fronteira e limites', flush=True)
        # A imagem do BT4 pelo nome próprio (decisão 40): bt4-x360.000 .. .002 e bt4-x360.idx, achada sozinha, com as duas
        # vias, a fronteira e os limites; e a explícita pelo mesmo caminho.
        t4 = t/'bt4'
        t4.mkdir()
        idx4, _ = preparar(t4, 'bt4-x360')
        rodar(exe, prefixo, idx4, t4, auto=True, nome_auto='game:\\bt4-x360.idx')
        rodar(exe, prefixo, idx4, t4)
        print('CONFORME imagem bt4-x360.*: busca automática e explícita, duas vias, fronteira e limites', flush=True)
        # Um formato só, com versão (iso_partes.h): a v2 é a v1 com o SHA256 lógico no fim; a versão decide o tamanho.
        v2 = indice(TAMANHO, 1024**3, bytes(range(32)))
        idx.write_bytes(v2)
        rodar(exe, prefixo, idx, t, mensagem='versão 2')
        print('CONFORME índice v2 (o do conjunto dos conversores) pelo mesmo transporte', flush=True)
        for b, nome in ((corrigir_crc(bytearray(v2[:16]) + b'\1\0\0\0' + v2[20:]), 'v2 com a versão 1'),
                        (corrigir_crc(bytearray(bom[:16]) + b'\2\0\0\0' + bom[20:] + bytes(31)), 'v2 curta')):
            idx.write_bytes(b)
            rodar(exe, prefixo, idx, t, 4, 'versão')
            recusas += 1
            print('RECUSOU', nome, flush=True)
        idx.write_bytes(bom)
        estragos = [('CRC', 28, '<I', 1, False, 'adulterado'),
                    ('versão 2 sem o SHA256', 16, '<I', 2, True, 'versão'),
                    ('versão desconhecida', 16, '<I', 3, True, 'versão'),
                    ('contagem', 20, '<I', 17, True, 'contagem'),
                    ('tamanho lógico excessivo', 28, '<I', 0xffffffff, True, 'excessivo'),
                    ('limite FATX', 32, '<I', 0xffffffff, True, 'limites'),
                    ('parte desalinhada', 32, '<I', 0x3fffffff, True, 'limites'),
                    ('parte de tamanho zero', 40, '<I', 0, True, 'tamanho ou reserva'),
                    ('reserva', 44, '<I', 1, True, 'tamanho ou reserva')]
        for nome, off, fmt, valor, crc, mensagem in estragos:
            b = bytearray(bom)
            struct.pack_into(fmt, b, off, valor)
            idx.write_bytes(corrigir_crc(b) if crc else b)
            rodar(exe, prefixo, idx, t, 4, mensagem)
            recusas += 1
            idx.write_bytes(bom)
            rodar(exe, prefixo, idx, t)
            print('RECUSOU e restaurou', nome, flush=True)
        for b, nome in ((bom[:-1], 'índice truncado'), (bom+b'\0', 'índice com sobra'),
                        (corrigir_crc(bytearray(bom) + bytes(32)), 'v1 com 32 bytes a mais e o CRC refeito')):
            idx.write_bytes(b)
            rodar(exe, prefixo, idx, t, 4, 'índice')
            recusas += 1
        idx.write_bytes(bom)
        for i in range(3):
            salvo = partes[i].with_suffix('.guardada')
            partes[i].rename(salvo)
            rodar(exe, prefixo, idx, t, 4, 'faltando')
            salvo.rename(partes[i])
            recusas += 1
            rodar(exe, prefixo, idx, t)
        ultimo = partes[-1].stat().st_size
        with partes[-1].open('r+b') as f:
            f.truncate(ultimo-1)
        rodar(exe, prefixo, idx, t, 4, 'truncada')
        with partes[-1].open('r+b') as f:
            f.truncate(ultimo)
        recusas += 1
        rodar(exe, prefixo, idx, t)
        # O teste tem de acusar um leitor que ignore o CRC ou uma parte.
        fonte = (RAIZ/'port/x360/src/iso360.c').read_text()
        partes_c = (RAIZ/'port/x360/src/iso_partes.h').read_text()
        for k, (antes, depois, preparar_ruim) in enumerate((
                ('crc != le32(cab + 36)', 'crc != le32(cab + 36) && le32(cab + 16) == 0', 'crc'),
                ('tam.QuadPart != le32(cab + ISO_PARTES_CAB + i * 8)', '0', 'truncada'),
                # o leitor que decide pelo tamanho do .idx, e não pela versão, aceita a v1 com 32 bytes a mais
                ('(versao == 2 ? ISO_PARTES_SHA : 0)', '(bytes > ISO_PARTES_CAB + n * 8 ? ISO_PARTES_SHA : 0)',
                 'tamanho'))):
            m = t/f'mutante{k}'
            m.mkdir()
            (m/'iso_partes.h').write_text(partes_c.replace(antes, depois))
            (m/'iso360.c').write_text(fonte)
            prog = compilar(m, cc, m/'iso360.c')
            if preparar_ruim == 'crc':
                b = bytearray(bom); b[36] ^= 1; idx.write_bytes(b)
            elif preparar_ruim == 'tamanho':
                idx.write_bytes(corrigir_crc(bytearray(bom) + bytes(32)))
            else:
                with partes[-1].open('r+b') as f:f.truncate(ultimo-1)
            try:
                rodar(prog, prefixo, idx, t, 4)
            except ValueError:
                mutantes += 1
                print('RECUSOU leitor mutante', preparar_ruim, flush=True)
            else:
                raise AssertionError('verificador aceitou leitor mutante')
            idx.write_bytes(bom)
            with partes[-1].open('r+b') as f:f.truncate(ultimo)
            rodar(exe, prefixo, idx, t)
        # Imagem lógica acima de 4 GiB e offsets físicos acima de 2 GiB.
        grande = t/'grande'
        grande.mkdir()
        total = MAX_PARTE + 1024*1024
        for i, tamanho in enumerate((MAX_PARTE, 1024*1024)):
            with (grande/f'grande.{i:03}').open('wb') as f:
                f.truncate(tamanho)
                if i == 0:
                    f.seek(tamanho-4); f.write(b'FRON')
                else:
                    f.write(b'TEIRA')
        idx_grande = grande/'grande.idx'
        idx_grande.write_bytes(indice(total, MAX_PARTE))
        rodar(exe, prefixo, idx_grande, grande, 'transporte')
        print('CONFORME imagem lógica acima de 4 GiB e offsets físicos acima de 2 GiB', flush=True)
        # A ferramenta publica bytes exatos e não sobrescreve nem deixa
        # índice visível após recusar a origem ou a base de saída.
        src = t/'entrada'
        dados = bytes(range(256))*23
        src.write_bytes(dados)
        saida = dividir(src, t/'pacote', 2048)
        assert saida.read_bytes() == indice(len(dados), 2048)
        assert b''.join((t/f'pacote.{i:03}').read_bytes() for i in range(3)) == dados
        for nome, parte in [('limite', MAX_PARTE+2048), ('desalinhada', 2049), ('vazia', 0)]:
            try:dividir(src, t/('recusa-'+nome), parte)
            except ValueError:recusas += 1
            else:raise AssertionError('divisor aceitou limite inválido')
            assert not list(t.glob('recusa-'+nome+'.*'))
        try:dividir(src, t/'pacote', 2048)
        except ValueError:recusas += 1
        else:raise AssertionError('divisor sobrescreveu saída')
        assert src.read_bytes() == dados
    print(f'== tudo certo: transporte {"PPC" if a.ppc else "PC"}, {recusas} recusas, '
          f'{mutantes} leitores mutantes, restaurações e divisor exato', flush=True)


if __name__ == '__main__':
    main()
