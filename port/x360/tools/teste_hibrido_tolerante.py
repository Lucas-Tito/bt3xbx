#!/usr/bin/env python3
"""Frente A do conversor global: a conversão tolerante na carga de um CRU_LE (hibrido_carga.c, materializar; conv.h,
Conv_Cru; receitas em personagem.c).

Para cada arquivo da lista (a do hibrido_custo.py de uma ISO modificada: rel, tam, formato, rc, ...) que a receita
recusa no modo da carga (rc != 1):
  1. a carga (Port_HbCarga CRU_LE) na x86 e na PPC: o mesmo desfecho, os mesmos bytes e as mesmas linhas
     "híbrido: parcial" do diário, ou a mesma recusa;
  2. uma análise independente da forma (este arquivo, sem o conversor) acha os defeitos que sabem se delimitar e
     monta uma cópia normalizada, que a receita estrita (Conv_Formato) tem de aceitar. A carga tolerante tem de sair
     igual a essa referência byte a byte, fora (a) das palavras da tabela que a normalização mudou, que têm de sair
     com o valor original trocado como u32, e (b) da área de lábios do modelo, conferida campo a campo por um oráculo
     próprio (cada u16 que o leitor lê e cabe inteiro na área trocado uma vez, o resto como veio). Os tipos e as
     contagens de pedaços do diário têm de bater com os da análise. Sem normalização aceita, a carga tem de parar;
  3. o uso dirigido do pedaço cru (os leitores reais dos lábios e das câmeras, sem luta): a x86 nos dados crus e a
     PPC na saída tolerante têm de dar a mesma saída e cair no mesmo endereço relativo (com --ppc).
Os tipos sem pedaço cru (textos fora de ordem, sentinela compartilhado) também têm de ser aceitos pela receita
estrita, como vieram, com os mesmos bytes da carga. Controles: os arquivos aceitos da mesma lista e família saem da carga iguais à receita estrita e sem pedaço cru.
Verificador visto falhando: cópias mutantes do produto (sem a tolerância; o lábio parcial inteiro cru; o início do
último lábio fora do arquivo recusado; a câmera fora do pacote convertida; os textos sem a união; a tabela do
sentinela compartilhado sem o último início; a cauda do lábio aceita mesmo não nula), cada uma recusada em algum
arquivo do tipo que estraga, e duas saídas adulteradas recusadas pelo comparador. A cauda do lábio só fica crua se for
nula: um arquivo com chaves fora da área e um byte não nulo na cauda (depois do sentinela) tem de parar (cauda_nao_nula).

Executar pela vez (usa o qemu-ppc com --ppc). Nada aqui sabe de ISO: a lista e os dados vêm por argumento.
  teste_hibrido_tolerante.py --trabalho PASTA --dados PASTA_CRU --lista CUSTO.tsv [--ppc] [--controles N]
"""
import argparse
import json
import os
from pathlib import Path
import re
import resource
import struct
import subprocess

