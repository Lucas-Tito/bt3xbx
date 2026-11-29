#!/usr/bin/env python3
"""Constrói a imagem convertida do BT4 B14 Rev2 inglês para o Xbox 360, em partes FATX.

Uso: imagem_bt4.py ISO SAIDA_BASE [--diagnostico] [--teste] [--conversor BIBLIOTECA]
     imagem_bt4.py ISO SAIDA_BASE --catalogo CATALOGO [--forcar-modificada] [--conversor BIBLIOTECA]

Lê a ISO do jogador (nunca a escreve), converte cada entrada dos quatro volumes pelo mesmo
caminho do censo (`decidir_entrada`), acrescenta a cauda (metadados e rodapé) e divide o
resultado em `SAIDA_BASE.000`, `.001` e `SAIDA_BASE.idx`. Para o console, use SAIDA_BASE = <pasta>/bt4-x360 (o nome
que o leitor procura sozinho, sem o jogador do BT4 ter arquivo com "bt3" no nome; decisão 40). Sem `--diagnostico`, qualquer
entrada recusada ou sem receita impede a imagem (menos as cinco liberadas da 1.2.0, `LIBERADAS_TESTE` no censo). Contrato: docs/x360/formatos/imagem-bt4.md.
Nenhum byte do jogo vai para o repositório: a saída fica fora do git.
Roda no Linux e no Windows; no Windows, sem gcc, com `--conversor` apontando o conv_bt4.dll do conv_windows.sh.

Com `--catalogo` (conversor global, etapa 2b), cada entrada se decide pelo catálogo do BT4 (o blob BT3CAT do
gerar_catalogo_bt4.py: só tamanhos, hashes e nomes de formato): idêntica pelo hash a uma da B14 Rev2 (na mesma posição,
ou em outra do mesmo formato) sai convertida como na imagem normal (LEGADO_BE); com formato e fora do catálogo fica crua
e se converte na carga (CRU_LE, o manifesto guarda a receita que o PC provou e o tamanho do corpo); sem formato fica
crua (OPACO). Se toda entrada é a da base (e o DBZ4 e o tamanho do volume são os da B14 Rev2), sai a imagem normal,
byte a byte a da 1.2.0. Senão sai a imagem modificada:
a mesma cauda mais o manifesto (`bt4-manifesto.bin`, quinto arquivo) e o bit 2 das flags do rodapé, que o leitor da
1.2.0 recusa. `--forcar-modificada` (só provas) grava a modificada mesmo sobre a base. Contrato do manifesto:
docs/x360/formatos/imagem-bt4.md.

Com o catálogo, a ISO pode mudar o tamanho das entradas (frente D do conversor global): o DBZ4 é só a tabela de
tamanhos dos quatro volumes e vale pela identidade com as quatro tabelas zeradas (`DBZ4_MASCARADO_SHA256`); a imagem
leva o DBZ4 e a geometria da própria ISO, e o manifesto confere cada posição e tamanho contra ele.
"""
import argparse
import collections
import ctypes
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import time
import types
import zlib

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[2]
sys.path.insert(0, str(AQUI))
sys.path.insert(0, str(RAIZ/'port/tools'))

import bt4_censo_formatos as censo  # noqa: E402
import dividir_imagem  # noqa: E402

SETOR = 2048
BLOCO = 4*1024*1024
MAGIA = b'BT4X360-IMAGEM'.ljust(16, b'\0')
VERSAO = 1
FLAG_PARCIAL = 1
FLAG_TESTE = 2  # imagem com conversão de TESTE (nunca release); o leitor do 360 recusa sem BT3_IMAGEM_TESTE=1
FLAG_MODIFICADA = 4  # imagem de uma ISO modificada: manifesto como quinto arquivo da cauda; o leitor da 1.2.0 recusa
NOMES_CAUDA = ('native-disc.json', 'native-roster.tsv', 'native-tables0.bin', 'native-tables1.bin')
NOME_MANIFESTO = 'bt4-manifesto.bin'
# O catálogo do BT4 B14 Rev2 que este conversor aceita: o SHA256 do blob e o hash canônico (Cat_Hash, catalogo.c),
# que o manifesto grava e o leitor do 360 confere (iso_bt4.h).
CATALOGO_SHA256 = 'a56f449c59818151b8cfb2e6f98e3d926ca9a5cdf78ac0cba3e87623d99122f3'
CATALOGO_HASH = '5ca5284a020cd7a3ea228463cee4fc2998a0bafed56f53c0106d7194c3a8278d'
CATALOGO_NOME = 'catalogo-bt4.cat'  # (.cat: o pacote recusa .bin, a extensão dos dados do jogo)
MANIFESTO_MAGIA = b'BT4X360-HIBRIDO\0'
MANIFESTO_VERSAO = 1
MANIFESTO_CAB = 128
MANIFESTO_REG = 112
MANIFESTO_NOME_TAM = 32
LEGADO_BE, CRU_LE, OPACO = 1, 2, 3
SEM_BASE = 0xFFFFFFFF
EXTRA_ICONES = 1
# O aviso aprovado do caminho experimental (hibrido.h, HB_AVISO): o mesmo texto do BT3 modificado.
AVISO = ('Unsupported ISO detected. This ISO contains modified files that are not part of a verified profile. '
         'They will be loaded through the experimental compatibility path.')
