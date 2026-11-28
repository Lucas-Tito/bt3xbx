#!/usr/bin/env python3
"""Teste do xbdm_console.py contra um xbdm de mentira (localhost), com as falhas de propósito.

Casos: o estado lê o name= do xbeinfo; o abre recusa fora da dashboard e manda o magicboot na dashboard; o espera
volta 0 quando o título volta à dashboard e 2 no limite; a saudação errada e o magicboot recusado viram erro.
Sai com 1 se algum caso não se comportar como deve.
"""
import os, socket, sys, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import xbdm_console as xc

FS = r"\Device\Harddisk0\Partition1\Painel\default.xex"  # caminhos inventados: os de verdade ficam no maquinas.env
JOGO = r"\Device\Harddisk0\Partition1\Jogos\bt3xbx\default.xex"
os.environ["BT3_CONSOLE_DASH"] = "\\Painel\\"
os.environ["BT3_CONSOLE_XEX"] = JOGO


class Falso:
    def __init__(self):
        self.titulo = FS
        self.saudacao = "201- connected"
        self.boot_ok = True
        self.comandos = []
        self.s = socket.socket(); self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.s.bind(("127.0.0.1", 0)); self.s.listen(8)
        self.porta = self.s.getsockname()[1]
        threading.Thread(target=self.laco, daemon=True).start()

    def laco(self):
        while True:
            c, _ = self.s.accept()
            threading.Thread(target=self.atende, args=(c,), daemon=True).start()

    def atende(self, c):
        f = c.makefile("rb")
        c.sendall((self.saudacao + "\r\n").encode())
        for l in f:
            l = l.decode().strip()
            self.comandos.append(l)
            if l == "bye":
                c.sendall(b"200- bye\r\n"); break
            if l == "xbeinfo running":
                c.sendall(('202- multiline response follows\r\ntimestamp=0x0 checksum=0x0\r\nname="%s"\r\n.\r\n'
                           % self.titulo).encode())
            elif l.startswith("magicboot"):
                if self.boot_ok:
                    c.sendall(b"200- OK\r\n"); self.titulo = JOGO
                else:
                    c.sendall(b"400- unexpected error\r\n")
            else:
                c.sendall(b"407- unknown command\r\n")
        c.close()


falhas = []


def caso(nome, cond):
    print(("ok    " if cond else "FALHA ") + nome)
    if not cond:
        falhas.append(nome)


x = Falso()
ip, p = "127.0.0.1", x.porta
caso("estado lê o título", xc.rodando(ip, p) == FS and xc.na_freestyle(ip, p))
x.titulo = JOGO
try:
    xc.abre(ip, porta=p); caso("abre recusa fora da dashboard", False)
except SystemExit as e:
    caso("abre recusa fora da dashboard", "RECUSADO" in str(e))
caso("nenhum magicboot mandado na recusa", not any(c.startswith("magicboot") for c in x.comandos))
x.titulo = FS
xc.abre(ip, porta=p)
caso("abre manda o magicboot com o caminho do jogo",
     any(c.startswith('magicboot title="%s"' % JOGO) for c in x.comandos) and x.titulo == JOGO)
threading.Timer(1.0, lambda: setattr(x, "titulo", FS)).start()
caso("espera volta 0 quando volta à dashboard", xc.espera(ip, 0.2, 0.2, p, saida_inicial=0.5) == 0)
x.titulo = JOGO
caso("espera dá 2 no limite", xc.espera(ip, 0.02, 0.2, p, saida_inicial=0.2) == 2)
x.titulo = FS
caso("espera dá 3 quando o título nunca sai da dashboard", xc.espera(ip, 0.05, 0.1, p, saida_inicial=0.3) == 3)
try:
    xc.abre(ip, xex="DeviceHarddisk0Partition1Jogosbt3xbxdefault.xex", porta=p); caso("abre recusa caminho sem barras", False)
except SystemExit as e:
    caso("abre recusa caminho sem barras", "barras invertidas" in str(e))
LOG_NOVO = "versão: x\nambiente: BT3_SAVES=game:\\sv_cg2tag120\n"
LOG_VELHO = "versão: 1.1.0\nambiente: BT3_SAVES=game:\\sv_v8ref\n"
caso("log desta abertura aceito", xc.log_e_da_abertura(LOG_NOVO, "game:\\sv_cg2tag120"))
caso("log velho recusado", not xc.log_e_da_abertura(LOG_VELHO, "game:\\sv_cg2tag120"))
caso("log sem a linha de saves recusado", not xc.log_e_da_abertura("versão: x\n", "game:\\sv_cg2tag120"))
x.titulo = FS; x.boot_ok = False
try:
    xc.abre(ip, porta=p); caso("magicboot recusado vira erro", False)
except SystemExit as e:
    caso("magicboot recusado vira erro", "ERRO" in str(e))
x.saudacao = "500- nao"
try:
    xc.rodando(ip, p); caso("saudação errada vira erro", False)
except RuntimeError:
    caso("saudação errada vira erro", True)

# o verificador visto falhando: um rodando() estragado (sempre dashboard) tem de quebrar o caso da recusa
x.saudacao = "201- connected"; x.boot_ok = True; x.titulo = JOGO
original = xc.rodando
xc.rodando = lambda ip, porta=xc.PORTA: FS
try:
    xc.abre(ip, porta=p)
    estragado_pego = True  # abriu por cima de um título: o caso da recusa acusaria
except SystemExit:
    estragado_pego = False
xc.rodando = original
caso("mutante (sempre dashboard) faz a recusa falhar", estragado_pego)

# a trava: um segundo processo com a trava presa é recusado, e quem a solta libera
import subprocess, tempfile
os.environ["BT3_CONSOLE_TRAVA"] = os.path.join(tempfile.mkdtemp(), "uso.lock")
segura = xc.pega_trava("teste")
r = subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "xbdm_console.py"),
                    "--ip", ip, "--porta", str(p), "estado"], capture_output=True, text=True)
caso("trava ocupada recusa outro processo, até o estado", r.returncode != 0 and "RECUSADO" in (r.stderr + r.stdout)
     and "teste" in (r.stderr + r.stdout))
segura.close()
r = subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "xbdm_console.py"),
                    "--ip", ip, "--porta", str(p), "estado"], capture_output=True, text=True)
caso("trava solta deixa passar", r.returncode == 0)
# o verificador visto falhando: sem o flock (trava de mentira que sempre deixa), o caso da trava ocupada acusaria
original_flock = xc.fcntl.flock
xc.fcntl.flock = lambda f, op: None
segura = xc.pega_trava("teste")
try:
    xc.pega_trava("outro"); sem_trava_pego = True
except SystemExit:
    sem_trava_pego = False
xc.fcntl.flock = original_flock
segura.close()
caso("mutante (sem flock) deixaria dois processos juntos", sem_trava_pego)

print("falhas: %d" % len(falhas))
sys.exit(1 if falhas else 0)