RAIZ = Path(__file__).resolve().parents[3]
FAMILIAS = ('personagem', 'personagem_efeitos')
LABIO_SEM = 'lábio sem o cabeçalho inteiro'
LABIO_CHAVES = 'lábio com chaves fora da área'
CAMERA = 'câmera com início fora do pacote'
TEXTO = 'índice de texto fora de ordem'
SENTINELA = 'sentinela da tabela na subentrada 3'
VIF = 'pacote VIF sem a etiqueta end'
NULO = 'pacote de técnica nulo'
SOBREPOSTA = 'câmera sobreposta à seguinte'
EMPRESTADO = 'recurso que começa no fim do pacote'
IMAGEM = 'pacote de imagem incoerente: o ponteiro passa para o de outro registro'
IMAGEM_EFEITO = 'pacote de imagem incoerente de efeito: tamanho 0, nada enviado'
END = 0x70000000
PARCIAL = re.compile(r'^híbrido: parcial (\S+): (.+), (\d+) bytes crus em 0x([0-9A-F]+) \((\d+) pedaços, (\d+) bytes além')
MUTANTES = {
    # (arquivo, de, para, tipo de pedaço que o mutante tem de estragar)
    'sem_tolerancia': ('port/x360/src/hibrido_carga.c', 'if(Conv_FormatoCarga(tipo,nome,b->b,b->n,sBits,msg,sizeof(msg),'
                       'medir()?&medidas:NULL,crus,&ncrus,alias,&nalias)!=1)erro(msg);',
                       'ncrus=0;nalias=0;(void)crus;(void)alias;if(Conv_FormatoMedido(tipo,nome,b->b,b->n,sBits,msg,sizeof(msg),'
                       'medir()?&medidas:NULL)!=1)erro(msg);', None),
    'labio_parcial_cru': ('port/x360/conv/personagem.c', '            if (a > fim || fim - a < 10) continue;\n',
                          '            continue;\n', LABIO_CHAVES),
    'slot_estrito': ('port/x360/conv/personagem.c', '!(c->tolerante && max == 0xFC && n == 0xFC)', '1', LABIO_SEM),
    'camera_fora_convertida': ('port/x360/conv/personagem.c',
                               'if (sub[j] == sub[j + 1] || fora[j] || sobre[j]) continue;',
                               'if (sub[j] == sub[j + 1] || sobre[j]) continue;', CAMERA),
    'textos_sem_uniao': ('port/x360/conv/personagem.c',
                         'if (i == 44 && ent[53] != ent[44]) Conv_Texto(c, base + ent[44], base + ent[53]);', '',
                         TEXTO),
    'cauda_nao_nula_aceita': ('port/x360/conv/personagem.c',
                              '    for (p = x; p < e && p < fimarq; p++) {\n        if (c->buf[p] != 0) return 0;\n    }\n',
                              '', LABIO_CHAVES),
    # a receita estrita volta a recusar o que não deixa nada cru (A3): a verificação direta pela estrita acusa
    'textos_so_tolerante': ('port/x360/conv/personagem.c',
                            '        textos = !c->erro && textos_fora_de_ordem(ent) > 0;\n',
                            '        textos = !c->erro && c->tolerante && textos_fora_de_ordem(ent) > 0;\n', TEXTO),
    'sentinela_so_tolerante': ('port/x360/conv/personagem.c',
                               '    if (b < a || b - a < 8) return 0;\n    m = Conv_Ler32(c, a);',
                               '    if (!c->tolerante || b < a || b - a < 8) return 0;\n    m = Conv_Ler32(c, a);',
                               SENTINELA),
    'sentinela_sem_inicio': ('port/x360/conv/personagem.c', 'Conv_U32s(c, a, m + 1); /* a contagem',
                             'Conv_U32s(c, a, m); /* a contagem', SENTINELA),
    'vif_estrito': ('port/x360/conv/personagem.c', 'if (!end && malha && c->tolerante && !c->erro) {',
                    'if (0) {', VIF),
    'nulo_estrito': ('port/x360/conv/personagem.c', 'if (!c->tolerante || c->erro || b < a || b - a < 4) return 0;',
                     'return 0;', NULO),
    'sobreposta_estrita': ('port/x360/conv/personagem.c',
                           'if (c->tolerante && limite > x + inicio[j] && limite - (x + inicio[j]) < 0x24) {',
                           'if (0) {', SOBREPOSTA),
    'imagem_estrita': ('port/x360/conv/personagem.c', 'if (!c->tolerante || c->tex_modo == 0 || c->erro) return;',
                       'return;', IMAGEM),
    'imagem_sem_doador': ('port/x360/conv/personagem.c', 'if (oj != 0 && tj == tam && imagem_boa(c, base, oj, tj)) {',
                          'if (0) {', IMAGEM),
    'imagem_efeito_sem_zero': ('port/x360/conv/personagem.c', '                    poe32(c, e + k * 4, 0);\n',
                               '', IMAGEM_EFEITO),
    'imagem_efeito_sem_tamanho': ('port/x360/conv/personagem.c', '                    poe32(c, e + 8 + k * 4, 0);\n',
                                  '', IMAGEM_EFEITO),
    'alias_negado': ('port/x360/conv/conv.c', 'if (!c->tolerante || !c->alias_ok || c->erro ||', 'if (1 ||', EMPRESTADO),
    'alias_sem_troca': ('port/x360/conv/conv.c', 'd[i] = c->buf[ofs + i + 3];', 'd[i] = c->buf[ofs + i];', EMPRESTADO),
}


def exigir(ok, msg):
    if not ok:
        raise ValueError(msg)


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def u16(b, o):
    return struct.unpack_from('<H', b, o)[0]


