#!/usr/bin/env python3
"""Censo das receitas B14 Rev2 inglesas, sem publicar conversão parcial.

Percorre os quatro volumes e registra também vazios e formatos sem receita.
Saída 1 indica recursos pendentes. Não inicia o jogo nem escreve nos dados.
"""
import argparse
import collections
import ctypes
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_sonda_formatos import MENUS, sem_cauda

RAIZ = Path(__file__).resolve().parents[3]
CONTAGENS = (50503, 3400, 32775, 30000)
RESERVAS_METADATA = frozenset((911, 912, 913, 914, 981, 982, 983, 984, 985))
IDENTIDADE = {
    'disc/SLUS_219.78': '6c38c69f17e852ce9146b0576afbcd45ebe13208921c06e088b712c01dd84d3a',
    'disc/BIN/DBZP.BIN': '0562c337d27adbb141030ddd616326118b181cee381a512351bc4421b8a35707',
    'disc/BIN/DBZ4.BIN': '80471637383e6c6a00a222a5808b5ee241e286b60bcce5b47cdddb8ebf4e5bd6',
}


def identificar(dados):
    perfil = json.loads((dados/'native-disc.json').read_text())
    if any(perfil.get(k) != v for k, v in {
            'schema': 1, 'game': 'bt4', 'revision': 'b14-rev2', 'language': 'en',
            'volumes': list(CONTAGENS)}.items()):
        raise ValueError('revisão BT4 incompatível: exige B14 Rev2 inglês')
    for rel, esperado in IDENTIDADE.items():
        if hashlib.sha256((dados/rel).read_bytes()).hexdigest() != esperado:
            raise ValueError('identidade B14 Rev2 incompatível: '+rel)
    for volume, n in enumerate(CONTAGENS):
        pasta = dados/f'pzs4us{volume}'
        nomes = {p.name for p in pasta.iterdir()}
        if nomes != {f'{i:05d}.bin' for i in range(n)}:
            raise ValueError('volume incompleto ou com entradas extras: '+pasta.name)
    return trajes_da_tabela((dados/'pzs4us1/00003.bin').read_bytes())


def trajes_da_tabela(tabela):
    ofs, = struct.unpack_from('<I', tabela, 4)
    if ofs % 4 or ofs < 8 or ofs+250*60 > len(tabela):
        raise ValueError('tabela de trajes fora do arquivo')
    trajes = [struct.unpack_from('<H', tabela, ofs+c*60+40)[0] for c in range(250)]
    if any(n > 16 for n in trajes):
        raise ValueError('tabela de trajes incompatível')
    return trajes


