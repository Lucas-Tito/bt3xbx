#!/usr/bin/env python3
"""O console pelo xbdm (o monitor de depuração do XDK, carregado como plugin do DashLaunch; porta TCP 730).

Subcomandos:
  estado                                o título que está rodando (o caminho do .xex) e se é a dashboard
  abre [--xex CAMINHO] [--forca]        abre o .xex do jogo (magicboot); recusa se o console não estiver na dashboard
                                        (alguém jogando ou uma abertura em curso), a menos que --forca
  espera [--limite MIN] [--intervalo S] espera o console voltar à dashboard; sai com 0 quando volta e com 2 no limite
  rodada AMBIENTE --pasta RODADA        a fila de um ambiente só
  fila AMBIENTE... --pasta RODADA [--limite MIN]
                                        para cada environment_NOME.txt (da pasta RODADA): põe como environment.txt,
                                        abre, espera a volta à dashboard e coleta NOME (com as capturas do
                                        BT3_SHOT_PASTA do ambiente) em RODADA/logs; para na primeira falha
  --autoteste                           roda teste_xbdm_console.py (um xbdm de mentira, com as falhas de propósito)

O que é da instalação de cada um fica fora do repositório, no ~/.config/bt3xbx/maquinas.env (modelo em
port/x360/maquinas.env.example), e a variável de ambiente de mesmo nome vence o arquivo:
  BT3_CONSOLE_IP     o IP do console (ou --ip)
  BT3_CONSOLE_XEX    o caminho de dispositivo do .xex do jogo no console (o que o FTP chama de pasta do jogo)
  BT3_CONSOLE_DASH   um trecho do caminho do .xex da dashboard, para saber que o console está parado nela

A trava do console: todo subcomando pega, antes de falar com o console, a trava de uso em
~/.config/console360/uso.lock (fora de qualquer repositório; BT3_CONSOLE_TRAVA muda o caminho) e a segura até o fim.
Outro projeto que use o mesmo console tem de pegar a mesma trava. Ocupada, o subcomando recusa (até o `estado`) e diz
quem a tem. Por isso a abertura e a espera vão juntas no mesmo processo (`rodada` ou `fila`), sem intervalo sem trava. Para
também cobrir o envio da build pelo FTP, envolva tudo com `flock -w SEGUNDOS ~/.config/console360/uso.lock ...` e passe
BT3_CONSOLE_TRAVA_PRESA=1, que faz a ferramenta confiar na trava de fora em vez de pedir outra.

Regras (guia de port, "O xbdm no console"): só abrir com o console na dashboard; toda abertura lançada daqui sai com
um vigia (o `espera` ou a `fila`) que termina sozinho; nada de captura de tela nem leitura de arquivo pelo xbdm
durante uma abertura que mede tempo; uma conexão curta por comando (abre, manda, `bye`, fecha).
"""
import argparse, fcntl, os, re, socket, subprocess, sys, time

PORTA = 730
AQUI = os.path.dirname(os.path.abspath(__file__))


def config(chave, valor=None):
    if valor:
        return valor
    if os.environ.get(chave):
        return os.environ[chave]
    try:
        with open(os.path.expanduser("~/.config/bt3xbx/maquinas.env"), encoding="utf-8") as f:
            for linha in f:
                linha = linha.strip()
                if linha.startswith(chave + "="):
                    return linha.split("=", 1)[1].split("#", 1)[0].strip().strip("\"'")
    except OSError:
        pass
    raise SystemExit("ERRO: sem %s: ponha em ~/.config/bt3xbx/maquinas.env (modelo em port/x360/maquinas.env.example)"
                     % chave)


def na_dash(titulo):
    return config("BT3_CONSOLE_DASH").lower() in titulo.lower()


def comando(ip, texto, porta=PORTA, tempo=10.0):
    """Uma conexão por comando. Devolve (código, linhas). 202 traz linhas até o '.'."""
    s = socket.create_connection((ip, porta), timeout=tempo)
    try:
        f = s.makefile("rb")
        banner = f.readline().decode(errors="replace").strip()
        if not banner.startswith("201"):
            raise RuntimeError("xbdm: saudação inesperada: %r" % banner)
        s.sendall((texto + "\r\n").encode())
        primeira = f.readline().decode(errors="replace").strip()
        if not primeira:
            raise RuntimeError("xbdm: sem resposta a %r" % texto)
        codigo = int(primeira[:3]) if primeira[:3].isdigit() else -1
        linhas = [primeira[5:] if len(primeira) > 4 else ""]
        if codigo == 202:
            linhas = []
            while True:
                x = f.readline().decode(errors="replace").rstrip("\r\n")
                if x == "." or x == "":
                    break
                linhas.append(x)
        try:
            s.sendall(b"bye\r\n")
            f.readline()
        except OSError:
            pass
        return codigo, linhas
    finally:
        s.close()


