#!/usr/bin/env python3
"""Sabotagens do manifesto, partes, BPE e geração antes dos consumidores."""
import argparse
import ctypes as C
import hashlib
import resource
from pathlib import Path
import signal
import subprocess
from types import SimpleNamespace
import hibrido_piloto as auditor

from hibrido_piloto import RAIZ, Conjunto, biblioteca, exigir, manifesto, CAB, REG


def bpe(d, fonte=None):
    exe = d/('bpe-mutante' if fonte else 'bpe')
    fontes = [f for f in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=gnu89', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-Iport/x360/conv', str(fonte or RAIZ/'port/x360/src/hibrido_carga.c'),
                    str(RAIZ/'port/x360/headless/teste_hibrido_bpe.c'), *map(str, fontes),
                    '-o', str(exe)], cwd=RAIZ, check=True)
    return exe


def confere_bpe(exe):
    r = subprocess.run([str(exe)], capture_output=True)
    exigir(r.returncode == 0 and b'tudo certo' in r.stdout, 'BPE positivo recusado')
    for caso, msg in [('estado', b'estado'), ('cabecalho', b'cabe\xc3\xa7alho'), ('geracao', b'gera\xc3\xa7\xc3\xa3o')]:
        r = subprocess.run([str(exe), caso], capture_output=True)
        exigir(r.returncode == -signal.SIGABRT and msg in r.stderr,
               f'{caso}: recusa ausente ou posterior ao consumidor: {r.stderr!r}')


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('conjunto', type=Path)
    p.add_argument('--trabalho', type=Path, required=True)
    a = p.parse_args()
    a.trabalho.mkdir(parents=True, exist_ok=True)
    lib = biblioteca(a.trabalho)
    c = Conjunto(a.conjunto)
    try:
        b, rodape, entradas = manifesto(c, lambda nome: (lib.Conv_FormatoDe(nome.encode()) or b'').decode())
        conjunto_original = auditor.Conjunto
        class CopiaAdulterada(conjunto_original):
            def ler(self, pos, n):
                dados = bytearray(super().ler(pos, n))
                alvo = int.from_bytes(rodape[32:40], 'little')+CAB+48
                if pos <= alvo < pos+n:
                    dados[alvo-pos] ^= 1
                return bytes(dados)
        try:
            auditor.Conjunto = CopiaAdulterada
            auditor.conferir(SimpleNamespace(conjunto=a.conjunto, origem=None,
                              trabalho=a.trabalho/'auditoria-sabotada', extrair=None))
        except ValueError as e:
            exigir('hash do manifesto' in str(e), 'auditoria recusou por outro motivo')
            print('auditor inteiro recusou a cópia em memória adulterada', flush=True)
        else:
            raise ValueError('auditor inteiro aceitou manifesto adulterado')
        finally:
            auditor.Conjunto = conjunto_original
        def abrir(dados, r):
            descritor = C.create_string_buffer(64)
            return lib.Hb_Abrir(descritor, bytes(dados), len(dados), bytes(r), c.total)
        exigir(abrir(b, rodape) == 1, 'positivo recusado')
        for nome, pos, valor, assinar in [('hash', CAB+48, 1, False),
                                          ('estado', CAB+20, 9, True),
                                          ('tipo', CAB+24, 65, True),
                                          ('catalogo', 104, 1, True),
                                          ('perfil', 28, 9, True)]:
            copia = bytearray(b)
            copia[pos] ^= valor
            r = bytearray(rodape)
            if assinar:
                r[48:80] = hashlib.sha256(copia).digest()
            exigir(abrir(copia, r) == 0, f'{nome}: manifesto sabotado aceito')
            print(f'{nome}: manifesto recusado antes da carga', flush=True)
        # Um estado numericamente válido também tem de concordar com o catálogo.
        legado = next(i for i, e in enumerate(entradas) if e['estado'] == 1)
        copia = bytearray(b)
        copia[CAB+legado*REG+20] = 2
        r = bytearray(rodape)
        r[48:80] = hashlib.sha256(copia).digest()
        exigir(abrir(copia, r) == 0, 'LEGADO_BE transformado em CRU_LE aceito')
        # Leitor completo sobre as partes reais (conferência curta da abertura: rodapé, tamanho, hash do manifesto,
        # enchimento e inventário; o SHA256 do payload inteiro é só do conversor). O callback troca bytes numa cópia
        # em memória da leitura, sem escrever nos arquivos da instalação.
        leitor_tipo = C.CFUNCTYPE(C.c_int, C.c_void_p, C.c_int, C.c_ulonglong, C.c_void_p, C.c_uint)
        trocas = [{}]
        @leitor_tipo
        def ler(ctx, qual, pos, dst, n):
            try:
                dados = bytearray(c.ler(pos, n))
                for alvo, valor in trocas[0].items():
                    if pos <= alvo < pos+n:
                        dados[alvo-pos] = valor
                C.memmove(dst, bytes(dados), n)
                return 1
            except Exception:
                return 0
        lib.Hb_Carregar.argtypes = [C.c_void_p, leitor_tipo, C.c_ulonglong, C.c_void_p]
        lib.Hb_Carregar.restype = C.c_int
        origem_m = int.from_bytes(rodape[32:40], 'little')
        fim_r = c.total-512
        # Entrada com tamanho trocado no manifesto, com o hash do manifesto refeito: uma OPACO (sem estado decidido
        # pelo tamanho), para que só o inventário possa acusar.
        k_opaco = next(i for i, e in enumerate(entradas) if e['estado'] == 3 and e['tam'] > 64)
        reg = CAB+k_opaco*REG
        copia = bytearray(b)
        copia[reg+16] ^= 4
        r_novo = bytearray(rodape)
        r_novo[48:80] = hashlib.sha256(copia).digest()
        tamanho_trocado = {origem_m+reg+16: copia[reg+16]}
        tamanho_trocado.update({fim_r+48+k: r_novo[48+k] for k in range(32)})
        dado = entradas[500]['pos']
        casos = [('positivo', {}, 1),
                 ('manifesto com um byte trocado', {origem_m+CAB+48: b[CAB+48] ^ 1}, -1),
                 ('rodapé com o tamanho errado', {fim_r+24: rodape[24] ^ 8}, -1),
                 ('entrada com tamanho trocado no manifesto', tamanho_trocado, -1),
                 # Fora do manifesto, um byte de dados não é conferido na abertura (o arquivo tipado tem o hash
                 # conferido no Iso_Abrir): a conferência curta aceita.
                 ('byte de dados fora do manifesto', {dado: c.ler(dado, 1)[0] ^ 1}, 1)]
        for nome, troca, esperado in casos:
            trocas[0] = troca
            descritor = C.create_string_buffer(64)
            exigir(lib.Hb_Carregar(None, ler, c.total, descritor) == esperado, f'{nome}: leitor completo incorreto')
            if esperado == 1:
                # HbManifesto começa com o ponteiro cuja propriedade foi transferida.
                ponteiro = C.cast(descritor, C.POINTER(C.c_void_p))[0]
                libc = C.CDLL(None)
                libc.free.argtypes = [C.c_void_p]
                libc.free(ponteiro)
            print(f'{nome}: resultado {esperado} antes de oferecer arquivos', flush=True)
    finally:
        c.close()
    confere_bpe(bpe(a.trabalho))
    print('BPE e geração sabotados recusados antes do consumo', flush=True)
    # Mutantes: sem a guarda BPE (todo BPE pelo caminho normal) e, na etapa 3, sem invalidar a saída de uma
    # expansão normal (o retrato da CharSel da Latino). O alvo de cada um tem de existir uma vez só.
    original = (RAIZ/'port/x360/src/hibrido_carga.c').read_text()
    for nome, de, para in [('sem guarda BPE', 'if(!Port_HbBpeValidar(src)) {', 'if(1) {'),
                           ('sem invalidar a expansão normal',
                            'if(sGeracao && dst)Port_HbInvalidar(dst,((conv_u32 *)src)[0]);', '')]:
        exigir(original.count(de) == 1, f'mutante {nome} sem alvo único')
        fonte = a.trabalho/'carga-mutante.c'
        # O include relativo da fonte copiada deve continuar apontando ao header real.
        fonte.write_text(original.replace(de, para).replace('"hibrido_carga.h"',
                         '"'+str(RAIZ/'port/x360/src/hibrido_carga.h')+'"'))
        try:
            confere_bpe(bpe(a.trabalho, fonte))
        except ValueError:
            print(f'verificador inteiro recusou a cópia {nome}', flush=True)
        else:
            raise ValueError(f'verificador aceitou a cópia {nome}')
    print('tudo certo', flush=True)


if __name__ == '__main__':
    main()