# Arquivos da ISO que identificam a revisão (mesmos hashes do perfil inglês de extract_bt4.py).
ARQUIVOS_REVISAO = {'SLUS_219.78': '/SLUS_219.78', 'BIN/DBZ4.BIN': '/BIN/DBZ4.BIN', 'BIN/DBZP.BIN': '/BIN/DBZP.BIN'}
# (frente D) O DBZ4.BIN da B14 é só as quatro estruturas de partição do ADXF: cabeçalho de 282 bytes e um u16 por
# entrada (o tamanho em setores), em deslocamentos fixos, e zeros entre elas. Uma ISO que muda tamanhos muda só os
# u16: com as quatro tabelas zeradas, o arquivo tem de dar este SHA256 (o mesmo do leitor do 360, iso_bt4.h).
DBZ4_TABELAS = ((0x0, 50503), (0x18BB0, 3400), (0x1A760, 32775), (0x2A890, 30000))
DBZ4_TAMANHO = 234512
DBZ4_MASCARADO_SHA256 = 'd4f860434db88a650124f8fce85ef77f064fad2fd0e4a8e921fa58f1a64e5026'
SETORES_B14 = 2888112  # o volume ISO 9660 da B14 Rev2, o único que a imagem normal aceita


class Pendencias(ValueError):
    def __init__(self, pendentes):
        self.pendentes = pendentes
        super().__init__(f'{len(pendentes)} entradas sem conversão provada')


class Origem:
    """Leitura posicional da ISO, só para leitura. Os testes trocam esta classe por uma que estraga bytes."""

    def __init__(self, caminho):
        self.caminho = Path(caminho)
        self.f = open(self.caminho, 'rb')
        self.tamanho = os.fstat(self.f.fileno()).st_size

    def ler(self, pos, n):
        partes = []
        falta = n
        while falta:
            b = _pread(self.f, falta, pos + n - falta)
            if not b:
                raise ValueError(f'leitura além do fim da ISO em 0x{pos:X}')
            partes.append(b)
            falta -= len(b)
        return b''.join(partes)

    def fechar(self):
        self.f.close()


if hasattr(os, 'pread'):
    def _pread(f, n, pos):
        return os.pread(f.fileno(), n, pos)

    def _pwrite(fd, dados, pos):
        return os.pwrite(fd, dados, pos)
else:
    # Windows: sem pread/pwrite no os. Cada arquivo é usado por uma thread só, então posicionar e ler (ou gravar) dá o
    # mesmo resultado.
    def _pread(f, n, pos):
        f.seek(pos)
        return f.read(n)

    def _pwrite(fd, dados, pos):
        os.lseek(fd, pos, os.SEEK_SET)
        feito = 0
        with memoryview(dados) as m:
            while feito < len(m):
                feito += os.write(fd, m[feito:])
        return feito


def duplo(b, pos, n):
    le = int.from_bytes(b[pos:pos+n], 'little')
    if le != int.from_bytes(b[pos+n:pos+2*n], 'big'):
        raise ValueError('ISO 9660 com campo duplo inconsistente')
    return le


