#!/usr/bin/env python3
"""F7: o banco de carga (port/x360/headless/banco.c): as rotinas de carga do jogo sobre os arquivos de um personagem
ou de um estágio, na x86 com os originais e na PPC com os convertidos, e a comparação do que sai.

    banco.py construir [--rastreio]    port/build/banco/{x86,ppc}/banco_{x86,ppc}, ligados com os objetos das builds
                                       sem janela do mesmo commit (headless.py --alvo x86 e --alvo ppc antes); com
                                       --rastreio também port/build/banco/x86r/banco_x86r, com os objetos da x86r
                                       (headless.py --alvo x86 --rastreio antes), para o mapa das leituras da carga
    banco.py tipos PROG_X86 SAIDA      a largura de cada byte do objeto do lutador (BobjObj, ObjMdlObj e BtlObj
                                       juntos, pelo DWARF, gdb), para comparar a região obj campo a campo
    banco.py objetos PEDIDOS ELENCO    a lista dos casos "objeto" (BtlLoad_StepObject) que as tabelas do elenco pedem:
                                       PEDIDOS é a saída da x86 com BT3_BANCO_PEDIDOS=1 sobre ELENCO (as linhas
                                       "personagem" do manifesto), com as regras do jogo para o traje e a variante
    banco.py compara X86.dump PPC.dump --marcas DIR --x86 PROG --ppc PROG --tipos SAIDA.json [--max N]
                                       compara os dois retratos de um caso: 0 com tudo conforme, 1 com diferença,
                                       2 com retrato ou marcas faltando

A comparação, por região (o banco.c diz o que cada uma é):
  - arquivo (modelo, anim0, anim1, dados, banco, estagio) e animação descomprimida (anim=ARQ@0xD#bpe): pela marcação
    do conversor (conv_tool --marcas DIR gamedata ARQ...: a largura de cada número). Número de largura w com os w
    bytes invertidos e byte igual são "conforme". O que o jogo grava na carga (relocação, rebase das texturas, ligação
    dos efeitos) continua conforme se é número nativo da mesma largura: os ponteiros para o heap são iguais nas duas
    builds (o heap do jogo fica no mesmo endereço); um ponteiro para o programa (outro endereço em cada build) é
    conforme se cai no mesmo símbolo com o mesmo deslocamento (nm). Uma palavra alinhada em trecho sem marca com os 4
    bytes invertidos é número que o jogo gravou fora do formato: conforme, contada à parte. O resto é "fora".
    Arquivo cru na PPC (sem conversão, como a transição do Final Flash) sai fora nas posições de número; um byte
    estragado no convertido sai fora nele; um campo que o jogo deixa de gravar sai fora nele.
  - obj (o objeto do lutador, 0x1670 bytes): pela folha do DWARF de cada byte (banco.py tipos); número e float com
    os bytes invertidos, ponteiro como acima, ponteiro de função pelo nome do símbolo. Os bytes que nenhuma das três
    visões tipa (vetores u8 "unk") se comparam como byte igual ou palavra invertida, contados como "sem tipo".
As regiões têm de ser as mesmas, na mesma ordem, no mesmo endereço e do mesmo tamanho nos dois retratos.
"""
import argparse, bisect, json, os, pathlib, re, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3]
TIPOS_ARQUIVO = {"modelo", "anim0", "anim1", "dados", "banco", "estagio", "anim", "camada", "objeto", "transicao",
                 "metadados"}
VISOES = ["BobjObj", "ObjMdlObj", "BtlObj"]