def receita(volume, indice, fim_modelos):
    if volume == 0 and 50002 <= indice < 50502:
        return 'bt4_som'
    if volume == 1:
        comuns = {1: 'bt4_comum1', 2: 'comum2', 3: 'comum3', 4: 'comum4',
                  5: 'hud', 6: 'hud', 329: 'bt4_som', 330: 'bt4_som',
                  960: 'bt4_folha_bpe', 961: 'bt4_folha_bpe', 962: 'bt4_folha_bpe',
                  # Iguais aos da USA, com leitores iguais: sons 0x14C/0x14D e a tabela de três seções vazias.
                  331: 'bt4_som', 332: 'bt4_som', 462: 'menu_pacote',
                  452: 'bt4_menu_evolution', 459: 'bt4_menu_dc',
                  **{i: 'bt4_menu_bracket' for i in range(454, 459)},
                  448: 'bt4_menu_duelo', 453: 'bt4_menu_opcoes', 461: 'bt4_menu_treino_telas',
                  # Torneio, Ultimate Battle, História, Referência, Shenlong e os BPE inteiros do Sim Dragon e do
                  # Disc Fusion: leitores B14 conferidos no MIPS (comentários em menus_iso.c e nas telas).
                  450: 'bt4_menu_torneio', 451: 'bt4_menu_ub', 460: 'bt4_menu_historia', 463: 'bt4_menu_ref',
                  472: 'bt4_menu_desejo', 474: 'bt4_menu_sim_dia', 475: 'bt4_menu_ranking', 476: 'bt4_menu_cursos'}
        if indice in comuns:
            return comuns[indice]
        if 7 <= indice < 12:
            return 'bt4_menu_fundo_historia'
        rel = f'pzs4us1/{indice:05d}.bin'
        if rel in MENUS:
            return MENUS[rel][2]
        # Roteiros de evento (GSCF): a base 0x1FF é a mesma do BT3 em todos os leitores; os textos que
        # vinham depois mudaram para 0x26F (SLUS 0x25AA78), então a faixa vai até 621.
        if 510 <= indice < 622:
            return 'bt4_roteiro_luta'
        # BTL_FILE_OBJECT: modelos extras dos golpes, dragões e esferas (0xD1C + n, SLUS 0x1F3160, 0x1F32E8 e
        # 0x1F3908, iguais ao BT3). No B14 eles seguem o modelo B14, como os lutadores.
        if 3355 <= indice < 3399:
            return 'bt4_personagem'
        # Falas da luta (BtlScriptCmd_LoadText e LoadFile8, SLUS 0x25AA38..): os textos usam só 0x26F (0x231 e
        # 0x263 no BT3) e as bocas 0x2DE e 0x34E (0x295 e 0x2C7), até 0x3BD; a boca B14 admite tabelas curtas.
        if 622 <= indice < 733:
            return 'textos_luta'
        if 733 <= indice < 957:
            return 'bt4_labio_luta'
        # Imagens de estágio: os quatro leitores do DBZP.BIN B14 somam 0x6B9 ao estágio (0x39D no BT3).
        if 1720 <= indice < 1819:
            return 'bt4_menu_fundo'
        # Filmes de transição de cenário: no B14 o BtlLoad_StepStageChange (SLUS 0x1274A0) chama 0x240940, que
        # devolve 0x1BB + um byte de tipo (no BT3, 0x1BF fixo); seis filmes, 442..447, receita da USA.
        if 442 <= indice < 448:
            return 'transicao'
        # 479..509: 31 pacotes de três seções vazias, byte a byte iguais ao 462 (e aos 64 bytes do 462 da USA, que a
        # receita USA trata como menu_pacote). Nenhum leitor achado no SLUS nem no DBZP (baseFile + 0x1F..0x3D não é
        # pedido); a receita só troca a tabela, como a USA faz com os mesmos bytes.
        if 479 <= indice < 510:
            return 'menu_pacote'
        # Sagas da História: baseFile 0x1C1 + 0x10 + saga, cargas iguais ao BT3 (DBZP 0x338380, 0x33AED8, 0x340E08).
        if 464 <= indice < 472:
            return 'bt4_menu_saga'
        # Torneio: imagens 0x3C4 e fundos 0x3C9, leitores iguais ao BT3 (SLUS 0x18CAAC, DBZP 0x35E860...).
        if 963 <= indice < 968:
            return 'bt4_menu_imagem'
        if 968 <= indice < 973:
            return 'bt4_menu_tourbg'
        # Retratos: os 26 leitores do DBZP.BIN B14 somam 0x71C ao personagem (0x2F9 no BT3), 250 personagens.
        # História: imageBase de 0x3CE a 0x3FA, igual ao BT3 (0x3388D8). Id começa em 1.
        if 1819 <= indice < 2069 or 973 <= indice < 1021:
            return 'bt4_menu_imagem'
        # Train_UpdateImage (DBZP.BIN 0x35CE88, igual ao BT3): página + 0x402, id começa em 1.
        if 1025 <= indice < 1423:
            return 'bt4_menu_treino'
        # BTL_STAGE_MODEL e BTL_STAGE_BANK em battle_load.c, id começa em 1.
        if 1423 <= indice < 1522:
            return 'bt4_som'
        if 1522 <= indice < 1621:
            return 'bt4_cenario'
        # Variantes dos cenários: o carregador (SLUS 0x127354 e 0x127FA8) escolhe estágio + 0x656 ou + 0x5F3
        # (0x198 e 0x171 no BT3, só os imediatos trocados); 99 posições, mesma receita.
        if 1621 <= indice < 1720:
            return 'bt4_cenario'
    if volume == 2:
        if 0 <= indice < 500:
            return 'rosto'
        # ChrView: SLUS B14 0x26BF1C..0x26BF48, 0xF3C + personagem,
        # File_LoadSync e instalação em obj+0x754, sem BPE.
        if 500 <= indice < 750:
            return 'bt4_pose'
        if indice in RESERVAS_METADATA:
            # Quatro marcadores 161..164 e cinco posições 231..235 sem
            # traje no perfil. O ADX de reserva não vira rosto de lutador.
            return 'bt4_reserva_metadados'
        if 750 <= indice < 1000:
            return 'bt4_metadados'
        if 1000 <= indice < 1250:
            return 'bt4_texto'
        if 1250 <= indice < 1750:
            return 'bt4_labios'
        if 1750 <= indice < 2000:
            return 'bt4_personagem_anim'
        if 2000 <= indice < 2250:
            return 'bt4_personagem_efeitos'
        if 2250 <= indice < fim_modelos:
            return 'bt4_personagem'
    return None