class Iso9660:
    """Leitor mínimo do ISO 9660 (descritor primário no setor 16; registros não cruzam setor)."""

    def __init__(self, origem):
        self.o = origem
        if origem.tamanho % SETOR or origem.tamanho < 18*SETOR:
            raise ValueError('a ISO tem tamanho que não é de setores inteiros ou é pequena demais')
        pvd = origem.ler(16*SETOR, SETOR)
        if pvd[0] != 1 or pvd[1:6] != b'CD001':
            raise ValueError('descritor primário do ISO 9660 ausente')
        self.setores = duplo(pvd, 80, 4)
        self.raiz = self._registro(pvd[156:190])

    def _registro(self, r):
        lba, tam = duplo(r, 2, 4), duplo(r, 10, 4)
        if lba*SETOR+tam > self.o.tamanho:
            raise ValueError('ISO truncada: extensão além do fim da imagem')
        return lba, tam, bool(r[25] & 2)

    def listar(self, lba, tam):
        dados = self.o.ler(lba*SETOR, (tam+SETOR-1)//SETOR*SETOR)
        achados = {}
        pos = 0
        while pos < tam:
            n = dados[pos]
            if n == 0:
                pos = (pos//SETOR+1)*SETOR
                continue
            if pos % SETOR + n > SETOR or n < 34:
                raise ValueError('registro de diretório inválido')
            r = dados[pos:pos+n]
            nome = r[33:33+r[32]]
            if nome not in (b'\0', b'\1'):
                achados[nome.decode('latin-1').split(';')[0].upper()] = self._registro(r)
            pos += n
        return achados

    def achar(self, caminho):
        atual = self.raiz
        for parte in caminho.strip('/').split('/'):
            if not atual[2]:
                raise ValueError(f'{caminho}: não é pasta no caminho')
            atual = self.listar(atual[0], atual[1]).get(parte.upper())
            if atual is None:
                raise ValueError(f'{caminho}: ausente da ISO')
        if atual[2]:
            raise ValueError(f'{caminho}: é uma pasta')
        return atual

    def ler_arquivo(self, caminho):
        lba, tam, _ = self.achar(caminho)
        return self.o.ler(lba*SETOR, tam)


def importar_upstream():
    """extract_bt4 e native_tables importam pycdlib (via native_disc) só para abrir a ISO, que aqui não usamos."""
    try:
        import native_disc  # noqa: F401
    except ImportError:
        stub = types.ModuleType('native_disc')
        stub.GameDisc = object
        sys.modules['native_disc'] = stub
    import extract_bt4
    import native_tables
    return extract_bt4, native_tables


class Volumes:
    def __init__(self, iso, dbz4):
        self.inicio, self.desloc = [], []
        for v, esperado in enumerate(censo.CONTAGENS):
            achados = [i for i in range(len(dbz4)) if dbz4.startswith(f'pzs4us{v}.afs'.encode(), i)]
            if len(achados) != 1:
                raise ValueError('índice dos volumes do BT4 não reconhecido')
            base = achados[0]-16
            _, tam, n, dup = struct.unpack_from('<4I', dbz4, base)
            if n != esperado or n != dup or tam != 282+2*n:
                raise ValueError('índice de volume do BT4 inválido')
            lengths = struct.unpack_from(f'<{n}H', dbz4, base+282)
            lba, ext, _ = iso.achar(f'/DATA/PZS4US{v}.AFS')
            if sum(lengths)*SETOR > ext:
                raise ValueError(f'volume {v} truncado: a tabela do DBZ4 pede mais do que o arquivo tem')
            acumulado, desloc = 0, []
            for s in lengths:
                desloc.append((lba*SETOR+acumulado*SETOR, s*SETOR))
                acumulado += s
            self.inicio.append(lba*SETOR)
            self.desloc.append(desloc)

    def entrada(self, rel):
        v, i = int(rel[6]), int(rel[8:13])
        return self.desloc[v][i]


def montar_cauda(iso_tamanho, arquivos, flags, contagem, pendentes):
    """Devolve (bytes da cauda, tamanho lógico total). `arquivos` é a lista (nome, conteúdo)."""
    corpo, registros, pos = b'', [], iso_tamanho
    for nome, dados in arquivos:
        registros.append(struct.pack('<32sQII32s', nome.encode('ascii'), pos, len(dados), 0,
                                     hashlib.sha256(dados).digest()))
        pad = (-len(dados)) % SETOR
        corpo += dados+b'\0'*pad
        pos += len(dados)+pad
    total = pos+SETOR
    r = bytearray(SETOR)
    struct.pack_into('<16sIIQQIIIII', r, 0, MAGIA, VERSAO, flags, iso_tamanho, total, len(arquivos),
                     contagem['convertido'], contagem['cru'], contagem['vazio'], pendentes)
    for i, reg in enumerate(registros):
        r[64+80*i:64+80*(i+1)] = reg
    struct.pack_into('<I', r, 60, zlib.crc32(bytes(r)))
    return corpo+bytes(r), total


def destinos_de(base):
    return [Path(str(base)+f'.{i:03}') for i in range(dividir_imagem.MAX_PARTES)] + [Path(str(base)+'.idx')]


def temporario_de(base):
    return Path(str(base)+'.imagem.tmp')


def conferir_saida(base):
    for p in destinos_de(base)+[temporario_de(base)]:
        if p.exists() or p.is_symlink():
            raise ValueError(f'a saída já existe: {p.name}; escolha outra base')
    if len(base.name)+4 > 42:
        raise ValueError('nome da saída excede os 42 caracteres do FATX')


def dbz4_mascarado(dbz4):
    """SHA256 do DBZ4 com as quatro tabelas de tamanhos zeradas (as posições fixas da B14 Rev2)."""
    if len(dbz4) != DBZ4_TAMANHO:
        return None
    b = bytearray(dbz4)
    for base, n in DBZ4_TABELAS:
        b[base+282:base+282+2*n] = bytes(2*n)
    return hashlib.sha256(b).hexdigest()


def identificar_revisao(iso, tamanhos_livres=False):
    """Os três programas da B14 Rev2 inglesa. Com `tamanhos_livres` (só com o catálogo: a ISO modificada), o DBZ4
    pode ter outras tabelas de tamanhos e vale pela identidade mascarada; SLUS e DBZP continuam exatos."""
    conhecidos = censo.IDENTIDADE
    blobs = {}
    for chave, caminho in ARQUIVOS_REVISAO.items():
        blobs[chave] = iso.ler_arquivo(caminho)
        if hashlib.sha256(blobs[chave]).hexdigest() == conhecidos['disc/'+chave]:
            continue
        if tamanhos_livres and chave == 'BIN/DBZ4.BIN' and dbz4_mascarado(blobs[chave]) == DBZ4_MASCARADO_SHA256:
            continue
        raise ValueError(f'revisão não suportada: {caminho} difere da B14 Rev2 inglesa '
                         '(a espanhola e as demais ainda não têm conversão)')
    return blobs


def geometria_da_base(iso, blobs):
    """O DBZ4 exato e o volume de 2.888.112 setores: o que o leitor da imagem normal exige."""
    return (iso.setores == SETORES_B14 and
            hashlib.sha256(blobs['BIN/DBZ4.BIN']).hexdigest() == censo.IDENTIDADE['disc/BIN/DBZ4.BIN'])


ENTRADA_ICONES = 'pzs4us1/00004.bin'


def trocar_icones(conversor, rel, dados):
    """No BT3 a ISO do console troca a arte dos botões do PS2 pela do Xbox (`convert_iso.py`); o BT4 tem a mesma
    folha no mesmo lugar, então a imagem faz a mesma troca, sempre (normal e teste), sobre os dados convertidos.
    Qualquer outra entrada passa sem mudança. Folha inesperada: ValueError, e a imagem é recusada."""
    if rel != ENTRADA_ICONES:
        return dados
    try:
        novos = conversor.icones360(dados)
    except ValueError as e:
        raise ValueError(f'{rel}: troca dos ícones do Xbox recusada: {e}') from None
    if len(novos) != len(dados):
        raise ValueError(f'{rel}: a troca dos ícones mudou o tamanho')
    return novos


class _CatRegistro(ctypes.Structure):
    # catalogo.h, CatRegistro
    _fields_ = [('parte', ctypes.c_uint32), ('id', ctypes.c_uint32), ('tam', ctypes.c_uint32),
                ('formato', ctypes.c_char_p), ('receita', ctypes.c_char_p), ('sha', ctypes.c_ubyte*32)]


class Catalogo:
    """O catálogo do BT4 pelo catalogo.c da mesma biblioteca do conversor (Cat_Carregar, Cat_Decidir, Cat_Hash): a
    decisão é a mesma do C, não uma cópia em Python. Recusa um blob de outra origem pelo SHA256 fixado aqui."""

    def __init__(self, conversor, blob):
        if hashlib.sha256(blob).hexdigest() != CATALOGO_SHA256:
            raise ValueError('catálogo do BT4 de outra origem (SHA256 diferente do que este conversor aceita)')
        lib = conversor.lib
        self.lib = lib
        lib.Cat_Carregar.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint]
        lib.Cat_Carregar.restype = ctypes.c_int
        lib.Cat_Decidir.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p,
                                    ctypes.c_uint32, ctypes.c_char_p, ctypes.POINTER(ctypes.POINTER(_CatRegistro)),
                                    ctypes.POINTER(ctypes.c_int)]
        lib.Cat_Decidir.restype = ctypes.c_int
        lib.Cat_Hash.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        self.c = ctypes.create_string_buffer(128)  # Catalogo (catalogo.h) cabe com folga
        if lib.Cat_Carregar(self.c, blob, len(blob)) != 1:
            raise ValueError('catálogo do BT4 recusado pelo catalogo.c')
        h = ctypes.create_string_buffer(32)
        lib.Cat_Hash(self.c, h)
        if h.raw.hex() != CATALOGO_HASH:
            raise ValueError('catálogo do BT4 com hash canônico inesperado')
        self.hash = h.raw

    def decidir(self, volume, indice, formato, tam, sha):
        """(estado, (volume, índice, receita) da base ou None, hash em outra posição)."""
        ref = ctypes.POINTER(_CatRegistro)()
        outra = ctypes.c_int()
        estado = self.lib.Cat_Decidir(self.c, volume, indice, formato.encode() if formato else None, tam, sha,
                                      ctypes.byref(ref), ctypes.byref(outra))
        if estado not in (LEGADO_BE, CRU_LE, OPACO):
            raise ValueError(f'pzs4us{volume}/{indice:05d}: decisão inválida do catálogo ({estado})')
        base = None
        if estado == LEGADO_BE:
            r = ref.contents
            base = (r.parte, r.id, r.receita.decode('ascii'))
        return estado, base, bool(outra.value)


