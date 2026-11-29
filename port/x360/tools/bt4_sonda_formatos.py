#!/usr/bin/env python3
"""Sonda explícita dos formatos extraídos do BT4, sem empacotar ou mudar o disco.

Uso: bt4_sonda_formatos.py DADOS MODS RECEITA CONV_TOOL
Receita: caminho relativo, tabulação, formato. Tabela externa ou contêiner BPE.
As saídas mantêm o tamanho em setores; erro não inclui o arquivo em convertidos.txt.
"""
from pathlib import Path, PurePosixPath
import struct
import subprocess
import sys
import tempfile


FORMATOS = {'bt4_personagem_anim', 'bt4_efeitos_habilidade2_vazia', 'bt4_cenario_rebase', 'bt4_efeitos_camera2', 'bt4_menu_torneio', 'bt4_menu_ub', 'bt4_menu_historia', 'bt4_menu_ref', 'bt4_menu_desejo',
            'bt4_menu_sim_dia', 'bt4_menu_ranking', 'bt4_menu_cursos', 'bt4_menu_evolution', 'bt4_menu_bracket', 'bt4_menu_dc', 'bt4_menu_duelo', 'bt4_menu_opcoes', 'bt4_menu_treino_telas', 'bt4_menu_fundo_historia', 'bt4_reserva_metadados', 'bt4_pose', 'bt4_pose_vistas', 'bt4_labio_luta', 'bt4_roteiro_luta', 'bt4_adx', 'bt4_vazio', 'bt4_metadados', 'bt4_labios', 'bt4_texto', 'bt4_personagem', 'bt4_personagem_efeitos', 'bt4_comum1', 'comum2', 'comum3', 'comum4', 'hud', 'bt4_som', 'bt4_folha_bpe',
            'bt4_cenario', 'personagem', 'personagem_anim', 'personagem_efeitos', 'cenario', 'menu_pacote',
            'menu_bpe', 'folha_bpe'}

# Os leitores são os mesmos do BT3: BootCard_Init/FirstRun_Main,
# Title_Init/MainMenu_Init e McFlow_Init. Cada receita inclui o conteúdo BPE.
# O menu principal B14 tem formato próprio; nenhuma seleção automática muda.
MENUS = {
    'pzs4us1/00473.bin': ('menu_pacote', 3, 'bt4_menu_boot'),
    'pzs4us1/00449.bin': ('menu_pacote', 2, 'bt4_menu_inicio'),
    'pzs4us1/00477.bin': ('menu_bpe', 0, 'bt4_menu_cartao'),
}


def sem_cauda(dados, formato=None):
    if len(dados) < 12 or len(dados) % 2048:
        raise ValueError('recurso sem tamanho inteiro em setores')
    if formato in {'bt4_texto', 'bt4_adx', 'bt4_vazio', 'bt4_labios', 'bt4_folha_bpe', 'bt4_roteiro_luta', 'bt4_pose', 'bt4_pose_vistas', 'bt4_personagem', 'bt4_metadados', 'bt4_menu_bracket', 'bt4_menu_sim_dia', 'bt4_menu_ranking', 'bt4_menu_cursos', 'bt4_menu_fundo_historia'}:
        return dados, b''
    if formato in {'menu_bpe', 'folha_bpe'}:
        bruto, comprimido = struct.unpack_from('<II', dados)
        if not 0 < bruto <= 16*1024*1024 or not comprimido:
            raise ValueError('cabeçalho BPE inválido')
        fim = 8+comprimido
    else:
        n = struct.unpack_from('<I', dados)[0]
        if not 0 < n <= 1024 or (n+2)*4 > len(dados):
            raise ValueError('contagem fora da tabela')
        offsets = struct.unpack_from('<'+str(n+1)+'I', dados, 4)
        if offsets[0] < (n+2)*4 or any(a > b for a, b in zip(offsets, offsets[1:])):
            raise ValueError('tabela fora de ordem ou dentro do cabeçalho')
        fim = offsets[-1]
    # O fim pode cair antes do último setor quando tudo depois dele é zero (conversor global, frente D: um mod que
    # alinha a entrada a mais de um setor). Na B14 Rev2 o fim cai sempre no último setor, então o corte é o mesmo.
    if not 0 < fim <= len(dados):
        raise ValueError('fim fora da entrada')
    if any(dados[fim:]):
        raise ValueError('cauda de setor não nula')
    return dados[:fim], dados[fim:]


def converter(dados, formato, ferramenta, destino, rel):
    if formato not in FORMATOS:
        raise ValueError('formato não autorizado nesta sonda: '+formato)
    nome = PurePosixPath(rel)
    if nome.is_absolute() or '..' in nome.parts or len(nome.parts) != 2 or nome.parts[0] not in {
            'pzs4us0', 'pzs4us1', 'pzs4us2', 'pzs4us3'} or nome.suffix != '.bin':
        raise ValueError('caminho de recurso inválido')
    corpo, cauda = sem_cauda(dados, formato)
    opcoes = ['--formato', formato]
    if formato in {'menu_pacote', 'menu_bpe'}:
        receita = MENUS.get(rel)
        if receita is None or receita[0] != formato:
            raise ValueError('menu sem receita explícita de conteúdo: '+rel)
        if receita[1] and struct.unpack_from('<I', corpo)[0] != receita[1]:
            raise ValueError('contagem incompatível com os leitores do menu')
        opcoes = ['--formato', receita[2]]
    with tempfile.TemporaryDirectory(prefix='bt4-formato-', dir=Path.home()) as temp:
        pasta = Path(temp)
        entrada = pasta/rel
        entrada.parent.mkdir(parents=True)
        entrada.write_bytes(corpo)
        r = subprocess.run([str(Path(ferramenta).resolve()), *opcoes, '--saida', str(pasta/'mods'),
                            str(pasta), rel], capture_output=True, text=True)
        print(r.stdout+r.stderr, end='')
        if r.returncode:
            raise ValueError('conversor recusou '+rel)
        saida = (pasta/'mods'/rel).read_bytes()
        if len(saida) != len(corpo):
            raise ValueError('conversão mudou o tamanho lógico')
        alvo = Path(destino)/rel
        alvo.parent.mkdir(parents=True, exist_ok=True)
        alvo.write_bytes(saida+cauda)


def main():
    dados, destino, receita, ferramenta = sys.argv[1:]
    raiz, mods = Path(dados).resolve(), Path(destino).resolve()
    if raiz == mods or raiz in mods.parents:
        raise ValueError('saída deve ficar fora dos dados de entrada')
    if mods.exists() and any(mods.iterdir()):
        raise ValueError('saída deve estar vazia')
    mods.mkdir(parents=True, exist_ok=True)
    convertidos, falhas = [], 0
    for linha in Path(receita).read_text().splitlines():
        if not linha or linha.startswith('#'):
            continue
        rel, formato = linha.split('\t')
        if rel in convertidos:
            raise ValueError('recurso repetido na receita')
        try:
            converter((raiz/rel).read_bytes(), formato, ferramenta, mods, rel)
        except (ValueError, OSError) as erro:
            print('RECUSOU', rel, str(erro), flush=True)
            falhas += 1
        else:
            convertidos.append(rel)
    (mods/'convertidos.txt').write_text('\n'.join(convertidos)+'\n')
    print(f'SONDA: {len(convertidos)} convertidos, {falhas} recusados; sem aceite de execução')
    return int(bool(falhas))


if __name__ == '__main__':
    sys.exit(main())