def compilar(d, nome, trocas=None):
    """O harness da carga (hibrido_carga.c e as receitas) para x86 (-m32, como o 360) e PPC; trocas: {arquivo: texto}."""
    fontes = [RAIZ/'port/x360/headless/teste_hibrido_tolerante.c', RAIZ/'port/x360/src/hibrido_carga.c']
    fontes += [f for f in sorted((RAIZ/'port/x360/conv').glob('*.c')) if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    src = d/f'src-{nome}'
    (src/'conv').mkdir(parents=True, exist_ok=True)
    (src/'src').mkdir(exist_ok=True)
    (src/'headless').mkdir(exist_ok=True)
    for h in (RAIZ/'port/x360/conv').glob('*.h'):
        (src/'conv'/h.name).write_bytes(h.read_bytes())
    for h in (RAIZ/'port/x360/src').glob('hibrido*.h'):
        (src/'src'/h.name).write_bytes(h.read_bytes())
    copias = []
    for f in fontes:
        rel = f.relative_to(RAIZ/'port/x360')
        texto = (trocas or {}).get(str(f.relative_to(RAIZ)), f.read_text())
        destino = src/rel
        destino.write_text(texto)
        copias.append(destino)
    exes = {}
    for alvo, cc in (('x86', ['gcc', '-m32', '-msse2', '-mfpmath=sse']),
                     ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
        exe = d/f'{nome}-{alvo}'
        r = subprocess.run([*cc, '-std=gnu89', '-O2', '-w', '-I'+str(src/'conv'), '-I'+str(src/'src'),
                            *map(str, copias), '-o', str(exe)], capture_output=True, text=True)
        exigir(r.returncode == 0, f'compilação {nome} {alvo}: {r.stderr[-800:]}')
        exes[alvo] = exe
    return exes


def leitores(d):
    """Os leitores reais dos lábios e das câmeras (os mesmos harnesses das dublagens), x86 -m32 e PPC."""
    (d/'malloc_sonda.h').write_text('#undef malloc\n')
    exes = {}
    for nome, fontes in (('labios', ['port/x360/headless/teste_labios_modelo.c', 'src/battle/bobj_a.c']),
                         ('cameras', ['port/x360/headless/teste_cameras_cruas.c', 'src/battle/eft_k.c',
                                      'src/battle/btl_scene.c', 'src/battle/btl_demo_cam.c'])):
        for alvo, cc in (('x86', ['gcc', '-m32', '-msse2', '-mfpmath=sse']),
                         ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char', '-DPORT_BIG_ENDIAN'])):
            exe = d/f'{nome}-{alvo}'
            r = subprocess.run([*cc, '-g', '-DM2CTX', '-DPORT', '-std=gnu89', '-O0', '-ffp-contract=off',
                                '-fno-strict-aliasing', '-ffunction-sections', '-fdata-sections',
                                '-I'+str(RAIZ/'include'), '-include', str(RAIZ/'port/include/port_compat.h'),
                                '-include', str(d/'malloc_sonda.h'), '-Wl,--gc-sections', '-o', str(exe),
                                *[str(RAIZ/f) for f in fontes]], capture_output=True, text=True)
            exigir(r.returncode == 0, f'compilação {nome} {alvo}: {r.stderr[-800:]}')
            exes[nome, alvo] = exe
    return exes


def rodar(exe, alvo, *args):
    cmd = (['qemu-ppc'] if alvo == 'ppc' else [])+[str(exe), *map(str, args)]
    return subprocess.run(cmd, capture_output=True, timeout=600)


def carga(exes, alvo, arq, rel, fmt, saida, aliases=()):
    r = rodar(exes[alvo], alvo, 'carga', arq, rel, fmt, saida, *aliases)
    linhas = [l for l in r.stderr.decode('utf-8', 'replace').splitlines() if l.startswith('híbrido: ')]
    return r.returncode, linhas, (saida.read_bytes() if r.returncode == 0 else None)


# ------------------------------------------------------------------ análise independente da forma

def analisar_modelo(b):
    """file[0] completo do BT3 (252 índices). Devolve (normalizado, palavras, tipos, oráculo dos lábios)."""
    n = u32(b, 0)
    if not (n == 252 or (n == 251 and u32(b, 4) == 0x400)) or len(b) < 0x400:
        return None
    t = list(struct.unpack_from('<254I', b))
    tipos, palavras = {}, set()
    norm = list(t)
    fora = sum(t[i] < t[i-1] for i in range(45, 54))
    if fora:
        # os textos (44..52, u16) que um mod reordenou: cada índice que volta passa a apontar o fim da área, e as
        # entradas de texto continuam cobrindo a mesma área [44, 53)
        exigir(all(t[44] <= t[i] <= t[53] and (t[i]-t[44]) % 2 == 0 for i in range(45, 53)) and
               (t[53]-t[44]) % 2 == 0, 'textos fora de ordem e fora da área')
        for i in range(45, 53):
            if norm[i] < norm[i-1]:
                norm[i] = t[53]
                palavras.add(i*4)
        tipos[TEXTO] = fora
    vifs = vif_sem_end(b, t[3], t[4])
    if vifs:
        tipos[VIF] = len(vifs)
    ini, fim = t[53], min(t[253], len(b))
    semcab = chaves = 0
    campos = set()
    for i in range(53, 253):
        if t[i] == t[i+1]:
            continue
        a = t[i] & ~3
        if a > fim or fim-a < 16:
            semcab += 1
        elif u16(b, a+8) > (fim-a-16)//4:
            chaves += 1
        if a+10 > fim:
            continue
        k = u16(b, a+8)
        campos.add(a+8)
        if not k and a+14 <= fim:
            campos.add(a+12)
        for j in range(2*k):
            if a+16+2*j+2 > fim:
                break
            campos.add(a+16+2*j)
    if semcab:
        tipos[LABIO_SEM] = semcab
    if chaves:
        tipos[LABIO_CHAVES] = chaves
    imagens = {}
    for i in range(1, 53):
        if t[i] < t[i+1] <= len(b):
            imagens.update(texfile_incoerente(b, t[i], t[i+1], 'modelo'))
    if imagens:
        tipos[IMAGEM] = len(imagens)
    oraculo = bytearray(b[ini:])
    for p in campos:
        if p >= ini:
            oraculo[p-ini:p-ini+2] = b[p:p+2][::-1]
    # referência dos recursos anteriores: a área de lábios nula (contagem zero em todos) até o sentinela
    c = bytearray(b[:ini])+bytes(max(len(b), t[253])-ini)
    for i in palavras:
        struct.pack_into('<I', c, i, norm[i//4])
    for pos, v in imagens.items():
        struct.pack_into('<I', c, pos, v)
    for pk, qwc in vifs:
        # o fluxo VIF que continua depois do QWC: a etiqueta ret passa a cobrir até o rodapé END (a receita estrita
        # então aceita), e a palavra da etiqueta tem de sair com o valor original trocado
        struct.pack_into('<I', c, pk, (u32(b, pk) & ~0xFFFF) | qwc)
        palavras.add(pk)
    return bytes(c), palavras, tipos, (ini, bytes(oraculo)), {'alias': [], 'ignorar': []}


def imagem_boa(b, base, ofs, tam, vistos=()):
    """O pacote de imagem de ofs palavras (de base) e tam bytes fecha como a receita estrita exige."""
    p = base+ofs*4
    return (tam >= 0x80 and tam % 16 == 0 and p+tam <= len(b) and (u32(b, p+12) & 0xFFFF) == tam//16-1)


def texfile_incoerente(b, a, z, modo):
    """Arquivo de textura em [a, z) (a análise é independente do conversor): os registros cujo pacote de imagem não
    fecha. modo 'modelo': o ponteiro passa para o de outro registro com o mesmo tamanho que fecha; modo 'efeito':
    deslocamento e tamanho viram 0. Devolve {posição da palavra: valor novo} (o contador de pedaços é o tamanho)."""
    if z-a < 0x48 or u32(b, a+4) != 8 or not 1 <= u32(b, a) <= 64:
        return {}
    n = u32(b, a)
    e0 = a+32
    if e0+n*0x40 > z:
        return {}
    reg = [[(u32(b, e0+i*0x40+4*k), u32(b, e0+i*0x40+8+4*k)) for k in (0, 1)] for i in range(n)]
    novo = {}
    visto = []
    for i in range(n):
        for k in (0, 1):
            ofs, tam = reg[i][k]
            if ofs == 0:
                continue
            repetido = ofs in visto
            visto.append(ofs)
            if repetido or imagem_boa(b, a, ofs, tam):
                continue
            e = e0+i*0x40
            if modo == 'efeito':
                novo[e+4*k] = 0
                novo[e+8+4*k] = 0
                continue
            for j in range(n):
                oj, tj = reg[j][k]
                if j != i and oj and tj == tam and imagem_boa(b, a, oj, tj):
                    novo[e+4*k] = oj
                    break
    return novo


def vif_sem_end(b, a, z):
    """Os pacotes VIF do modelo (entrada 3, [a, z)) cujo rodapé END não está no quadword depois do QWC da etiqueta ret
    mas vem adiante e fecha exatamente com o próximo registro de malha. Devolve [(início do pacote, novo QWC)]."""
    achados = []
    if z-a < 0x74 or z > len(b):
        return achados
    malhas = u32(b, a+0x6C)
    r = a+malhas
    while r+0x40 <= z:
        prox, ultimo, ligado = u32(b, r), u16(b, r+6), u16(b, r+8)
        if ligado:
            pk = r+0x60
            tag = u32(b, pk)
            fp = pk+16+(tag & 0xFFFF)*16
            quad = [u32(b, fp+4*k) for k in range(4)] if fp+16 <= z else None
            ok = False
            if quad is not None:
                if quad[0] == END:
                    ok = True
                elif END in quad:
                    i = quad.index(END)
                    ok = all(v in (0, 0x17000000) for v in quad[:i]) and all(v == 0 for v in quad[i+1:])
            if not ok and (tag >> 28) & 7 == 6:
                q = fp
                while q+16 <= z and [u32(b, q+4*k) for k in range(4)] != [END, 0, 0, 0]:
                    q += 16
                if q+16 <= z and q+16 == r+prox and (q-pk-16)//16 <= 0xFFFF:
                    achados.append((pk, (q-pk-16)//16))
        if ultimo:
            break
        r += prox
    return achados


def analisar_efeitos(b):
    """file[2] do BT3 (6 entradas). Câmeras com início além do pacote, o sentinela compartilhado das técnicas, o pacote
    de técnica nulo, as câmeras sobrepostas e o último recurso de um conjunto que começa no fim do pacote."""
    if len(b) < 0x40 or u32(b, 0) != 6:
        return None
    t = struct.unpack_from('<8I', b)
    c = bytearray(b)
    tipos, palavras = {}, set()
    extra = {'alias': [], 'ignorar': []}
    for k in range(1, 6):
        a, z = t[k], t[k+1]
        if z < a or z-a < 16 or z > len(b):
            continue
        if not any(b[a:z]):
            # pacote todo de zeros: a receita estrita recusa a contagem 0. A cópia normalizada tem um pacote de uma
            # entrada vazia (contagem 1, início 12, fim 12), que ela aceita
            for i, v in ((0, 1), (1, 12), (2, 12)):
                struct.pack_into('<I', c, a+4*i, v)
                palavras.add(a+4*i)
            tipos[NULO] = tipos.get(NULO, 0)+1
            continue
        m = u32(b, a)
        if not 3 <= m <= 256 or z-a < (m+2)*4:
            continue
        e = [None]+[u32(b, a+4*i) for i in range(1, m+2)]
        if (e[1] == e[2] == e[3] == (m+1)*4 and e[4] > e[3] and e[m+1] == z-a and
                all(e[i-1] <= e[i] for i in range(2, m+2))):
            for i in (1, 2, 3):
                struct.pack_into('<I', c, a+4*i, (m+2)*4)
                palavras.add(a+4*i)
            tipos[SENTINELA] = tipos.get(SENTINELA, 0)+1
    p = t[6]
    if p+0x40 <= len(b) and u32(b, p) == 11 and u32(b, p+4) in (0x30, 0x40):
        e = [None]+[u32(b, p+4*i) for i in range(1, 12)]
        x = p+e[8]
        variante = ((u32(b, p+4) == 0x30 and e[10] == e[11] == 0) or
                    (u32(b, p+4) == 0x40 and e[10] == e[11] == e[9]))
        if variante and x+0x40 <= len(b) and u32(b, x) == 4 and u32(b, x+4) == 0x40:
            s = [None]+[u32(b, x+4*j) for j in range(1, 6)]
            fimx = len(b)-x
            for j in (1, 2, 3):
                if s[j] != s[j+1] and (s[j] & ~3) >= fimx:
                    exigir(j == 3 or s[j+1] == s[j+2] or (s[j+1] & ~3) >= fimx,
                           'câmera fora seguida de câmera ativa')
                    for i in (j, j+1):
                        struct.pack_into('<I', c, x+4*i, fimx)
                        palavras.add(x+4*i)
                    tipos[CAMERA] = tipos.get(CAMERA, 0)+1
            if CAMERA in tipos:
                s = [None]+[u32(c, x+4*j) for j in range(1, 6)]
                exigir(all(s[j] <= s[j+1] for j in (1, 2, 3)), 'normalização das câmeras fora de ordem')
            else:
                # câmeras sobrepostas: o início da seguinte cai dentro do cabeçalho (0x24) da câmera j. A cópia
                # normalizada esvazia a seguinte (o início dela passa a ser o fim), e a câmera j cobre o trecho
                for j in (1, 2, 3):
                    if s[j] < s[j+1] < s[j]+0x24 and s[j+1] != s[j+2]:
                        for k in range(j+1, 4):
                            if s[k] != s[k+1] and s[k] < s[j]+0x24:
                                struct.pack_into('<I', c, x+4*k, s[k+1])
                                palavras.add(x+4*k)
                        tipos[SOBREPOSTA] = tipos.get(SOBREPOSTA, 0)+1
                        break
        # o último recurso de um conjunto (as chaves tipo 18) que começa exatamente no fim do pacote: sem cópia
        # estrita possível (o pacote do sentinela e da subentrada seguinte é o mesmo); a referência é a receita estrita
        # com o pacote da subentrada 2 fundido à 1 (os mesmos bytes sem o conjunto), e a cópia que o jogo lê é conferida
        # por uma troca de u32 independente
        s2a, s2b = p+e[2], p+e[3]
        if s2b-s2a >= 0x100 and s2b <= len(b):
            n2 = u32(b, s2a)
            if 2 < n2 <= 0x100 and s2b-s2a >= (n2+2)*4:
                e2 = [None]+[u32(b, s2a+4*i) for i in range(1, n2+2)]
                if (e2[n2] == s2b-s2a and e2[1] == (n2+1)*4 and e2[n2+1] > s2b-s2a+0x114 and
                        s2b+0x114 <= len(b) and all(e2[i-1] <= e2[i] for i in range(2, n2+1))):
                    struct.pack_into('<I', c, p+8, e[3])
                    palavras.add(p+8)
                    extra['ignorar'].append((s2a, s2b))
                    extra['alias'].append((s2a, n2, bytes(b[s2b+i+3-k] for i in range(0, 0x114, 4) for k in range(4))))
                    tipos[EMPRESTADO] = tipos.get(EMPRESTADO, 0)+1
    # os conjuntos de efeitos (subentrada 2 do pacote 6) com imagens que não fecham: tamanho 0
    if p+0x40 <= len(b) and 2 <= u32(b, p) <= 64:
        m6 = u32(b, p)
        s2a, s2b = p+u32(b, p+8), p+u32(b, p+12)
        if s2a < s2b <= len(b) and s2b-s2a > 0x20 and 2 < u32(b, s2a) <= 0x100:
            n2 = u32(b, s2a)
            e2 = [None]+[u32(b, s2a+4*i) for i in range(1, n2+2)]
            imagens = {}
            for i in range(1, n2+1):
                if s2a+e2[i] < s2a+e2[i+1] <= s2b:
                    imagens.update(texfile_incoerente(b, s2a+e2[i], s2a+e2[i+1], 'efeito'))
            if imagens:
                for pos, v in imagens.items():
                    struct.pack_into('<I', c, pos, v)
                tipos[IMAGEM_EFEITO] = len(imagens)//2
    return bytes(c), palavras, tipos, None, extra


def comparar(tol, ref, original, palavras, oraculo, ignorar=()):
    """None se a saída tolerante bate com a referência normalizada; senão a razão."""
    limite = oraculo[0] if oraculo else len(original)
    if len(tol) != len(original):
        return 'tamanho mudou'
    for i in palavras:
        if tol[i:i+4] != original[i:i+4][::-1]:
            return f'palavra normalizada 0x{i:X} sem o valor original trocado'
    for i in range(limite):
        if tol[i] != ref[i] and not any(w <= i < w+4 for w in palavras) and not any(x <= i < y for x, y in ignorar):
            return f'byte 0x{i:X} diferente da receita estrita normalizada'
    if oraculo and tol[limite:] != oraculo[1]:
        i = next(k for k in range(len(oraculo[1])) if tol[limite+k] != oraculo[1][k])
        return f'área de lábios diferente do oráculo em 0x{limite+i:X}'
    return None


def tipos_do_diario(linhas, rel):
    tipos = {}
    for l in linhas:
        m = PARCIAL.match(l)
        exigir(m and m.group(1) == rel, f'linha do diário fora do formato: {l!r}')
        tipos[m.group(2)] = int(m.group(5))
    return tipos


# ------------------------------------------------------------------ verificação de um arquivo

def verificar(exes, d, dados, rel, fmt, ppc, ler=None):
    """Devolve o resultado (dict) ou levanta ValueError com a razão."""
    arq = dados/rel
    original = arq.read_bytes()
    base = d/rel.replace('/', '_')
    analise = (analisar_modelo if fmt == 'personagem' else analisar_efeitos if fmt == 'personagem_efeitos'
               else lambda b: None)(original)
    extra = analise[4] if analise else {'alias': [], 'ignorar': []}
    aliases = [f'{b0}:{i}:{len(v)}' for b0, i, v in extra['alias']]
    rc, linhas, tol = carga(exes, 'x86', arq, rel, fmt, Path(str(base)+'-x86.bin'), aliases)
    if ppc:
        rc2, linhas2, tol2 = carga(exes, 'ppc', arq, rel, fmt, Path(str(base)+'-ppc.bin'), aliases)
        exigir((rc == 0) == (rc2 == 0) and linhas == linhas2 and tol == tol2,
               f'x86 e PPC divergem: {linhas} {linhas2}')
        for b0, i, v in extra['alias']:
            exigir(Path(f'{base}-x86.bin.alias-{b0}-{i}').read_bytes() ==
                   Path(f'{base}-ppc.bin.alias-{b0}-{i}').read_bytes(), 'alias da x86 e da PPC divergem')
    res = dict(rel=rel, formato=fmt, diario=linhas)
    aceita = False
    if analise:
        norm, palavras, tipos, oraculo, extra = analise
        nref = Path(str(base)+'-norm.bin')
        nref.write_bytes(norm)
        r = rodar(exes['x86'], 'x86', 'estrita', nref, rel, fmt, Path(str(base)+'-ref.bin'))
        aceita = r.returncode == 0 and bool(tipos)
        res['analise'] = tipos
    if not aceita:
        exigir(rc != 0, f'carga aceitou o que a análise não delimita: {linhas}')
        res['desfecho'] = 'para'
        res['mensagem'] = linhas[-1] if linhas else ''
        return res
    exigir(rc == 0, f'carga parou num arquivo delimitado: {linhas[-1:]}')
    ref = Path(str(base)+'-ref.bin').read_bytes()
    erro = comparar(tol, ref[:len(original)], original, palavras, oraculo, extra['ignorar'])
    exigir(erro is None, erro or '')
    for b0, i, v in extra['alias']:
        exigir(Path(f'{base}-x86.bin.alias-{b0}-{i}').read_bytes() == v,
               f'alias do pacote 0x{b0:X} entrada {i}: não é a cópia crua do vizinho trocada como u32')
    exigir(tipos_do_diario(linhas, rel) == tipos, f'diário {linhas} contra a análise {tipos}')
    res['desfecho'] = 'carrega'
    if set(tipos) <= {TEXTO, SENTINELA}:
        # nada fica cru: a receita estrita (Conv_Formato, o conversor de PC e o do console) aceita o arquivo como
        # veio e dá os mesmos bytes da carga tolerante (a USA e o BT4 normal não têm essas formas)
        sai = Path(str(base)+'-estrita-direta.bin')
        r = rodar(exes['x86'], 'x86', 'estrita', arq, rel, fmt, sai)
        exigir(r.returncode == 0, f'a receita estrita recusou um arquivo sem pedaço cru ({", ".join(tipos)})')
        exigir(sai.read_bytes() == tol, 'a receita estrita e a carga tolerante divergem num arquivo sem pedaço cru')
        res['estrita'] = 'igual'
    if extra['alias']:
        res['aliases'] = [f'pacote 0x{b0:X} entrada {i}, {len(v)} bytes' for b0, i, v in extra['alias']]
    if ppc and ler:
        res['leitores'] = usar_pedaco(ler, d, original, tol, rel, tipos)
    return res


def usar_pedaco(ler, d, original, tol, rel, tipos):
    """O uso dirigido do pedaço cru: x86 nos dados crus, PPC na saída tolerante; mesma saída, mesma queda."""
    feitos = []
    base = d/rel.replace('/', '_')
    if LABIO_SEM in tipos or LABIO_CHAVES in tipos:
        cru, conv = Path(str(base)+'-labios-cru.bin'), Path(str(base)+'-labios-tol.bin')
        cru.write_bytes(original)
        conv.write_bytes(tol)
        rx = rodar(ler['labios', 'x86'], 'x86', cru, '--guarda')
        rp = rodar(ler['labios', 'ppc'], 'ppc', conv, '--guarda')
        exigir(rx.returncode == rp.returncode and rx.stdout == rp.stdout,
               f'leitor dos lábios: x86 cru rc {rx.returncode} e PPC tolerante rc {rp.returncode} diferentes')
        ultima = rx.stdout.decode().strip().splitlines()[-1] if rx.stdout.strip() else ''
        feitos.append(f'lábios: {ultima if rx.returncode else "sem queda"} nas duas')
    if CAMERA in tipos or SOBREPOSTA in tipos:
        p = u32(original, 24)
        x = p+u32(original, p+32)
        for j in (1, 2, 3):
            if u32(original, x+4*j) == u32(original, x+4*j+4):
                continue
            for gerente in (0, 1):
                cru, conv = Path(f'{base}-cam{j}{gerente}-cru.bin'), Path(f'{base}-cam{j}{gerente}-tol.bin')
                cru.write_bytes(original[p:])
                conv.write_bytes(tol[p:])
                rx = rodar(ler['cameras', 'x86'], 'x86', cru, j, gerente)
                rp = rodar(ler['cameras', 'ppc'], 'ppc', conv, j, gerente)
                exigir(rx.returncode == rp.returncode and rx.stdout == rp.stdout,
                       f'leitor da câmera {j}/{gerente}: x86 cru e PPC tolerante diferentes')
            fim = rx.stdout.decode().strip().splitlines()[-1]
            feitos.append(f'câmera {j}: {fim[:40]} nas duas, dois gerenciadores')
    return feitos


def alvo_da_cauda(resultados):
    """Um arquivo de lábios com chaves fora da área que carrega com bytes crus (a cauda depois do sentinela)."""
    for r in resultados:
        if r['desfecho'] != 'carrega' or LABIO_CHAVES not in r.get('analise', {}):
            continue
        for l in r['diario']:
            m = PARCIAL.match(l)
            if m and m.group(2) == LABIO_CHAVES and int(m.group(3)) > 0:
                return r
    return None


def cauda_nao_nula(exes, d, dados, alvo):
    """A cauda do lábio só fica crua se for nula: com um byte não nulo logo depois do sentinela, a carga tem de parar.
    Devolve None se parou (certo) ou a razão se aceitou. O arquivo sem o byte estragado já carrega (verificar)."""
    original = bytearray((dados/alvo['rel']).read_bytes())
    fim = u32(original, 253*4)
    exigir(fim < len(original) and not any(original[fim:]), f'{alvo["rel"]}: sem cauda nula depois do sentinela')
    original[fim] = 1
    arq = d/'cauda-estragada.bin'
    arq.write_bytes(bytes(original))
    rc, linhas, _ = carga(exes, 'x86', arq, alvo['rel'], alvo['formato'], d/'cauda-estragada-saida.bin')
    if rc == 0:
        return f'aceitou a cauda não nula: {linhas}'
    return None


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--dados', type=Path, required=True)
    ap.add_argument('--lista', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    ap.add_argument('--controles', type=int, default=10, help='aceitos por família também na PPC')
    a = ap.parse_args()
    d = a.trabalho.resolve()
    exigir(not d.is_relative_to(RAIZ), 'trabalho dentro do repositório')
    d.mkdir(parents=True)
    casos = []
    for linha in a.lista.read_text().splitlines()[1:]:
        rel, _, fmt, rc = linha.split('\t')[:4]
        casos.append((rel, fmt, int(rc)))
    exes = compilar(d, 'produto')
    ler = leitores(d) if a.ppc else None
    resultados = []
    for rel, fmt, rc in casos:
        if rc == 1:
            continue
        r = verificar(exes, d, a.dados, rel, fmt, a.ppc, ler)
        resultados.append(r)
        print(f"{rel} {fmt}: {r['desfecho']}; "+('; '.join(r['diario']) if r['desfecho'] == 'carrega'
                                                    else r['mensagem'])+
              (''.join(f'; {x}' for x in r.get('leitores', []))), flush=True)
    # controles: aceitos pela receita, a carga tolerante igual à estrita e sem pedaço cru
    n = {f: 0 for f in FAMILIAS}
    for rel, fmt, rc in casos:
        if rc != 1 or fmt not in FAMILIAS:
            continue
        arq = a.dados/rel
        base = d/('controle-'+rel.replace('/', '_'))
        alvos = ['x86']+(['ppc'] if a.ppc and n[fmt] < a.controles else [])
        rodar(exes['x86'], 'x86', 'estrita', arq, rel, fmt, Path(str(base)+'-ref.bin')).check_returncode()
        ref = Path(str(base)+'-ref.bin').read_bytes()
        for alvo in alvos:
            r, linhas, tol = carga(exes, alvo, arq, rel, fmt, Path(f'{base}-{alvo}.bin'))
            exigir(r == 0 and not linhas and tol == ref, f'controle {rel} {alvo}: {linhas}')
        n[fmt] += 1
        os.remove(Path(str(base)+'-ref.bin'))
        for alvo in alvos:
            os.remove(Path(f'{base}-{alvo}.bin'))
    print('controles iguais à receita estrita, sem pedaço cru: '+
          ', '.join(f'{f} {k}' for f, k in n.items())+(f' (até {a.controles} por família também na PPC)'
                                                         if a.ppc else ''), flush=True)
    (d/'resultados.json').write_text(json.dumps(resultados, ensure_ascii=False, indent=1)+'\n')
    alvo = alvo_da_cauda(resultados)
    if alvo:
        exigir(cauda_nao_nula(exes, d, a.dados, alvo) is None, f'cauda não nula aceita em {alvo["rel"]}')
        print(f"cauda do lábio não nula (um byte depois do sentinela de {alvo['rel']}): a carga para", flush=True)
    else:
        print('cauda do lábio: nenhum arquivo com chaves fora da área e cauda crua nesta lista', flush=True)
    # verificador visto falhando
    for nome, (arquivo, de, para, tipo) in MUTANTES.items():
        texto = (RAIZ/arquivo).read_text()
        if nome == 'cauda_nao_nula_aceita':
            exigir(texto.count(de) == 1, f'mutante {nome} sem alvo único')
            alvo = alvo_da_cauda(resultados)
            if alvo is None:
                print(f'mutante {nome}: nenhum arquivo com {tipo} e cauda crua nesta lista', flush=True)
                continue
            mexes = compilar(d, nome, {arquivo: texto.replace(de, para)})
            (d/nome).mkdir()
            exigir(cauda_nao_nula(mexes, d/nome, a.dados, alvo) is not None,
                   f'mutante {nome} aceitou a cauda não nula de {alvo["rel"]}')
            print(f'mutante {nome}: aceitou a cauda não nula de {alvo["rel"]} e o teste acusou', flush=True)
            continue
        exigir(texto.count(de) == 1, f'mutante {nome} sem alvo único')
        alvos = [r for r in resultados if r['desfecho'] == 'carrega' and (tipo is None or tipo in r['analise'])]
        if not alvos:
            print(f'mutante {nome}: nenhum arquivo com {tipo} nesta lista', flush=True)
            continue
        mexes = compilar(d, nome, {arquivo: texto.replace(de, para)})
        (d/nome).mkdir()
        recusas = []
        for alvo in alvos:
            try:
                verificar(mexes, d/nome, a.dados, alvo['rel'], alvo['formato'], False)
            except ValueError as e:
                recusas.append(f"{alvo['rel']} ({str(e)[:90]})")
        # um mutante pode não mudar um arquivo (a contagem de um lábio coberta pelas chaves do anterior), mas
        # tem de ser recusado em algum arquivo do tipo que ele estraga
        exigir(recusas, f'mutante {nome} passou nos {len(alvos)} arquivos com {tipo}')
        print(f'mutante {nome}: recusado em {len(recusas)} de {len(alvos)}, o primeiro {recusas[0]}', flush=True)
    alvo = next((r for r in resultados if r['desfecho'] == 'carrega'), None)
    if alvo:
        original = (a.dados/alvo['rel']).read_bytes()
        base = d/alvo['rel'].replace('/', '_')
        tol = bytearray(Path(str(base)+'-x86.bin').read_bytes())
        ref = Path(str(base)+'-ref.bin').read_bytes()[:len(original)]
        norm, palavras, _, oraculo, extra = (analisar_modelo if alvo['formato'] == 'personagem'
                                             else analisar_efeitos)(original)
        exigir(comparar(bytes(tol), ref, original, palavras, oraculo, extra['ignorar']) is None,
               'comparação de base falhou')
        for i in (len(tol)//3, len(tol)-1):
            ruim = bytearray(tol)
            ruim[i] ^= 0x40
            exigir(comparar(bytes(ruim), ref, original, palavras, oraculo, extra['ignorar']) is not None,
                   f'comparador aceitou a saída adulterada em 0x{i:X}')
        print(f"comparador recusou duas saídas adulteradas de {alvo['rel']}", flush=True)
    c = sum(r['desfecho'] == 'carrega' for r in resultados)
    print(f'tudo certo: {len(resultados)} recusados pela receita estrita; {c} carregam com o pedaço cru '
          f'delimitado, {len(resultados)-c} continuam parando', flush=True)


if __name__ == '__main__':
    main()