def carregar_catalogo(caminho):
    return Path(caminho).read_bytes()


def montar_manifesto(origem_tam, origem_sha, cat_hash, registros):
    """Bytes do manifesto (docs/x360/formatos/imagem-bt4.md). `registros`: um dicionário por entrada, na ordem dos
    volumes, com volume, indice, pos, tam, estado, receita (nome ou None), corpo, base (volume, índice) ou None,
    extras, sha (bytes na imagem) e sha_origem."""
    nomes = sorted({r['receita'] for r in registros if r['receita']})
    numero = {n: i+1 for i, n in enumerate(nomes)}
    contas = collections.Counter(r['estado'] for r in registros)
    sem_receita = sum(1 for r in registros if r['estado'] == CRU_LE and not r['receita'])
    cab = bytearray(MANIFESTO_CAB)
    struct.pack_into('<16sIIIIQ32s32sIIII', cab, 0, MANIFESTO_MAGIA, MANIFESTO_VERSAO, MANIFESTO_REG,
                     len(registros), len(nomes), origem_tam, origem_sha, cat_hash, contas[LEGADO_BE], contas[CRU_LE],
                     contas[OPACO], sem_receita)
    partes = [bytes(cab)]
    for n in nomes:
        b = n.encode('ascii')
        if not 0 < len(b) < MANIFESTO_NOME_TAM:
            raise ValueError(f'nome de receita fora do limite do manifesto: {n}')
        partes.append(b.ljust(MANIFESTO_NOME_TAM, b'\0'))
    for r in registros:
        base = r['base'] or (SEM_BASE, SEM_BASE)
        partes.append(struct.pack('<IIQIIIIIIII32s32s', r['volume'], r['indice'], r['pos'], r['tam'], r['estado'],
                                  numero.get(r['receita'], 0), r['corpo'], base[0], base[1], r['extras'], 0,
                                  r['sha'], r['sha_origem']))
    return b''.join(partes)