class Conversor:
    def __init__(self, biblioteca):
        self.lib = ctypes.CDLL(str(biblioteca.resolve()))
        self.fn = self.lib.Conv_Formato
        self.fn.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p,
                            ctypes.c_ulong, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int]
        self.fn.restype = ctypes.c_int

    @staticmethod
    def dividir(bruto, formato):
        """(corpo, cauda): o corpo é o que a receita converte; a cauda (zeros do último setor) fica como está. O
        manifesto do BT4 modificado guarda o tamanho do corpo para a conversão na carga (imagem_bt4.py)."""
        bruto = bytes(bruto)
        if not bruto or len(bruto) % 2048:
            raise ValueError('recurso sem tamanho inteiro em setores')
        # As páginas do Treino seguem a USA: o contêiner é o arquivo inteiro e a sobra do fluxo BPE vira bytes.
        if formato in {'rosto', 'bt4_texto', 'bt4_adx', 'bt4_vazio', 'bt4_labios', 'bt4_folha_bpe', 'bt4_menu_treino', 'bt4_menu_imagem', 'bt4_menu_fundo', 'bt4_menu_tourbg', 'bt4_menu_saga', 'bt4_roteiro_luta', 'bt4_pose', 'bt4_pose_vistas', 'bt4_personagem', 'bt4_metadados', 'bt4_menu_bracket', 'bt4_menu_sim_dia', 'bt4_menu_ranking', 'bt4_menu_cursos', 'bt4_menu_fundo_historia'}:
            corpo, cauda = bruto, b''
        else:
            # As receitas completas de menu preservam os próprios tamanhos.
            tabela = 'menu_bpe' if formato == 'bt4_menu_cartao' else formato
            # As receitas de teste usam o mesmo tratamento de corpo e cauda da receita base.
            if tabela.endswith('_teste'):
                tabela = tabela[:-len('_teste')]
            if tabela == 'bt4_cenario_reparo_diag':
                tabela = 'bt4_cenario'
            corpo, cauda = sem_cauda(bruto, tabela)
        return corpo, cauda

    def converter(self, bruto, formato, rel):
        corpo, cauda = self.dividir(bruto, formato)
        buf = ctypes.create_string_buffer(corpo)
        marcas = ctypes.create_string_buffer(len(corpo))
        msg = ctypes.create_string_buffer(512)
        rc = self.fn(formato.encode(), rel.encode(), buf, len(corpo), marcas, msg, len(msg))
        if rc != 1:
            raise ValueError(msg.value.decode('utf-8', errors='replace') or 'formato sem conversor')
        if b'\0' in marcas.raw[:len(corpo)]:
            raise ValueError('cobertura incompleta do conversor')
        return buf.raw[:len(corpo)]+cauda, marcas.raw[:len(corpo)]+bytes([1])*len(cauda)

    def icones360(self, dados):
        """Troca a arte dos botões do PS2 pela do Xbox no pzs4us1/00004.bin já convertido (big-endian), com a
        mesma Conv_Icones360 e a mesma arte do BT3. Devolve os bytes novos, do mesmo tamanho; recusa com
        ValueError (e sem devolver nada) se a folha não for a esperada."""
        buf = ctypes.create_string_buffer(bytes(dados), len(dados))
        msg = ctypes.create_string_buffer(512)
        fn = self.lib.Conv_Icones360Padrao
        fn.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_char_p]
        fn.restype = ctypes.c_int
        if fn(buf, len(dados), msg) != 1:
            raise ValueError(msg.value.decode('utf-8', errors='replace') or 'ícones 360 recusados')
        return buf.raw[:len(dados)]