def pega_trava(descricao):
    """Trava de uso do console, comum a todos os projetos que falam com ele. Fica presa até o processo terminar."""
    if os.environ.get("BT3_CONSOLE_TRAVA_PRESA") == "1":
        return None  # quem chamou já segura a trava (flock(1) em volta de envio e fila); ver o docstring
    caminho = os.environ.get("BT3_CONSOLE_TRAVA") or os.path.expanduser("~/.config/console360/uso.lock")
    os.makedirs(os.path.dirname(caminho), exist_ok=True)
    f = open(caminho, "a+")
    try:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        f.seek(0)
        dono = f.read().strip() or "sem descrição"
        raise SystemExit("RECUSADO: o console está em uso por outro processo (%s); trava em %s" % (dono, caminho))
    f.seek(0); f.truncate()
    f.write("bt3xbx pid %d: %s\n" % (os.getpid(), descricao)); f.flush()
    return f  # quem chama guarda a referência: fechar solta a trava


def rodando(ip, porta=PORTA):
    codigo, linhas = comando(ip, "xbeinfo running", porta)
    if codigo != 202:
        raise RuntimeError("xbdm: xbeinfo respondeu %d %s" % (codigo, linhas))
    for l in linhas:
        m = re.search(r'name="([^"]*)"', l)
        if m:
            return m.group(1)
    raise RuntimeError("xbdm: xbeinfo sem name=: %s" % linhas)


def na_freestyle(ip, porta=PORTA):
    return na_dash(rodando(ip, porta))


def abre(ip, xex=None, forca=False, porta=PORTA):
    xex = xex or config("BT3_CONSOLE_XEX")
    if not xex.startswith("\\") or "\\" not in xex[1:]:
        # 28/11: o maquinas.env carregado no bash (set -a; .) comeu as barras invertidas; o magicboot aceitou o caminho
        # quebrado, o título não abriu e a fila coletou o log velho como se fosse da abertura.
        raise SystemExit("ERRO: caminho do .xex sem barras invertidas (%s): não carregue o maquinas.env no shell; "
                         "a ferramenta o lê sozinha" % xex)
    atual = rodando(ip, porta)
    if not na_dash(atual) and not forca:
        raise SystemExit("RECUSADO: o console não está na dashboard (rodando %s); alguém jogando ou uma abertura em "
                         "curso. Use --forca só se tiver certeza." % atual)
    pasta = xex.rsplit("\\", 1)[0]
    codigo, linhas = comando(ip, 'magicboot title="%s" directory="%s"' % (xex, pasta), porta)
    if codigo != 200:
        raise SystemExit("ERRO: magicboot respondeu %d %s" % (codigo, linhas))
    print("abre: magicboot ok (%s)" % xex)


def espera(ip, limite_min=60.0, intervalo=30.0, porta=PORTA, saida_inicial=20.0):
    """Espera sair da dashboard (até saida_inicial s) e voltar a ela. 0 = voltou, 2 = limite, 3 = nunca saiu."""
    t0 = time.time()
    saiu = False
    while time.time() - t0 < saida_inicial:  # o magicboot leva uns segundos para trocar de título
        try:
            if not na_freestyle(ip, porta):
                saiu = True
                break
        except (OSError, RuntimeError):
            saiu = True  # trocando de título: o xbdm some por um instante
            break
        time.sleep(min(2.0, intervalo))
    if not saiu:
        print("espera: o console não saiu da dashboard em %.0f s: o título não abriu" % saida_inicial, flush=True)
        return 3
    falhas = 0
    while time.time() - t0 < limite_min * 60:
        try:
            if na_freestyle(ip, porta):
                print("espera: voltou à dashboard em %.1f min" % ((time.time() - t0) / 60), flush=True)
                return 0
            falhas = 0
        except (OSError, RuntimeError) as e:
            falhas += 1
            if falhas in (1, 10):
                print("espera: xbdm sem resposta (%s); sigo tentando" % e, file=sys.stderr, flush=True)
        time.sleep(intervalo)
    try:
        atual = rodando(ip, porta)
    except (OSError, RuntimeError) as e:
        atual = "sem resposta (%s)" % e
    print("espera: LIMITE de %.0f min esgotado; rodando: %s" % (limite_min, atual), flush=True)
    return 2


def pasta_capturas(ambiente):
    with open(ambiente, encoding="utf-8") as f:
        for linha in f:
            if linha.startswith("BT3_SHOT_PASTA="):
                return linha.split("=", 1)[1].strip()
    return None