def construir(args):
    sys.argv = [sys.argv[0]]
    sys.path.insert(0, str(ROOT / "port/x360/tools"))
    import headless
    for nome, rastreio in [("x86", False), ("ppc", False)] + ([("x86", True)] if args.rastreio else []):
        base = headless.Alvo(nome, rastreio)
        if not base.exe.exists():
            sys.exit(f"sem {base.exe.relative_to(ROOT)}: rode antes headless.py --alvo {nome}"
                     f"{' --rastreio' if rastreio else ''}")
        if (base.b / "CARIMBO").read_text() != headless.carimbo():
            if not os.environ.get("BANCO_DESENVOLVIMENTO"):
                sys.exit(f"{base.b.relative_to(ROOT)} é de outra origem: refaça-a (headless.py --alvo {nome}), "
                         "ou BANCO_DESENVOLVIMENTO=1 enquanto só o banco muda")
            print(f"AVISO: {base.b.relative_to(ROOT)} de outra origem (BANCO_DESENVOLVIMENTO=1)")
            carimbo_base = (base.b / "CARIMBO").read_text()
            headless.carimbo = lambda: carimbo_base  # (o esqueleto confere a origem da x86 por ele)
        alvo = headless.Alvo(nome, rastreio)
        pasta = base.b.name  # x86, ppc ou x86r
        alvo.b = ROOT / "port/build/banco" / pasta
        alvo.b.mkdir(parents=True, exist_ok=True)
        alvo.exe = alvo.b / f"banco_{pasta}"
        o = alvo.b / "banco.o"
        cmd = alvo.cc + ["-std=gnu99", "-c", "-O2", "-g", "-fno-pic", "-w"] + alvo.hard + \
            ["-Iinclude", "-Iport/include", "-include", "port_compat.h"] + (["-DBANCO_SEM_LEU"] if alvo.be or rastreio else []) + \
            ["port/x360/headless/banco.c", "-o", str(o)]
        r = headless.run(cmd)
        if r.returncode:
            sys.exit(r.stderr[-2000:])
        # os objetos da build sem janela, como o headless.py os liga (a cópia do menu_za_d.o com a ponte do pow)
        objs = sorted(base.obj.glob("*.o"))
        za = base.b / "ligar" / "menu_menu_za_d.o"
        objs = [za if p.name == za.name and za.exists() else p for p in objs]
        objs += sorted(base.b.glob("obj_data/*.o"))
        extra = ["-Wl,--wrap=BtlGame_PreUpdate", "-Wl,--wrap=Res_RelocateOffsets"]
        if not alvo.be and not rastreio:
            extra.append("-Wl,--wrap=Port_FileReadAt")  # (a PPC e a x86r já têm a do inverter.c e a do rastreio.c)
        r = headless.run(alvo.ld + ["-no-pie", "-w", "-o", str(alvo.exe)] + [str(p) for p in objs] + [str(o)] +
                         headless.flags_ligacao(alvo) + extra)
        if r.returncode:
            sys.exit("ligação do banco falhou: " + r.stderr[-2000:])
        # As duas arquiteturas carregam as tabelas do SLUS pelo .dat.
        headless.esqueleto(alvo)
        (alvo.b / "CARIMBO").write_text(headless.carimbo())
        print(f"banco {pasta}: {len(objs)} objetos do jogo + banco.o -> {alvo.exe.relative_to(ROOT)}")


FOLHAS = r'''
import gdb
def folhas(t, base, out):
    t = t.strip_typedefs()
    c = t.code
    if c in (gdb.TYPE_CODE_STRUCT, gdb.TYPE_CODE_UNION):
        campos = t.fields()
        if c == gdb.TYPE_CODE_UNION:
            campos = campos[:1]
        for f in campos:
            if f.bitsize:
                out.append((base + f.bitpos // 8, f.type.sizeof, "bits"))
                continue
            folhas(f.type, base + f.bitpos // 8, out)
    elif c == gdb.TYPE_CODE_ARRAY:
        el = t.target()
        for i in range(t.sizeof // max(el.sizeof, 1)):
            folhas(el, base + i * el.sizeof, out)
    elif c == gdb.TYPE_CODE_PTR:
        out.append((base, 4, "fptr" if t.target().strip_typedefs().code == gdb.TYPE_CODE_FUNC else "ptr"))
    else:
        out.append((base, t.sizeof, "float" if c == gdb.TYPE_CODE_FLT else "int"))
for nome in VISOES:
    t = gdb.lookup_type(nome)
    out = []
    folhas(t, 0, out)
    print("TOTAL", nome, t.sizeof)
    for o, s, k in out:
        print("FOLHA", nome, o, s, k)
'''