# Sem leitor no SLUS nem no DBZP do BT3 e do B14 (levantamento de 08/11): copiados crus, como a USA faz com o
# arquivo 0 e com o roteiro do modo online (decisão do Lucas, 08/11). Cada um conferido pelo SHA-256, para que outro
# conteúdo no mesmo índice volte a ser pendência.
SEM_LEITOR = {
    'pzs4us0/00000.bin': 'arquivo 0 do AFS, igual ao da USA',
    'pzs4us1/00000.bin': 'arquivo 0 do AFS, igual ao da USA',
    'pzs4us0/35251.bin': 'corpo ADX com cabeçalho zerado',
    'pzs4us0/35358.bin': 'corpo ADX com cabeçalho zerado',
    'pzs4us1/00478.bin': 'roteiro do modo online, sem leitor também na USA',
}
SEM_LEITOR_SHA256 = {
    'pzs4us0/00000.bin': '771d3d76632fa8287aee0a54b8e27855b0300fb860325cc44374c087ba3337f4',
    'pzs4us1/00000.bin': '771d3d76632fa8287aee0a54b8e27855b0300fb860325cc44374c087ba3337f4',
    'pzs4us0/35251.bin': 'dd3d3fd8f1c97b9f50593e6c1b489f978b9f5a908b1e2b49e830fe6bf35bd3c2',
    'pzs4us0/35358.bin': '573f2c76e165f0ec296fe0adb1188b0b30c177a1a3909b20181804b59bbfef93',
    'pzs4us1/00478.bin': '7e45773ff77ce6ce711ea0b464f0037601da9a051812b1eef2b24d71b3ef780b',
}


def _recurso(bruto, formato, rel, conversor):
    """Devolve (formato, estado, motivo, bytes): os bytes convertidos só existem em 'convertido'."""
    if not bruto:
        return 'vazio', 'vazio', '', bruto
    if rel in SEM_LEITOR:
        esperado = SEM_LEITOR_SHA256.get(rel)
        if hashlib.sha256(bruto).hexdigest() != esperado:
            return '-', 'sem_receita', 'conteúdo diferente do copiado cru sem leitor', None
        return 'bt4_cru', 'cru', SEM_LEITOR[rel], bruto
    if not any(bruto):
        formato = 'bt4_vazio'
    elif bruto[:2] == b'\x80\x00':
        formato = 'bt4_adx'
    if formato is None:
        return '-', 'sem_receita', 'sem receita provada', None
    try:
        convertido, _ = conversor.converter(bruto, formato, rel)
    except ValueError as erro:
        return formato, 'recusado', str(erro).replace(chr(9), ' '), None
    return formato, 'convertido', '', convertido


def conferir_recurso(bruto, formato, rel, conversor):
    return _recurso(bruto, formato, rel, conversor)[:3]


def _lerdir(dados):
    return lambda rel: (dados/rel).read_bytes()


def parametros_contexto_efeitos(dados, indice):
    return _parametros_efeitos(_lerdir(dados), indice)


def _parametros_efeitos(ler, indice):
    """Parâmetros que EftShot_BuildParam usa para escolher as classes de efeitos.

    O índice é o do arquivo de efeitos (2000 + personagem). A tabela de
    metadados é validada pela sua receita antes de servir de contexto.
    """
    if not 2000 <= indice < 2250:
        raise ValueError('efeitos fora do catálogo de personagens')
    meta = ler(f'pzs4us2/{750 + indice - 2000:05}.bin')
    if len(meta) < 20 or struct.unpack_from('<I', meta)[0] != 3:
        raise ValueError('metadados de contexto sem três seções')
    ini, fim = struct.unpack_from('<II', meta, 8)
    if fim < ini or fim - ini != 0x30d0 or fim > len(meta):
        raise ValueError('metadados de contexto sem parâmetros completos')
    parametros = meta[ini:fim]
    tipos = parametros[0x29d0+0x138:0x29d0+0x13b] + parametros[0x2c50+0x60:0x2c50+0x62]
    if any(tipo not in (*range(10), 255) for tipo in tipos):
        raise ValueError('tipo de efeito fora da tabela de classes MIPS')
    return parametros