def saves_do_ambiente(ambiente):
    with open(ambiente, encoding="utf-8") as f:
        for linha in f:
            if linha.startswith("BT3_SAVES="):
                return linha.split("=", 1)[1].strip()
    return None


def log_e_da_abertura(texto, saves):
    """O log coletado é desta abertura: tem a linha 'ambiente: BT3_SAVES=' com a pasta de saves do ambiente posto.
    Sem BT3_SAVES no ambiente não há como saber: aceita."""
    if not saves:
        return True
    return any(l.strip().endswith("BT3_SAVES=" + saves) for l in texto.splitlines() if "ambiente: BT3_SAVES=" in l)


def fila(ip, nomes, rodada, limite_min, intervalo, porta=PORTA, ftp=None):
    ftp = ftp or [sys.executable, os.path.join(AQUI, "abertura_console.py"), "--ip", ip]
    for nome in nomes:
        nome = re.sub(r"^environment_|\.txt$", "", nome)
        amb = os.path.join(rodada, "environment_%s.txt" % nome)
        if not os.path.isfile(amb):
            raise SystemExit("ERRO: %s não existe" % amb)
        if not na_freestyle(ip, porta):
            raise SystemExit("PAROU antes de %s: o console não está na dashboard" % nome)
        r = subprocess.run(ftp + ["poe", amb, "--como", "environment.txt"])
        if r.returncode:
            raise SystemExit("PAROU em %s: o envio do ambiente falhou" % nome)
        abre(ip, porta=porta)
        print("fila: %s aberta" % nome, flush=True)
        e = espera(ip, limite_min, intervalo, porta)
        if e == 3:
            raise SystemExit("PAROU em %s: o título não abriu (o console não saiu da dashboard)" % nome)
        if e:
            raise SystemExit("PAROU em %s: não voltou à dashboard no limite" % nome)
        cap = pasta_capturas(amb)
        cmd = ftp + ["coleta", nome, "--destino", os.path.join(rodada, "logs")] + (["--capturas", cap] if cap else [])
        r = subprocess.run(cmd)
        if r.returncode:
            raise SystemExit("PAROU em %s: a coleta falhou" % nome)
        log = os.path.join(rodada, "logs", "%s_bt3xbx.log" % nome)
        with open(log, encoding="utf-8", errors="replace") as f:
            if not log_e_da_abertura(f.read(), saves_do_ambiente(amb)):
                raise SystemExit("PAROU em %s: o bt3xbx.log coletado não é desta abertura (sem 'ambiente: BT3_SAVES=%s')"
                                 % (nome, saves_do_ambiente(amb)))
        print("fila: %s coletada" % nome, flush=True)
    print("fila: fim (%d aberturas)" % len(nomes))
    return 0


def main(argv=None):
    if argv is None and "--autoteste" in sys.argv[1:]:
        return subprocess.call([sys.executable, os.path.join(AQUI, "teste_xbdm_console.py")])
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--ip")
    p.add_argument("--porta", type=int, default=PORTA)
    sub = p.add_subparsers(dest="cmd", required=True)
    sub.add_parser("estado")
    q = sub.add_parser("abre"); q.add_argument("--xex"); q.add_argument("--forca", action="store_true")
    q = sub.add_parser("espera"); q.add_argument("--limite", type=float, default=60.0)
    q.add_argument("--intervalo", type=float, default=30.0)
    q = sub.add_parser("rodada"); q.add_argument("ambiente"); q.add_argument("--pasta", required=True)
    q.add_argument("--limite", type=float, default=60.0); q.add_argument("--intervalo", type=float, default=30.0)
    q = sub.add_parser("fila"); q.add_argument("ambientes", nargs="+"); q.add_argument("--pasta", required=True)
    q.add_argument("--limite", type=float, default=60.0); q.add_argument("--intervalo", type=float, default=30.0)
    a = p.parse_args(argv)
    ip = config("BT3_CONSOLE_IP", a.ip)
    trava = pega_trava(" ".join(sys.argv[1:] if argv is None else argv))  # noqa: F841 (segura até sair)
    if a.cmd == "estado":
        x = rodando(ip, a.porta)
        print("rodando: %s (%s)" % (x, "dashboard" if na_dash(x) else "outro título"))
        return 0
    if a.cmd == "abre":
        abre(ip, a.xex, a.forca, a.porta)
        return 0
    if a.cmd == "espera":
        return espera(ip, a.limite, a.intervalo, a.porta)
    if a.cmd == "fila":
        return fila(ip, a.ambientes, a.pasta, a.limite, a.intervalo, a.porta)
    if a.cmd == "rodada":
        return fila(ip, [a.ambiente], a.pasta, a.limite, a.intervalo, a.porta)
    return 1


if __name__ == "__main__":
    sys.exit(main())