def tipos(args):
    with tempfile.NamedTemporaryFile("w", suffix=".py", delete=False) as f:
        f.write(f"VISOES = {VISOES!r}\n" + FOLHAS)
    try:
        r = subprocess.run(["gdb", "-batch", "-nx", "-x", f.name, args.prog], capture_output=True, text=True)
    finally:
        os.unlink(f.name)
    total = {l.split()[1]: int(l.split()[2]) for l in r.stdout.splitlines() if l.startswith("TOTAL ")}
    if sorted(total) != sorted(VISOES) or set(total.values()) != {0x1670}:
        sys.exit("tipos: visões do objeto ausentes ou de tamanho diferente de 0x1670:\n" + r.stdout[-500:] + r.stderr[-500:])
    # por byte: a folha mais informativa das três visões (número, float ou ponteiro vence o byte de um vetor "unk")
    larg = [None] * 0x1670
    peso = {"fptr": 4, "ptr": 4, "float": 3, "int": 2, "bits": 1}
    for l in r.stdout.splitlines():
        if not l.startswith("FOLHA "):
            continue
        _, _, o, s, k = l.split()
        o, s = int(o), int(s)
        if k == "int" and s == 1:
            continue  # byte de vetor ou campo de um byte: fica para o "sem tipo" se nada mais tipar
        atual = larg[o]
        if atual is None or peso[k] > peso[atual[1]] or (peso[k] == peso[atual[1]] and s > atual[0]):
            if all(larg[o + i] is None or larg[o + i][0] == "cont" for i in range(1, s)):
                larg[o] = (s, k)
                for i in range(1, s):
                    larg[o + i] = ("cont", o)
    folhas = [(o, v[0], v[1]) for o, v in enumerate(larg) if v is not None and v[0] != "cont"]
    pathlib.Path(args.saida).write_text(json.dumps({"tamanho": 0x1670, "folhas": folhas}))
    print(f"tipos: {len(folhas)} folhas tipadas em 0x1670 bytes ({sum(s for _, s, _ in folhas)} bytes)")