def mascara_cameras(dados, indice):
    return _mascara_cameras(_lerdir(dados), indice)


def _mascara_cameras(ler, indice):
    p = _parametros_efeitos(ler, indice)
    tipos = p[0x29d0+0x138:0x29d0+0x13b]
    return sum(1 << i for i, tipo in enumerate(tipos) if tipo in (2, 9))


def conferir_efeitos_contextuais(dados, indice, bruto, rel, conversor):
    return _efeitos_contextuais(_lerdir(dados), indice, bruto, rel, conversor)[:3]


def _efeitos_contextuais(ler, indice, bruto, rel, conversor):
    resultado = _recurso(bruto, 'bt4_personagem_efeitos', rel, conversor)
    if resultado[1] != 'recusado':
        return resultado
    try:
        if _mascara_cameras(ler, indice) == 2:
            meta_rel = f'pzs4us2/{750 + indice - 2000:05}.bin'
            conversor.converter(ler(meta_rel), 'bt4_metadados', meta_rel)
            contextual = _recurso(bruto, 'bt4_efeitos_camera2', rel, conversor)
            if contextual[1] == 'convertido':
                return contextual
        parametros = _parametros_efeitos(ler, indice)
        if parametros[0x2c50+0x61] == 255:
            meta_rel = f'pzs4us2/{750 + indice - 2000:05}.bin'
            conversor.converter(ler(meta_rel), 'bt4_metadados', meta_rel)
            return _recurso(bruto, 'bt4_efeitos_habilidade2_vazia', rel, conversor)
    except (OSError, ValueError) as erro:
        return resultado[0], 'recusado', 'metadados de contexto: '+str(erro), None
    return resultado


def fim_dos_modelos(trajes):
    return 2250+2*sum(trajes)


# Receitas de TESTE (nunca release) tentadas, em ordem, quando a base recusa; o estado final é 'teste'.
RECEITAS_TESTE = {
    'bt4_cenario': ('bt4_cenario_teste', 'bt4_cenario_rebase_teste'),
    'bt4_cenario_rebase': ('bt4_cenario_teste', 'bt4_cenario_rebase_teste'),
    'bt4_personagem_efeitos': ('bt4_personagem_efeitos_teste',),
}


# As cinco entradas cujas receitas _teste viram normais na 1.2.0 (decisão 40, nota de 15/11): as arenas 11 e 46
# (normais e divididas) e a câmera da técnica 4 do Broly SSJ3. Lista explícita pelo caminho: a imagem já é presa
# à B14 Rev2 inglesa pela IDENTIDADE (SHA-256 do SLUS e dos dois BIN), então o caminho fixa o conteúdo.
# Qualquer outra recusa da base continua recusando a imagem.
LIBERADAS_TESTE = frozenset((
    'pzs4us1/01533.bin', 'pzs4us1/01568.bin', 'pzs4us1/01632.bin', 'pzs4us1/01667.bin',
    'pzs4us2/02209.bin',
))


def _tentar_teste(bruto, formato, rel, conversor, original, normal=False):
    """Tenta as receitas _teste. Só uma que converteu vale; com normal=True (a entrada liberada, fora do modo
    teste) o estado final é 'convertido'."""
    for nome in RECEITAS_TESTE.get(formato, ()):
        resultado = _recurso(bruto, nome, rel, conversor)
        if resultado[1] == 'convertido':
            return resultado[0], 'convertido' if normal else 'teste', '', resultado[3]
    return original


def _recusada(bruto, formato, rel, conversor, resultado, teste, liberadas):
    if liberadas is None:
        liberadas = LIBERADAS_TESTE
    if resultado[1] != 'recusado':
        return resultado
    if teste:
        return _tentar_teste(bruto, formato, rel, conversor, resultado)
    if rel in liberadas:
        return _tentar_teste(bruto, formato, rel, conversor, resultado, normal=True)
    return resultado