def ler_manifesto(b, contagens=None):
    """Confere o manifesto pelas mesmas regras do leitor do 360 (iso_bt4.h, bt4_manifesto) e devolve (cabeçalho,
    nomes, registros). Sem o DBZ4 não confere as posições; `contagens` são as dos quatro volumes."""
    contagens = contagens or censo.CONTAGENS
    if len(b) < MANIFESTO_CAB:
        raise ValueError('manifesto: curto')
    (magia, versao, tam_reg, n, k, origem_tam, origem_sha, cat_hash, legado, cru, opaco,
     sem_receita) = struct.unpack_from('<16sIIIIQ32s32sIIII', b, 0)
    if (magia != MANIFESTO_MAGIA or versao != MANIFESTO_VERSAO or tam_reg != MANIFESTO_REG or
            n != sum(contagens) or not k < 256 or any(b[120:128]) or
            len(b) != MANIFESTO_CAB+MANIFESTO_NOME_TAM*k+MANIFESTO_REG*n):
        raise ValueError('manifesto: cabeçalho ou tamanho')
    if cat_hash.hex() != CATALOGO_HASH:
        raise ValueError('manifesto: catálogo de outra base')
    nomes = []
    for i in range(k):
        z = b[MANIFESTO_CAB+MANIFESTO_NOME_TAM*i:MANIFESTO_CAB+MANIFESTO_NOME_TAM*(i+1)]
        nome = z.split(b'\0')[0]
        if not nome or any(z[len(nome):]) or (nomes and nome <= nomes[-1].encode()):
            raise ValueError('manifesto: tabela de receitas')
        nomes.append(nome.decode('ascii'))
    inicio = MANIFESTO_CAB+MANIFESTO_NOME_TAM*k
    registros, contas, sem = [], collections.Counter(), 0
    j = 0
    for v, total in enumerate(contagens):
        for i in range(total):
            (vol, ind, pos, tam, estado, receita, corpo, bv, bi, extras, zero, sha,
             sha_o) = struct.unpack_from('<IIQIIIIIIII32s32s', b, inicio+MANIFESTO_REG*j)
            j += 1
            rel = f'pzs4us{v}/{i:05d}.bin'
            if vol != v or ind != i or zero or receita > k or extras & ~EXTRA_ICONES:
                raise ValueError(f'manifesto: {rel}: ordem ou campos reservados')
            if estado == LEGADO_BE:
                ok = receita and not corpo and bv < len(contagens) and bi < contagens[bv] and not extras
            elif estado == CRU_LE:
                ok = (bv, bi) == (SEM_BASE, SEM_BASE) and sha == sha_o and bool(receita) == bool(corpo) and \
                    corpo <= tam and (not extras or (rel == ENTRADA_ICONES and receita))
                sem += not receita
            elif estado == OPACO:
                ok = (not receita and not corpo and (bv, bi) == (SEM_BASE, SEM_BASE) and sha == sha_o and
                      not extras)
            else:
                ok = False
            if not ok:
                raise ValueError(f'manifesto: {rel}: estado {estado} incoerente')
            contas[estado] += 1
            registros.append(dict(volume=v, indice=i, pos=pos, tam=tam, estado=estado,
                                  receita=nomes[receita-1] if receita else None, corpo=corpo,
                                  base=(bv, bi) if estado == LEGADO_BE else None, extras=extras, sha=sha,
                                  sha_origem=sha_o))
    if (contas[LEGADO_BE], contas[CRU_LE], contas[OPACO], sem) != (legado, cru, opaco, sem_receita):
        raise ValueError('manifesto: contagens do cabeçalho')
    cab = dict(origem_tam=origem_tam, origem_sha=origem_sha, legado=legado, cru=cru, opaco=opaco,
               sem_receita=sem_receita)
    return cab, nomes, registros


