#!/usr/bin/env python3
"""Confere o conteúdo descomprimido dos menus BT4, inclusive a receita antiga."""
import ctypes
import importlib.util
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from bt4_sonda_formatos import MENUS, converter, sem_cauda


def carregar(nome, caminho):
    spec = importlib.util.spec_from_file_location(nome, caminho)
    modulo = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(modulo)
    return modulo


def main():
    dados, ferramenta = map(Path, sys.argv[1:])
    raiz = Path(__file__).resolve().parents[3]
    bpe = carregar('fingerprint', raiz/'port/tools/make_fingerprint.py').bpe_decode
    formatos = {
        'pzs4us1/00473.bin': ('menu_inativo', 'menu_cartao', 'menu_logos'),
        'pzs4us1/00449.bin': ('menu_titulo', 'bt4_menu_principal'),
        'pzs4us1/00477.bin': ('bt4_menu_mcflow',),
    }
    with tempfile.TemporaryDirectory(prefix='bt4-menu-negativos-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        fontes = sorted(p for p in (raiz/'port/x360/conv').glob('*.c')
                        if p.stem not in {'conv_tool', 'conv_jogo'})
        lib = pasta/'conv.so'
        subprocess.run(['gcc', '-shared', '-fPIC', '-std=c89', '-O2', '-w', '-o',
                        str(lib), *map(str, fontes)], check=True)
        conv = ctypes.CDLL(str(lib)).Conv_Formato
        conv.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p,
                         ctypes.c_ulong, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int]
        conv.restype = ctypes.c_int

        def decodificar(blob, ordem, indice, pacote):
            inicio = struct.unpack_from(ordem+'I', blob, 4*(indice+1))[0] if pacote else 0
            cont = bytearray(blob[inicio:])
            if ordem == '>':
                struct.pack_into('<II', cont, 0, *struct.unpack_from('>II', cont))
            raw = bpe(cont)
            assert raw is not None, 'BPE não fecha'
            return raw

        recusas = 0

        def conferir(original, convertido, rel):
            nonlocal recusas
            pacote = MENUS[rel][1] != 0
            for i, formato in enumerate(formatos[rel]):
                raw = decodificar(original, '<', i, pacote)
                buffer = ctypes.create_string_buffer(raw)
                marcas = ctypes.create_string_buffer(len(raw))
                msg = ctypes.create_string_buffer(400)
                rc = conv(formato.encode(), rel.encode(), buffer, len(raw), marcas, msg, len(msg))
                assert rc == 1, msg.value.decode()
                esperado = buffer.raw[:len(raw)]
                obtido = decodificar(convertido, '>', i, pacote)
                assert obtido == esperado, 'conteúdo ainda cru ou convertido com receita errada: '+formato
                print('CONFORME conteúdo e bytes preservados:', rel, formato, flush=True)
                if formato in {'bt4_menu_principal', 'bt4_menu_mcflow'}:
                    alteracoes = [('contagem de seções', 0, 33 if 'principal' in formato else 2)]
                    if 'principal' in formato:
                        for secao in range(29, 35):
                            off = struct.unpack_from('<I', raw, secao*4)[0]
                            alteracoes.append((f'banco de imagens {secao}', off, 0xffffffff))
                    else:
                        alteracoes.append(('tamanho dos ícones', 8,
                                           struct.unpack_from('<I', raw, 8)[0]+4))
                    for nome, off, valor in alteracoes:
                        ruim = bytearray(raw)
                        struct.pack_into('<I', ruim, off, valor)
                        teste = ctypes.create_string_buffer(bytes(ruim))
                        ctypes.memset(marcas, 0, len(raw))
                        assert conv(formato.encode(), rel.encode(), teste, len(raw), marcas,
                                    msg, len(msg)) == -1, nome
                        recusas += 1
                        print('RECUSOU conteúdo:', nome, rel, flush=True)

        for rel, (formato, n, alias) in MENUS.items():
            raw = (dados/rel).read_bytes()
            converter(raw, formato, ferramenta, pasta/'novo', rel)
            saida = (pasta/'novo'/rel).read_bytes()
            conferir(raw, saida, rel)
            corpo, cauda = sem_cauda(raw, formato)

            # Reproduz exatamente a receita anterior, que só convertia o invólucro.
            entrada = pasta/'antigo'/rel
            entrada.parent.mkdir(parents=True, exist_ok=True)
            entrada.write_bytes(corpo)
            subprocess.run([str(ferramenta.resolve()), '--formato', formato, '--saida',
                            str(pasta/'antigo-mods'), str(pasta/'antigo'), rel], check=True)
            antigo = (pasta/'antigo-mods'/rel).read_bytes()+cauda
            try:
                conferir(raw, antigo, rel)
            except AssertionError as erro:
                assert 'conteúdo ainda cru' in str(erro), erro
                recusas += 1
                print('RECUSOU receita anterior:', rel, flush=True)
            else:
                raise AssertionError('aceitou receita que só converte cabeçalhos')

            alterado = bytearray(raw)
            inicio = struct.unpack_from('<I', raw, 4)[0] if n else 0
            struct.pack_into('<I', alterado, inicio, 1)  # rawSize incompatível com o fluxo
            for nome, blob, caminho, tipo in (
                    ('BPE incompatível', alterado, rel, formato),
                    ('menu desconhecido', raw, 'pzs4us1/00448.bin', formato),
                    ('formato trocado', raw, rel, 'menu_bpe' if n else 'menu_pacote')):
                try:
                    converter(blob, tipo, ferramenta, pasta/'ruim', caminho)
                except ValueError:
                    recusas += 1
                    print('RECUSOU', nome, rel, flush=True)
                else:
                    raise AssertionError('aceitou '+nome)
            # A restauração exige de novo a conversão completa.
            converter(raw, formato, ferramenta, pasta/'novo', rel)
            assert (pasta/'novo'/rel).read_bytes() == saida
        print(f'TUDO CERTO: três menus, seis conteúdos, {recusas} negativos e restauração', flush=True)


if __name__ == '__main__':
    main()