def objetos(args):
    """Os pedidos de objeto extra, pelas regras do jogo (src/battle/btl_tech_b.c, btl_act_j.c, battle_load.c):
    - golpe (BtlColl_StartThrow -> BtlChange_RequestObject se lança >= 0): BtlSuper_GetThrowChara dá a lança, ou a
      alternativa quando o usuário é a própria lança ou (lança >= 0x100 com a bandeira 0x40000000) veste o traje 1;
      BtlSuper_GetThrowCostume dá, para lança < 0x100, o traje do usuário com a bandeira 0x40000000, 1 no golpe 0x27F e 0
      no resto (0 para >= 0x100); a variante (BtlSuper_GetThrowGauge20) é a do medidor com a bandeira, senão 0;
    - transformação de sequência 3 (ação 0xEF, BtlAct_TransformD): o objeto do parâmetro, traje 0 (2 no personagem
      0x6A), variante 0;
    - fusão (ações 0xF1/0xF2, BtlAct_Fusion): o objeto do parâmetro com o traje do parceiro; a variante (objVariant) o
      jogo não preenche na fila da fusão, então entram 0 e 1.
    O BtlLoad_StepObject carrega 0xC1C + id para id >= 0x100 e o modelo id*10 + traje + 0x590 (+4) para os outros."""
    trajes = {}
    for l in pathlib.Path(args.elenco).read_text().splitlines():
        p = l.split()
        if p and p[0] == "personagem":
            trajes.setdefault(int(p[1]), set()).add(int(p[2]))
    casos = set()
    origem = {}

    def poe(i, t, v, de):
        if i < 0 or (i < 0x100 and t not in trajes.get(i, ())):
            print(f"# fora: {de} pede {i} traje {t}, que o elenco não tem", file=sys.stderr)
            return
        k = (i, 0, 0) if i >= 0x100 else (i, t, v)
        casos.add(k)
        origem.setdefault(k, set()).add(de)

    for l in pathlib.Path(args.pedidos).read_text().splitlines():
        p = l.split()
        # "banco: pede USUÁRIO golpe SLOT id ID bandeiras B lança L alt A" e as linhas de transformação e fusão
        if l.startswith("banco: pede ") and p[3] == "golpe":
            user, gid, band, lanca, alt = int(p[2]), int(p[6], 16), int(p[8], 16), int(p[10]), int(p[12])
            if lanca < 0:
                continue
            de = f"golpe 0x{gid:X} de {user}"
            for t_user in sorted(trajes.get(user, {0})):
                if user == lanca:
                    quem = alt
                elif lanca >= 0x100 and band & 0x40000000 and t_user == 1:
                    quem = alt
                else:
                    quem = lanca
                if lanca < 0x100:
                    t = t_user if band & 0x40000000 else 1 if gid == 0x27F else 0
                    vs = (0, 1) if band & 0x40000000 else (0,)
                else:
                    t, vs = 0, (0,)
                for v in vs:
                    poe(quem, t, v, de)
        elif l.startswith("banco: pede ") and p[3] == "transformacao":
            user, seq, obj = int(p[2]), int(p[8]), int(p[10])
            if seq == 3:
                poe(obj, 2 if user == 0x6A else 0, 0, f"transformação de {user}")
        elif l.startswith("banco: pede ") and p[3] == "fusao":
            user, obj = int(p[2]), int(p[10])
            if int(p[8]) in (1, 2):
                for t in sorted(trajes.get(obj, {0})):
                    for v in (0, 1):
                        poe(obj, t, v, f"fusão de {user}")
    for k in sorted(casos):
        arq = 0xC1C + k[0] if k[0] >= 0x100 else k[0] * 10 + k[1] + 0x590 + (4 if k[2] else 0)
        print(f"objeto {k[0]} {k[1]} {k[2]}  # pzs3us1/{arq - 1:05d}.bin; {', '.join(sorted(origem[k]))}")


def ler(caminho):
    d = pathlib.Path(caminho).read_bytes()
    out, o = [], 0
    while o < len(d):
        e = d.index(b"\n", o)
        nome, a, n = d[o:e].split()
        a, n = int(a, 16), int(n, 16)
        if n <= 0 or e+1+n > len(d):
            raise ValueError("retrato truncado ou com região vazia")
        out.append((nome.decode(), a, d[e + 1:e + 1 + n]))
        o = e + 1 + n
    if not out:
        raise ValueError("retrato sem regiões")
    return out


class Simbolos:
    def __init__(self, prog, nm):
        linhas = subprocess.run([nm, "-n", prog], capture_output=True, text=True).stdout.splitlines()
        self.a, self.n = [], []
        for l in linhas:
            p = l.split()
            if len(p) == 3 and p[1] in "TtDdBbRrWwVv":
                self.a.append(int(p[0], 16))
                self.n.append(p[2])
        self.fim = self.a[-1] + 0x100000 if self.a else 0

    def nome(self, v):
        if not self.a or v < 0x20000000 or v >= self.fim:
            return None
        i = bisect.bisect_right(self.a, v) - 1
        return None if i < 0 else (self.n[i], v - self.a[i])


HOST = ("anim=", "camada=", "metadados=")


class Hospedeiros:
    """Os buffers do host (animação descomprimida e metadados diretos do BT4): outro endereço em cada build. Um
    ponteiro gravado na carga para dentro deles é conforme se cai na mesma região com o mesmo deslocamento."""
    def __init__(self, regs):
        self.r = sorted((a, a + len(d), n) for n, a, d in regs if n.startswith(HOST))

    def onde(self, v):
        for a, b, n in self.r:
            if a <= v < b:
                return (n, v - a)
        return None


def mesmo_host(hx, hp, vx, vp):
    if hx is None:
        return False
    o = hx.onde(vx)
    return o is not None and o == hp.onde(vp)