def construir_imagem(origem, base, diagnostico=False, log=lambda m: print(m, flush=True), teste=False,
                     conversor=None, catalogo=None, forcar_modificada=False):
    """Constrói a imagem e as partes. Devolve um dicionário de resumo. ValueError/Pendencias recusam
    sem deixar arquivo. `origem` é um `Origem` (a ISO nunca é escrita). `conversor`: a biblioteca do conversor já
    compilada (o conv_bt4.dll do Windows); sem ela, compila com gcc como o censo. `catalogo`: os bytes do blob do
    catálogo do BT4; com ele cada entrada se decide pelo hash (sem ele, o caminho da 1.2.0)."""
    t0 = time.time()
    base = Path(base)
    if catalogo is not None and (diagnostico or teste):
        raise ValueError('o catálogo (ISO modificada) não se combina com --diagnostico nem com --teste')
    if forcar_modificada and catalogo is None:
        raise ValueError('--forcar-modificada exige o catálogo')
    conferir_saida(base)
    iso = Iso9660(origem)
    blobs = identificar_revisao(iso, tamanhos_livres=catalogo is not None)
    volumes = Volumes(iso, blobs['BIN/DBZ4.BIN'])
    if origem.tamanho != iso.setores*SETOR:
        # O rodapé grava o tamanho do arquivo e o leitor do 360 o compara com o do PVD.
        raise ValueError(f'a ISO tem {origem.tamanho} bytes e o volume declarado {iso.setores*SETOR}: '
                         'truncada ou com bytes depois do fim')
    base_geo = geometria_da_base(iso, blobs)
    extract_bt4, native_tables = importar_upstream()

    def ler(rel):
        pos, n = volumes.entrada(rel)
        return origem.ler(pos, n)

    trajes = censo.trajes_da_tabela(ler('pzs4us1/00003.bin'))
    fim_modelos = censo.fim_dos_modelos(trajes)
    cria_pasta = not base.parent.exists()
    base.parent.mkdir(parents=True, exist_ok=True)
    temp = temporario_de(base)
    contagem = collections.Counter()
    formatos = collections.Counter()
    pendentes = []
    entradas_teste = []
    registros = []
    hibrido = collections.Counter()
    avisado = False
    try:
        with tempfile.TemporaryDirectory(prefix='.conv-', dir=base.parent) as tmp:
            if conversor is None:
                lib = Path(tmp)/'conv.so'
                censo.construir(lib)
            else:
                lib = Path(conversor)
            conversor = censo.Conversor(lib)
            cat = Catalogo(conversor, catalogo) if catalogo is not None else None
            origem_sha = hashlib.sha256()
            # O_BINARY só existe no Windows: sem ele o os.write troca \n por \r\n.
            fd = os.open(temp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, 'O_BINARY', 0), 0o644)
            try:
                # Cópia byte a byte da ISO; depois cada entrada convertida é gravada por cima.
                pos = 0
                while pos < origem.tamanho:
                    b = origem.ler(pos, min(BLOCO, origem.tamanho-pos))
                    _pwrite(fd, b, pos)
                    if cat is not None:
                        origem_sha.update(b)
                    pos += len(b)
                log(f'ISO copiada ({origem.tamanho} bytes); convertendo {sum(censo.CONTAGENS)} entradas')
                feitos = 0
                for volume, n in enumerate(censo.CONTAGENS):
                    for indice in range(n):
                        rel = f'pzs4us{volume}/{indice:05d}.bin'
                        if cat is not None:
                            r = decidir_modificada(ler, volume, indice, fim_modelos, conversor, cat, volumes)
                            registros.append(r)
                            hibrido[r['estado']] += 1
                            hibrido['outra_posicao'] += bool(r['base']) and r['base'] != (volume, indice)
                            hibrido['sem_receita'] += r['estado'] == CRU_LE and not r['receita']
                            hibrido['igual_base'] += r['igual_base']
                            if not r['igual_base'] and not avisado:
                                log(AVISO)
                                avisado = True
                            if r['dados'] is not None:
                                _pwrite(fd, r['dados'], r['pos'])
                            estado = r['estado_normal']
                            formato = r['formato']
                            r['dados'] = None
                        else:
                            formato, estado, motivo, dados = censo.decidir_entrada(
                                ler, volume, indice, fim_modelos, conversor, teste=teste)
                            pos, tam = volumes.entrada(rel)
                            if estado in ('recusado', 'sem_receita'):
                                pendentes.append((rel, formato, estado, motivo))
                            elif estado in ('convertido', 'teste'):
                                if dados is None or len(dados) != tam:
                                    raise ValueError(f'{rel}: a conversão não preservou o tamanho')
                                dados = trocar_icones(conversor, rel, dados)
                                if len(dados) != tam:
                                    raise ValueError(f'{rel}: a conversão não preservou o tamanho')
                                _pwrite(fd, dados, pos)
                            elif estado not in ('cru', 'vazio'):
                                raise ValueError(f'{rel}: estado inesperado {estado}')
                            if estado == 'teste':
                                entradas_teste.append(rel)
                        contagem[estado] += 1
                        formatos[(formato or '-', estado)] += 1
                        feitos += 1
                        if feitos % 10000 == 0:
                            log(f'{feitos} entradas ({time.time()-t0:.0f} s)')
                if pendentes and not diagnostico:
                    raise Pendencias(pendentes)
                # A normal só com a geometria da B14 Rev2: é a única que o leitor da imagem normal aceita.
                modificada = cat is not None and (forcar_modificada or not base_geo or
                                                  hibrido['igual_base'] != len(registros))
                flags = (FLAG_PARCIAL if pendentes else 0) | (FLAG_TESTE if teste else 0) | \
                    (FLAG_MODIFICADA if modificada else 0)
                arquivos = cauda_arquivos(blobs, ler, bool(pendentes), extract_bt4, native_tables, tmp,
                                          entradas_teste if teste else None)
                if modificada:
                    manifesto = montar_manifesto(origem.tamanho, origem_sha.digest(), cat.hash, registros)
                    ler_manifesto(manifesto)  # o mesmo contrato do leitor do 360, antes de gravar
                    arquivos.append((NOME_MANIFESTO, manifesto))
                    # No rodapé da modificada: convertidas = LEGADO_BE; cruas = CRU_LE e OPACO com bytes.
                    vazias = sum(1 for r in registros if not r['tam'])
                    rodape = collections.Counter(convertido=hibrido[LEGADO_BE],
                                                 cru=hibrido[CRU_LE]+hibrido[OPACO]-vazias, vazio=vazias)
                else:
                    # No rodapé, as convertidas por teste contam como convertidas.
                    rodape = collections.Counter(contagem)
                    rodape['convertido'] += rodape.pop('teste', 0)
                cauda, total = montar_cauda(origem.tamanho, arquivos, flags, rodape, len(pendentes))
                _pwrite(fd, cauda, origem.tamanho)
                os.fsync(fd)
            finally:
                os.close(fd)
            if os.stat(temp).st_size != total:
                raise ValueError('tamanho da imagem lógica diferente do esperado')
            dividir_imagem.dividir(temp, base)
    except BaseException:
        if temp.exists():
            temp.unlink()
        if cria_pasta:
            try:
                base.parent.rmdir()
            except OSError:
                pass
        raise
    temp.unlink()
    partes = [p for p in destinos_de(base) if p.exists()]
    resumo = dict(total=total, partes=[(p.name, p.stat().st_size) for p in partes],
                  arquivos=len(partes), contagem=dict(contagem), pendentes=pendentes, flags=flags,
                  formatos=dict(formatos), segundos=time.time()-t0)
    if cat is not None:
        resumo['hibrido'] = dict(legado_be=hibrido[LEGADO_BE], cru_le=hibrido[CRU_LE], opaco=hibrido[OPACO],
                                 outra_posicao=hibrido['outra_posicao'], sem_receita=hibrido['sem_receita'],
                                 iguais_a_base=hibrido['igual_base'], modificada=bool(flags & FLAG_MODIFICADA))
    return resumo


