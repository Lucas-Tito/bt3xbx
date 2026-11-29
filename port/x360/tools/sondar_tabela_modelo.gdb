# Diagnóstico da função real BObjFile_GetEntry na x86 de 32 bits.
# Na raiz, com BT3_SONDA_DADOS apontando para dados crus privados:
# gdb -batch -nx -x port/x360/tools/sondar_tabela_modelo.gdb --args port/build/x86/bt3_x86
# Não cria objetos de luta nem prova que uma técnica chega a pedir o arquivo.
set pagination off
set confirm off
set debuginfod enabled off
break Game_Main
run
python
import gdb
import os
import struct
from pathlib import Path

if gdb.lookup_type('void').pointer().sizeof != 4 or gdb.selected_inferior().architecture().name() != 'i386':
    raise gdb.GdbError('A sonda exige a build x86 com ponteiros de 32 bits')
dados = Path(os.environ['BT3_SONDA_DADOS'])
indices = os.environ.get('BT3_SONDA_INDICES', '3358 3359 3368 3369 3370 3377 3383')
inferior = gdb.selected_inferior()
for indice in map(int, indices.split()):
    bruto = (dados / ('pzs3us1/%05d.bin' % indice)).read_bytes()
    if len(bruto) < 20:
        raise gdb.GdbError('Arquivo curto demais para pedir a entrada 3')
    buf = int(gdb.parse_and_eval('(void *)malloc(%d)' % len(bruto)))
    registro = int(gdb.parse_and_eval('(void *)malloc(sizeof(BObjFile))'))
    if not buf or not registro:
        raise gdb.GdbError('Sem memória para a sonda')
    inferior.write_memory(buf, bruto)
    inferior.write_memory(registro, struct.pack('<IIII', buf, len(bruto), indice + 1, buf))
    resultado = gdb.parse_and_eval('(void *)BObjFile_GetEntry((BObjFile *)%d, 3)' % registro)
    ponteiro = int(resultado)
    deslocamento = ponteiro - buf if ponteiro else 0
    estado = 'nula' if not ponteiro else 'dentro' if 0 <= deslocamento < len(bruto) else 'fora'
    print('SONDA %05d entrada=3 largura=4 deslocamento=0x%X tamanho=0x%X %s' %
          (indice, deslocamento, len(bruto), estado))
    gdb.execute('call (void)free((void *)%d)' % buf, to_string=True)
    gdb.execute('call (void)free((void *)%d)' % registro, to_string=True)
end
kill