def decidir_entrada(ler, volume, indice, fim_modelos, conversor, teste=False, liberadas=None):
    """Decide a entrada: (formato, estado, motivo, bytes convertidos ou None).

    Fora do modo teste, só as entradas de LIBERADAS_TESTE passam pela receita _teste e voltam 'convertido'.
    Com teste=True, uma entrada recusada de bt4_cenario, bt4_cenario_rebase ou bt4_personagem_efeitos tenta as
    receitas _teste e, se converter, volta em estado 'teste' com os bytes. O censo nunca passa teste=True.

    `ler(rel)` devolve os bytes originais de qualquer entrada (o contexto dos efeitos lê metadados de
    outra). Em cru e vazio os bytes são os originais; em recusado e sem_receita, None. A ordem das
    chamadas ao conversor é a do censo, pois a biblioteca C pode guardar estado global.
    """
    rel = f'pzs4us{volume}/{indice:05d}.bin'
    bruto = ler(rel)
    formato = receita(volume, indice, fim_modelos)
    if formato == 'bt4_personagem_efeitos':
        resultado = _efeitos_contextuais(ler, indice, bruto, rel, conversor)
        return _recusada(bruto, formato, rel, conversor, resultado, teste, liberadas)
    resultado = _recurso(bruto, formato, rel, conversor)
    if resultado[0] in {'bt4_cenario', 'bt4_pose'} and resultado[1] == 'recusado':
        alternativa = 'bt4_cenario_rebase' if resultado[0] == 'bt4_cenario' else 'bt4_pose_vistas'
        normal = _recurso(bruto, alternativa, rel, conversor)
        if normal[1] == 'convertido':
            return normal
    return _recusada(bruto, formato, rel, conversor, resultado, teste, liberadas)


def construir(biblioteca):
    fontes = sorted(p for p in (RAIZ/'port/x360/conv').glob('*.c')
                    if p.stem not in {'conv_jogo', 'conv_tool'})
    subprocess.run(['gcc', '-shared', '-fPIC', '-std=c89', '-O2', '-Wall',
                    '-o', str(biblioteca), *map(str, fontes)], check=True)


def executar(dados, saida, conversor):
    trajes = identificar(dados)
    fim_modelos = fim_dos_modelos(trajes)
    ler = _lerdir(dados)
    contagem = collections.Counter()
    total = 0
    saida.mkdir(parents=True, exist_ok=True)
    if any(saida.iterdir()):
        raise ValueError('saída do censo deve estar vazia')
    with (saida/'recursos.tsv').open('w') as tabela, (saida/'recusados.tsv').open('w') as recusados:
        tabela.write('caminho\tformato\tbytes\testado\n')
        recusados.write('caminho\tformato\tmotivo\n')
        for volume, n in enumerate(CONTAGENS):
            for indice in range(n):
                rel = f'pzs4us{volume}/{indice:05d}.bin'
                formato, estado, motivo, _ = decidir_entrada(ler, volume, indice, fim_modelos, conversor)
                tamanho = (dados/rel).stat().st_size
                total += tamanho
                if motivo:
                    recusados.write(f'{rel}\t{formato}\t{motivo}\n')
                tabela.write(f'{rel}\t{formato or "-"}\t{tamanho}\t{estado}\n')
                contagem[(formato or '-', estado)] += 1
            print(f'volume {volume}: {n} entradas examinadas', flush=True)
    resumo = dict(entradas=sum(CONTAGENS), bytes=total, trajes=sum(trajes),
                  modelos=2*sum(trajes), personagens=250, cenarios=99,
                  estados=[dict(formato=f, estado=e, quantidade=n)
                           for (f, e), n in sorted(contagem.items())])
    (saida/'resumo.json').write_text(json.dumps(resumo, ensure_ascii=False, indent=2)+'\n')
    pendentes = sum(n for (f, e), n in contagem.items() if e in {'recusado', 'sem_receita'})
    print(f'CENSO: {sum(CONTAGENS)} entradas; {pendentes} pendentes; sem aceite de execução', flush=True)
    return int(bool(pendentes))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('saida', type=Path)
    a = p.parse_args()
    # Identidade é conferida antes de compilar ou criar a saída.
    identificar(a.dados)
    with tempfile.TemporaryDirectory(prefix='bt4-censo-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        return executar(a.dados, a.saida, Conversor(lib))


if __name__ == '__main__':
    raise SystemExit(main())