def decidir_modificada(ler, volume, indice, fim_modelos, conversor, cat, volumes):
    """Decide uma entrada pelo catálogo (conversor global, etapa 2b) e devolve o registro do manifesto com os bytes
    a gravar por cima da cópia (`dados`, None se a entrada fica como na ISO). `igual_base`: a entrada é a da B14 Rev2
    na mesma posição (convertida, ou uma das cinco sem leitor com o hash conhecido); `estado_normal` é o estado que a
    imagem normal registraria (só vale quando todas são iguais à base)."""
    rel = f'pzs4us{volume}/{indice:05d}.bin'
    pos, tam = volumes.entrada(rel)
    bruto = ler(rel)
    sha = hashlib.sha256(bruto).digest()
    r = dict(volume=volume, indice=indice, pos=pos, tam=tam, estado=OPACO, receita=None, corpo=0, base=None,
             extras=0, sha=sha, sha_origem=sha, dados=None, igual_base=False, estado_normal='cru', formato='-')
    if not bruto:
        # A B14 Rev2 não tem entrada vazia: nada a converter, e já não é a base.
        r['estado_normal'] = 'vazio'
        return r
    if rel in censo.SEM_LEITOR:
        # As cinco sem leitor (também cruas na imagem normal): OPACO; iguais à base só com o hash conhecido.
        r['igual_base'] = sha.hex() == censo.SEM_LEITOR_SHA256[rel]
        r['formato'] = 'bt4_cru'
        return r
    # O formato da posição (o papel), como no catálogo: a receita da posição pela ISO modificada (o fim dos modelos
    # é o dela) ou, sem receita de posição, o que o conteúdo diz (vazio ou ADX), como no censo.
    formato = censo.receita(volume, indice, fim_modelos) or \
        ('bt4_vazio' if not any(bruto) else 'bt4_adx' if bruto[:2] == b'\x80\x00' else None)
    if formato is None:
        return r
    r['formato'] = formato
    estado, ref, _ = cat.decidir(volume, indice, formato, len(bruto), sha)
    r['estado'] = estado
    if estado == LEGADO_BE:
        bv, bi, receita = ref
        base_rel = f'pzs4us{bv}/{bi:05d}.bin'
        dados = None
        if (bv, bi) == (volume, indice):
            # A mesma conta da imagem normal (1.2.0); o contexto (os metadados dos efeitos) é o desta ISO, e a
            # receita registrada vale só se a decisão daqui der a mesma.
            usada, e, _, convertido = censo.decidir_entrada(ler, volume, indice, fim_modelos, conversor)
            if e == 'convertido' and usada == receita:
                dados = convertido
        if dados is None:
            dados, _ = conversor.converter(bruto, receita, base_rel)
        dados = trocar_icones(conversor, base_rel, dados)
        if len(dados) != tam:
            raise ValueError(f'{rel}: a conversão não preservou o tamanho')
        r.update(receita=receita, base=(bv, bi), dados=dados, sha=hashlib.sha256(dados).digest(),
                 igual_base=(bv, bi) == (volume, indice), estado_normal='convertido')
        return r
    if estado == CRU_LE:
        # Fica crua; o PC prova a receita que a carga vai usar (a mesma decisão do censo, com o contexto desta ISO).
        usada, e, _, convertido = censo.decidir_entrada(ler, volume, indice, fim_modelos, conversor)
        if e == 'convertido':
            corpo, _ = conversor.dividir(bruto, usada)
            r.update(receita=usada, corpo=len(corpo))
            if rel == ENTRADA_ICONES:
                try:
                    trocar_icones(conversor, rel, convertido)
                    r['extras'] = EXTRA_ICONES
                except ValueError:
                    pass
        return r
    return r