NUM = re.compile(rb"\x02\x80|\x04\x80\x80\x80|\x08\x80\x80\x80\x80\x80\x80\x80")


def compara_arquivo(x, q, m, sx, sp, cont, fora, rotulo, maxl, hx=None, hp=None):
    """x86 (original, little-endian) contra PPC (convertido) pela marcação m."""
    if len(m) != len(x):
        fora.append(f"{rotulo}: marcação de {len(m)} bytes para {len(x)}")
        return
    esperado = bytearray(x)
    inicio = {}
    for mt in NUM.finditer(m):
        p, w = mt.start(), mt.end() - mt.start()
        esperado[p:p + w] = x[p:p + w][::-1]
        inicio[p] = w
    if bytes(esperado) == q:
        cont["conforme"] += len(x)
        return
    # onde difere: o número que contém cada byte diferente
    vistos = set()
    ruins = 0
    for bloco in range(0, len(x), 4096):
        if esperado[bloco:bloco + 4096] == q[bloco:bloco + 4096]:
            continue
        for p in range(bloco, min(bloco + 4096, len(x))):
            if esperado[p] == q[p]:
                continue
            s = p
            while s > 0 and m[s] == 0x80:
                s -= 1
            w = inicio.get(s, 1)
            if m[s] in (0, 1) and w == 1:
                s = p & ~3
                w = 4
                if s in vistos:
                    continue
                vistos.add(s)
                if x[s:s + 4][::-1] == q[s:s + 4] and all(m[s + i] in (0, 1) for i in range(4)):
                    cont["número gravado fora das marcas"] += 1
                    continue
            else:
                if s in vistos:
                    continue
                vistos.add(s)
            if w == 4:
                vx, vp = int.from_bytes(x[s:s + 4], "little"), int.from_bytes(q[s:s + 4], "big")
                nx, np_ = sx.nome(vx), sp.nome(vp)
                if nx is not None and nx == np_:
                    cont["ponteiro do programa"] += 1
                    continue
                if mesmo_host(hx, hp, vx, vp):
                    cont["ponteiro para buffer do host"] += 1
                    continue
            ruins += 1
            if len(fora) < maxl:
                fora.append(f"{rotulo} +0x{s:X} ({w} bytes, marca {m[s]:#x}): fora")
    cont["fora"] += ruins
    cont["conforme"] += len(x) - ruins


def compara_obj(x, q, folhas, sx, sp, cont, fora, maxl, hx=None, hp=None):
    tipado = bytearray(len(x))
    for o, s, k in folhas:
        for i in range(s):
            tipado[o + i] = 1
        bx, bp = x[o:o + s], q[o:o + s]
        if bx == bp[::-1]:
            cont["obj conforme"] += 1
            continue
        if k in ("ptr", "fptr") and s == 4:
            nx, np_ = sx.nome(int.from_bytes(bx, "little")), sp.nome(int.from_bytes(bp, "big"))
            if nx is not None and (nx == np_ if k == "ptr" else nx[0] == np_[0] if np_ else False):
                cont["obj ponteiro do programa"] += 1
                continue
        if k == "bits":
            cont["obj campo de bits (não comparado)"] += 1
            continue
        if s == 4 and mesmo_host(hx, hp, int.from_bytes(bx, "little"), int.from_bytes(bp, "big")):
            cont["obj ponteiro para buffer do host"] += 1
            continue
        cont["obj fora"] += 1
        if len(fora) < maxl:
            fora.append(f"obj +0x{o:X} ({s} bytes, {k}): fora")
    # o que nenhuma visão tipa: byte igual ou palavra invertida
    for w in range(0, len(x), 4):
        if all(tipado[w + i] for i in range(4)):
            continue
        bx, bp = x[w:w + 4], q[w:w + 4]
        if bx == bp or bx == bp[::-1]:
            cont["obj sem tipo"] += 1
            continue
        if bx[0:2] == bp[0:2][::-1] and bx[2:4] == bp[2:4][::-1]:
            cont["obj sem tipo (2 u16)"] += 1
            continue
        if mesmo_host(hx, hp, int.from_bytes(bx, "little"), int.from_bytes(bp, "big")):
            cont["obj ponteiro para buffer do host"] += 1
            continue
        cont["obj fora"] += 1
        if len(fora) < maxl:
            fora.append(f"obj +0x{w:X} (sem tipo): fora")


