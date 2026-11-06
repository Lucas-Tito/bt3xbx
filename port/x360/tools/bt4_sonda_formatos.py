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


FORMATOS = {'bt4_comum1', 'comum2', 'comum3', 'comum4', 'hud', 'bt4_som',
            'personagem', 'personagem_anim', 'personagem_efeitos', 'cenario', 'menu_pacote',
            'menu_bpe', 'folha_bpe'}


def sem_cauda(dados, formato=None):
    if len(dados) < 12 or len(dados) % 2048:
        raise ValueError('recurso sem tamanho inteiro em setores')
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
    if not 0 < fim <= len(dados) or (fim+2047)//2048*2048 != len(dados):
        raise ValueError('fim fora do último setor')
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
    with tempfile.TemporaryDirectory(prefix='bt4-formato-', dir=Path.home()) as temp:
        pasta = Path(temp)
        entrada = pasta/rel
        entrada.parent.mkdir(parents=True)
        entrada.write_bytes(corpo)
        r = subprocess.run([str(Path(ferramenta).resolve()), '--formato', formato, '--saida', str(pasta/'mods'),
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