def cauda_arquivos(blobs, ler, parcial, extract_bt4, native_tables, tmp, entradas_teste=None):
    slus, dbz4, dbzp = blobs['SLUS_219.78'], blobs['BIN/DBZ4.BIN'], blobs['BIN/DBZP.BIN']
    imagem = dict(version=VERSAO, converted=True, partial=parcial)
    if entradas_teste is not None:
        imagem['test'] = True
        imagem['test_entries'] = list(entradas_teste)
    # O perfil identifica a B14 Rev2 e é o mesmo em toda imagem: na modificada que muda tamanhos o DBZ4 da imagem é
    # outro, mas o addon_sha256 fica o da Rev2 (a geometria é do manifesto; identificar_revisao já conferiu o resto).
    perfil = json.dumps(dict(
        schema=1, game='bt4', revision='b14-rev2', language='en',
        executable='SLUS_219.78', executable_sha256=hashlib.sha256(slus).hexdigest(),
        menu_sha256=hashlib.sha256(dbzp).hexdigest(), addon_sha256=censo.IDENTIDADE['disc/BIN/DBZ4.BIN'],
        volumes=list(censo.CONTAGENS),
        image=imagem), indent=2)+'\n'
    # O catálogo sai da entrada 450 ORIGINAL (extract_bt4.write_catalog), antes de qualquer conversão.
    pasta = Path(tmp)/'catalogo'
    (pasta/'pzs4us1').mkdir(parents=True)
    (pasta/'pzs4us1/00450.bin').write_bytes(ler('pzs4us1/00450.bin'))
    extract_bt4.write_catalog(pasta)
    roster = (pasta/'native-roster.tsv').read_bytes()
    if os.linesep != '\n':
        # O write_text do upstream grava em modo texto: no Windows cada \n vira \r\n. Trocar todo \r\n de volta por
        # \n é o inverso exato (no arquivo gravado todo \n vem precedido do \r acrescentado), e a cauda sai igual à
        # do Linux.
        roster = roster.replace(os.linesep.encode('ascii'), b'\n')
    receitas = json.loads(native_tables.RECIPES.read_text(encoding='utf-8'))
    perfil_t = [p for p in receitas['profiles'] if p['id'] == 'bt4-en'][0]
    por_nome = {'/SLUS_219.78;1': slus, '/BIN/DBZP.BIN;1': dbzp, '/BIN/DBZ4.BIN;1': dbz4}
    tabelas = native_tables.reconstruct(perfil_t, [por_nome[n] for n in perfil_t['files']], receitas['sizes'])
    return [(NOMES_CAUDA[0], perfil.encode('utf-8')), (NOMES_CAUDA[1], roster),
            (NOMES_CAUDA[2], bytes(tabelas[0])), (NOMES_CAUDA[3], bytes(tabelas[1]))]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso', type=Path)
    p.add_argument('saida', type=Path, help='base dos arquivos: gera BASE.000, BASE.001 e BASE.idx (no console: bt4-x360)')
    p.add_argument('--diagnostico', action='store_true',
                   help='aceita pendências (entradas cruas, bit parcial): nunca vai para o console')
    p.add_argument('--teste', action='store_true',
                   help='liga as receitas de TESTE (bit 1 das flags): nunca é release')
    p.add_argument('--conversor', type=Path,
                   help='biblioteca do conversor já compilada (conv_bt4.dll do conv_windows.sh); sem ela, compila com gcc')
    p.add_argument('--catalogo', type=Path,
                   help='o catálogo do BT4 (catalogo-bt4.bin): decide cada entrada pelo hash; ISO modificada vira '
                        'imagem modificada, a B14 Rev2 continua saindo como a normal')
    p.add_argument('--forcar-modificada', action='store_true',
                   help='(só provas) grava a imagem modificada, com o manifesto, mesmo sobre a B14 Rev2')
    a = p.parse_args()
    try:
        origem = Origem(a.iso)
        blob = carregar_catalogo(a.catalogo) if a.catalogo else None
    except OSError as e:
        p.exit(1, f'RECUSADO: {e}\n')
    try:
        r = construir_imagem(origem, a.saida, a.diagnostico, teste=a.teste,
                             conversor=a.conversor.resolve(strict=True) if a.conversor else None,
                             catalogo=blob, forcar_modificada=a.forcar_modificada)
    except Pendencias as e:
        sys.stderr.write(f'RECUSADO: {e}; use --diagnostico só para inspeção\n')
        for rel, formato, estado, motivo in e.pendentes:
            sys.stderr.write(f'  {rel}\t{formato}\t{estado}\t{motivo}\n')
        return 1
    except (OSError, ValueError) as e:
        sys.stderr.write(f'RECUSADO: {e}\n')
        return 1
    finally:
        origem.fechar()
    print(f"imagem lógica: {r['total']} bytes{' (PARCIAL, diagnóstico)' if r['flags'] & FLAG_PARCIAL else ''}"
          f"{' (TESTE, nunca release)' if r['flags'] & FLAG_TESTE else ''}"
          f"{' (MODIFICADA, com manifesto)' if r['flags'] & FLAG_MODIFICADA else ''}")
    print(f"partes: {len(r['partes'])-1}")
    for nome, tam in r['partes']:
        print(f'  {nome}: {tam} bytes')
    print(f"arquivos na pasta de destino: {r['arquivos']} (FATX: nome até 42 caracteres, poucas centenas por pasta)")
    print('entradas: ' + ', '.join(f'{k}={v}' for k, v in sorted(r['contagem'].items())))
    if 'hibrido' in r:
        h = r['hibrido']
        print(f"catálogo: LEGADO_BE={h['legado_be']} (de outra posição {h['outra_posicao']}), CRU_LE={h['cru_le']} "
              f"(sem receita provada {h['sem_receita']}), OPACO={h['opaco']}; iguais à base {h['iguais_a_base']}")
    print(f"tempo: {r['segundos']:.0f} s")
    if a.saida.name != 'bt4-x360':
        print(f"aviso: o leitor do 360 só acha a imagem sozinho se a base se chamar bt4-x360 (aqui: {a.saida.name}); com este "
              f"nome, aponte BT3_ISO=game:\\{a.saida.name}.idx")
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