def compara(args):
    X, P = ler(args.x86_dump), ler(args.ppc_dump)
    tip = json.loads(pathlib.Path(args.tipos).read_text())
    sx, sp = Simbolos(args.x86, "nm"), Simbolos(args.ppc, "powerpc-linux-gnu-nm")
    cont, fora, faltam = {}, [], []
    from collections import Counter
    cont = Counter()
    # (a animação descomprimida e os metadados diretos do BT4 moram em buffers do host, PortGame_AnimationBuffer e
    # PortGame_Metadata: outro endereço em cada build; o conteúdo continua comparado pelas marcas)
    def chave(r):
        return (r[0], None if r[0].startswith(HOST) else r[1], len(r[2]))
    if [chave(r) for r in X] != [chave(r) for r in P]:
        nx = [(n, hex(a), len(d)) for n, a, d in X]
        np_ = [(n, hex(a), len(d)) for n, a, d in P]
        diff = [f"x86 {a} / ppc {b}" for a, b in zip(nx, np_) if a != b][:5]
        print(f"DIFERENÇA: regiões diferentes ({len(X)} na x86, {len(P)} na PPC): " + "; ".join(diff))
        return 1
    hx, hp = Hospedeiros(X), Hospedeiros(P)
    for (nome, a, x), (_, _, q) in zip(X, P):
        tipo, _, arq = nome.partition("=")
        if tipo == "obj":
            compara_obj(x, q, tip["folhas"], sx, sp, cont, fora, args.max, hx, hp)
            continue
        if tipo in ("anim", "camada") and not any(x) and not any(q):
            # um movimento descomprimido nunca é só zeros: foi o buffer errado gravado (o sAnim no BT4, 11/11)
            fora.append(f"{nome}: só zeros nas duas builds")
            cont["fora"] += 1
            continue
        if tipo not in TIPOS_ARQUIVO:
            fora.append(f"{nome}: região desconhecida")
            continue
        mc = pathlib.Path(args.marcas) / (arq.replace("/", "_") + ".marcas")
        if not mc.exists():
            faltam.append(arq)
            continue
        compara_arquivo(x, q, mc.read_bytes(), sx, sp, cont, fora, nome, args.max, hx, hp)
    regs = len(X)
    print(f"banco: {regs} regiões, " + ", ".join(f"{k} {v}" for k, v in sorted(cont.items())))
    for l in fora:
        print("  " + l)
    if faltam:
        print(f"DIFERENÇA: {len(faltam)} regiões sem marcas (conv_tool --marcas): {', '.join(faltam[:5])}")
        return 2
    if fora or cont["fora"] or cont["obj fora"]:
        print(f"DIFERENÇA: {cont['fora']} números ou bytes fora nos arquivos, {cont['obj fora']} no objeto")
        return 1
    print("banco: conforme")
    return 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    k = sub.add_parser("construir")
    k.add_argument("--rastreio", action="store_true")
    t = sub.add_parser("tipos")
    t.add_argument("prog")
    t.add_argument("saida")
    o = sub.add_parser("objetos")
    o.add_argument("pedidos")
    o.add_argument("elenco")
    c = sub.add_parser("compara")
    c.add_argument("x86_dump")
    c.add_argument("ppc_dump")
    c.add_argument("--marcas", required=True)
    c.add_argument("--x86", required=True)
    c.add_argument("--ppc", required=True)
    c.add_argument("--tipos", required=True)
    c.add_argument("--max", type=int, default=40)
    a = ap.parse_args()
    if a.cmd == "construir":
        construir(a)
    elif a.cmd == "tipos":
        tipos(a)
    elif a.cmd == "objetos":
        objetos(a)
    else:
        sys.exit(compara(a))


if __name__ == "__main__":
    main()
