/*
 * Os dados do jogo direto da ISO do usuário (decisão 18): sem instalador e sem pastas de milhares de arquivos.
 *
 * O código do jogo e do port abre os dados por caminho sob a raiz BT3_DATA, como no PC (port/src/plat_file.c,
 * plat_fcache.c, plat_mem.c, snd_adx.c): <raiz>/disc/<arquivo do disco>, <raiz>/pzs3usN/NNNNN.bin (a entrada NNNNN
 * do AFS DATA/PZS3USN.AFS) e <raiz>/mods/<o mesmo caminho>. Com uma ISO na pasta do .xex, o fopen do shim
 * (port/x360/shim/stdio.h, Port_X360Fopen em posix360.c) entrega esses caminhos a Iso_Abrir:
 *   - mods/...    pacote já convertido, ou arquivo de verdade como no PC;
 *   - disc/...    o arquivo da ISO (ISO 9660, sem extensões: nomes em maiúsculas com ";1");
 *   - pzsN/...    a entrada do AFS dentro da ISO.
 * A carga exige a ISO convertida (decisão 23): o PC ou iso_instalar.c a prepara antes do jogo. Iso_Iniciar identifica o volume
 * e o SYSTEM.CNF antes de procurar a marca (docs/x360/formatos/iso-convertida.md); recusa a imagem incompatível,
 * ilegível ou original sem converter (Iso_Recusada; a main oferece a instalação da original ou mostra a caixa
 * do sistema e o jogo não começa). Da ISO convertida, a entrada com conversor (Conv_FormatoDe, port/x360/conv) já
 * vem na ordem do 360: é lida inteira na abertura, sem Conv_Arquivo; o resto (fluxos de som, filmes) é lido da ISO
 * a cada fread. Os menus BPE já trazem o conteúdo convertido. Folhas e animações ainda usam os ganchos do
 * jogo (port/x360/conv/conv_jogo.c). Um arquivo de mods/ ou de uma pasta solta (sem ISO) está no formato do PS2 e
 * o que tem conversor se converte ao abrir (Iso_DeArquivo); um pacote já convertido é atendido antes da pasta. O arquivo
 * aberto é um IsoArq do vetor sAbertos, e as funções de stdio do shim (Port_X360Fread...) reconhecem um IsoArq
 * pelo endereço e mandam o resto para a CRT. Caminho sob a raiz que não é do disco (fases e músicas de fora,
 * port/src/plat_stages.c, plat_songs.c) vai para o arquivo de verdade.
 * Só leitura. Mais de uma thread lê: Iso_Iniciar roda na main antes das threads e já lê as tabelas dos três AFS.
 * A ISO tem dois handles, cada um
 * com a sua trava: o comum (o jogo, o filme, o boot) e o da thread de leitura dos fluxos de som (som/fluxo.c,
 * Iso_LeitoraPropria), para que a leitura de um bloco de som não segure a trava que a thread do jogo pega. Abrir uma
 * entrada do AFS na thread do jogo (o Port_FilePath de cada ADXT_Start*) não espera leitura de outra thread: a tabela
 * lida não tem trava e a tabela dos abertos tem a trava dela (F6, plano/F6/05.md, "A thread do jogo sem esperar").
 */
#include <xtl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "diario.h"
#include "iso360.h"
#include "conv.h"
#include "iso_imagem.h"
#include "hibrido.h"
#include "hibrido_carga.h"
#include "mods360.h"
#define ISO_ARQUIVOS_SOMENTE_LEITURA
#include "iso_arquivos360.h"
#include "f2/blocos.h"

void Port_Abortar(void);
int Filme360_BlocoKb(void); /* f2/filme360.c: BT3_FILME e BT3_FILME_BLOCO_KB */

#define SETOR 2048
#define MAX_ABERTOS 64
#define MARCA_POS 0x3DF400 /* a marca da ISO convertida: na folga do cabeçalho de DATA/PZS3US0.AFS, zerada na original */
#define MARCA_TAM 512

typedef struct IsoArq {
    int usado;
    int mod;
    const conv_u8 *semantica;
    __int64 ini;            /* posição na ISO */
    long tam, pos;
    unsigned char *dados;   /* convertido (lido inteiro), ou NULL: lido da ISO a cada fread */
    Blocos *blocos;         /* (F6, etapa 6) um filme com BT3_FILME=1: lido em blocos, o seguinte adiantado (f2/blocos.c) */
    int filme;              /* 1: um .PSS com BT3_FILME=1 (os blocos se abrem na primeira leitura; 2: não abriram) */
    char nome[16];
} IsoArq;

typedef struct Afs { volatile int lido; __int64 ini; unsigned n; unsigned *tab; } Afs; /* tab: deslocamento e tamanho */

static IsoArquivos sArquivos;
static IsoConjunto sConjunto,sConjuntoLeitora;
static HANDLE sIso = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION sTrava;       /* o handle comum (cada ler()) e a carga das tabelas dos AFS */
/* (F6) o handle da thread de leitura dos fluxos de som: só ela lê por ele (ler() reconhece a thread), com a trava
   dele; a leitura de um bloco (até 98 ms medidos no console) não segura a sTrava */
static HANDLE sIsoLeitora = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION sTravaLeitora;
static volatile int sTemLeitora;
static volatile DWORD sLeitora;       /* a thread dela (GetCurrentThreadId) */
static CRITICAL_SECTION sTravaTabela; /* sAbertos: só a escolha e a volta de um lugar, sem E/S */
static int sIniciado;
static int sRecusada; /* ISO_* do iso360.h: o jogo não começa se houver recusa */
static __int64 sIsoTam, sVolumeTam;
static unsigned sRaizLba, sRaizTam;
static Afs sAfs[4];
static int sBT4;
static IsoArq sAbertos[MAX_ABERTOS];
static char sNomeIso[512];

static double ms_desde(LARGE_INTEGER antes) {
    LARGE_INTEGER agora, f;
    QueryPerformanceCounter(&agora);
    QueryPerformanceFrequency(&f);
    return (double)(agora.QuadPart - antes.QuadPart) * 1000.0 / (double)f.QuadPart;
}

/* (F5, etapa 8, picos) as leituras do disco desde a última entrega do jogo: quantas, os bytes e o tempo (o relógio do
   QueryPerformanceCounter, com a trava); o gs_d3d.cpp as junta no registro dos quadros lentos (gs_internal.h) */
unsigned gPicosIsoN;
unsigned __int64 gPicosIsoBytes, gPicosIsoTiques;

static unsigned le32(const unsigned char *p) {
    return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

#include "iso_partes.h"

/* 1: o conjunto do piloto híbrido (manifesto bt3-x360.idx de 512 bytes e partes bt3-x360.000..., iso_conjunto.c).
   A USA, o BT4 e as partes da 1.2.0 (iso_partes.h) continuam pelos handles de sempre. */
static int sConjuntoAtivo;

static int ler(__int64 pos, void *buf, unsigned long n) {
    LARGE_INTEGER p, t0 = {0}, t1;
    DWORD lidos = 0;
    BOOL ok;
    /* a thread de leitura dos fluxos pelo handle dela; as outras pelo comum */
    int propria = sTemLeitora && GetCurrentThreadId() == sLeitora;
    HANDLE h = propria ? sIsoLeitora : sIso;
    CRITICAL_SECTION *trava = propria ? &sTravaLeitora : &sTrava;
    p.QuadPart = pos;
    if (gX360Log) QueryPerformanceCounter(&t0);
    EnterCriticalSection(trava);
    if (sNPartes) {
        ok = partes_ler(propria ? 1 : 0, pos, buf, n);
        if (ok) lidos = n;
    } else if (sConjuntoAtivo) {
        ok = IsoConjunto_Ler(propria ? &sConjuntoLeitora : &sConjunto, (conv_u64)pos, buf, (unsigned)n);
        if (ok) lidos = n;
    } else {
        ok = SetFilePointerEx(h, p, NULL, FILE_BEGIN) && ReadFile(h, buf, n, &lidos, NULL);
    }
    LeaveCriticalSection(trava);
    if (gX360Log) {
        QueryPerformanceCounter(&t1);
        gPicosIsoN++;
        gPicosIsoBytes += n;
        gPicosIsoTiques += (unsigned __int64)(t1.QuadPart - t0.QuadPart);
    }
    return ok && lidos == n;
}

static void hexa(const unsigned char *p, unsigned n, char *s) {
    static const char dig[] = "0123456789abcdef";
    unsigned i;
    for (i = 0; i < n; i++) {
        s[i * 2] = dig[p[i] >> 4];
        s[i * 2 + 1] = dig[p[i] & 15];
    }
    s[n * 2] = '\0';
}

static HbManifesto sHibrido;
static int imagem_ler(void *,int,conv_u64,void *,unsigned);

/* USA: selo v4 histórico no AFS0. Modificada: selo v5 no setor de sistema, offset 80.
   Ambos têm tamanho de 64 bits e procedência; versões e posições não se confundem. */
static int tem_marca(const char *caminho) {
    static unsigned char m[MARCA_TAM];
    static char md5[33], fontes[65], exe[65];
    unsigned i, zeros = 0, zeros_antes=0, marca_pos=MARCA_POS;
    int modificada=0;
    if (!ler(MARCA_POS, m, MARCA_TAM)) {
        Diario_Escrever("iso: %s: a leitura da marca em 0x%X falhou (imagem menor que o esperado?)", caminho, MARCA_POS);
        return -1;
    }
    if (memcmp(m,"BT3X360-ISO\0\0\0\0\0",16)) {
        for(i=0;i<MARCA_TAM;i++)zeros_antes+=m[i]==0;
        marca_pos=IM_MARCA_MOD;
        if(!ler(marca_pos,m,MARCA_TAM))return -1;
        if(memcmp(m,"BT3X360-ISO\0\0\0\0\0",16)) {
    {
        int hb=Hb_Carregar(NULL,imagem_ler,(conv_u64)sIsoTam,&sHibrido);
        if(hb<0) {Diario_Escrever("iso: manifesto híbrido ou conjunto corrompido");return -1;}
        if(hb>0) {Diario_Escrever("iso: manifesto híbrido v1 autenticado, %u arquivos",sHibrido.n);return 1;}
    }
            for(i=0;i<MARCA_TAM;i++)zeros+=m[i]==0;
            if (zeros==MARCA_TAM && (sIsoTam!=3020816384U || zeros_antes==MARCA_TAM)) {
                Diario_Escrever("iso: %s: sem marca de conversão, região zerada como na original", caminho);
                return 0;
            }
            Diario_Escrever("iso: %s: sem marca de conversão reconhecida, bytes desconhecidos", caminho);
            return -1;
        }
    }
    modificada=marca_pos==IM_MARCA_MOD;
    if (le32(m + 16) != (modificada?ISO_MARCA_MOD_VERSAO:ISO_MARCA_VERSAO)) {
        Diario_Escrever("iso: conversão versão %u, esperada %u: recusada como não convertida", le32(m + 16),
                        modificada ? ISO_MARCA_MOD_VERSAO : ISO_MARCA_VERSAO);
        return -2;
    }
    if (le32(m+20)!=MARCA_TAM ||
        ((conv_u64)le32(m+24)|((conv_u64)le32(m+28)<<32))!=(conv_u64)sIsoTam ||
        (modificada && memcmp(m+144,"modificada\0",11)) ||
        (!modificada && sIsoTam!=3020816384U))return -1;
    Diario_Escrever("iso: origem %s",modificada?"modificada":"USA original");
    hexa(m + 32, 16, md5);
    hexa(m + 80, 32, fontes);
    hexa(m + 112, 32, exe);
    Diario_Escrever("iso: marca da ISO convertida em 0x%X: versão %u, marca de %u bytes, origem de %.0f bytes com MD5 "
                    "%s; fontes dos conversores %s; conv_tool %s", marca_pos, le32(m + 16), le32(m + 20),
                    (double)le32(m + 24) + (double)le32(m + 28) * 4294967296.0, md5, fontes, exe);
    return 1;
}

static Afs *afs(int n);

static int achar(const char *caminho, __int64 *ini, unsigned *tam);

#include "iso_bt4.h"

static unsigned be32(const unsigned char *p) {
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | (unsigned)p[3];
}

/* Os dois sentidos da ISO 9660 e o intervalo dentro do volume, antes de percorrer qualquer registro. */
static int registro_valido(const unsigned char *r, unsigned disponivel) {
    unsigned n = r[0], nome, lba, tam;
    if (n < 34 || n > disponivel) {
        return 0;
    }
    nome = r[32];
    lba = le32(r + 2);
    tam = le32(r + 10);
    return nome > 0 && 33 + nome <= n && r[1] == 0 && r[26] == 0 && r[27] == 0 &&
           r[28] == 1 && r[29] == 0 && r[30] == 0 && r[31] == 1 &&
           lba == be32(r + 6) && tam == be32(r + 14) && (r[25] & 0x80) == 0 &&
           (__int64)lba * SETOR <= sVolumeTam && (__int64)tam <= sVolumeTam - (__int64)lba * SETOR;
}

/* SYSTEM.CNF: valores por linha, sem depender de espaços ou de CRLF. Chaves repetidas são ambíguas. */
static int cnf_valor(const char *cnf, const char *chave, const char *valor) {
    const char *p = cnf;
    size_t nc = strlen(chave), nv = strlen(valor);
    int achou = 0;
    while (*p != '\0') {
        const char *fim = p, *v, *q;
        while (*fim != '\0' && *fim != '\r' && *fim != '\n') {
            fim++;
        }
        while (p < fim && (*p == ' ' || *p == '\t')) {
            p++;
        }
        if ((size_t)(fim - p) >= nc && memcmp(p, chave, nc) == 0) {
            q = p + nc;
            while (q < fim && (*q == ' ' || *q == '\t')) {
                q++;
            }
            if (q < fim && *q == '=') {
                v = q + 1;
                while (v < fim && (*v == ' ' || *v == '\t')) {
                    v++;
                }
                q = fim;
                while (q > v && (q[-1] == ' ' || q[-1] == '\t')) {
                    q--;
                }
                if (achou || (size_t)(q - v) != nv || memcmp(v, valor, nv) != 0) {
                    return 0;
                }
                achou = 1;
            }
        }
        p = fim;
        while (*p == '\r' || *p == '\n') {
            p++;
        }
    }
    return achou;
}

/* A identificação vem antes da marca, que só faz sentido no layout da USA conhecida. Não calcula hashes no 360:
   a autenticação integral da original continua no instalador do PC (decisão 23). */
static int imagem_ler(void *ctx,int qual,conv_u64 p,void *b,unsigned n) {
    (void)ctx;(void)qual;return ler((__int64)p,b,n);
}
static int identificar(void) {
    unsigned char pvd[SETOR];
    char cnf[1025];
    __int64 ini;
    unsigned tam;
    unsigned setores, i;
    int r, usa;
    LARGE_INTEGER tamanho;
    if (sNPartes) tamanho.QuadPart = sIsoTam;
    else if (sConjuntoAtivo) tamanho.QuadPart = (__int64)sConjunto.partes.total;
    else if (!GetFileSizeEx(sIso, &tamanho)) return ISO_ILEGIVEL;
    if (tamanho.QuadPart < 17 * SETOR) {
        return ISO_ILEGIVEL;
    }
    sIsoTam = tamanho.QuadPart;
    if (!ler(16 * SETOR, pvd, SETOR) || memcmp(pvd, "\1CD001\1", 7) != 0) {
        return ISO_ILEGIVEL;
    }
    setores = le32(pvd + 80);
    sVolumeTam = (__int64)setores * SETOR;
    if (setores < 18 || setores != be32(pvd + 84) || sIsoTam < sVolumeTam || sIsoTam % SETOR ||
        pvd[128] != 0 || pvd[129] != 8 || pvd[130] != 8 || pvd[131] != 0 ||
        !registro_valido(pvd + 156, 34) || (pvd[181] & 2) == 0) {
        return ISO_ILEGIVEL;
    }
    sRaizLba = le32(pvd + 158);
    sRaizTam = le32(pvd + 166);
    usa = memcmp(pvd + 40, "SLUS_21678", 10) == 0;
    for (i = 50; i < 72; i++) {
        usa = usa && pvd[i] == ' ';
    }
    r = achar("SYSTEM.CNF", &ini, &tam);
    if (r < 0 || (r > 0 && (tam <= 0 || tam > 1024 || !ler(ini, cnf, (unsigned long)tam)))) {
        return ISO_ILEGIVEL;
    }
    if (r == 0) {
        return usa ? ISO_ILEGIVEL : ISO_NAO_SUPORTADA;
    }
    if (memchr(cnf, '\0', (size_t)tam) != NULL) {
        return ISO_ILEGIVEL;
    }
    cnf[tam] = '\0';
    Diario_Escrever("iso: volume %.32s, %u setores; SYSTEM.CNF: %s", pvd + 40, setores, cnf);
    if (cnf_valor(cnf, "BOOT2", "cdrom0:\\SLUS_219.78;1") &&
        cnf_valor(cnf, "VER", "1.00") && cnf_valor(cnf, "VMODE", "NTSC")) {
        return bt4_identificar();
    }
    if (
        !cnf_valor(cnf, "BOOT2", "cdrom0:\\SLUS_216.78;1") ||
        !cnf_valor(cnf, "VER", "1.00") || !cnf_valor(cnf, "VMODE", "NTSC")) {
        return ISO_NAO_SUPORTADA;
    }
    /* A USA exata segue como na 1.2.0. Outro volume com o executável da USA (uma modificada, crua ou pelo
       conjunto híbrido) só passa com os dois executáveis e os índices autenticados (iso_imagem.c). */
    if (!usa || sIsoTam != (__int64)3020816384u || sVolumeTam != sIsoTam) {
        IsoImagem im;
        char erro[240];
        int ok;
        memset(&im,0,sizeof(im));im.ler=imagem_ler;im.tamanho=(conv_u64)sIsoTam;im.convertida=1;
        im.entradas=(ImEntrada *)malloc(IM_MAX_ENTRADAS*sizeof(ImEntrada));
        if(!im.entradas)return ISO_ILEGIVEL;
        ok=IsoImagem_Inventariar(&im,erro,sizeof(erro));free(im.entradas);
        if(!ok){Diario_Escrever("iso: %s",erro);return ISO_NAO_SUPORTADA;}
    }
    return ISO_OK;
}

/* 1 se o .idx é o manifesto de 512 bytes do conjunto híbrido, e não o índice das partes da 1.2.0. */
static int idx_conjunto(const char *caminho) {
    LARGE_INTEGER t;
    HANDLE h = CreateFile(caminho, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    int r;
    if (h == INVALID_HANDLE_VALUE) return 0;
    r = GetFileSizeEx(h, &t) && t.QuadPart == IP_TAM;
    CloseHandle(h);
    return r;
}

static int tentar(const char *caminho) {
    int motivo, marca;
    DWORD erro;
    size_t nc = strlen(caminho);
    bt4_limpar();
    sNPartes = 0;
    sConjuntoAtivo = 0;
    free(sHibrido.b);memset(&sHibrido,0,sizeof(sHibrido));
    if (nc >= 4 && strcmp(caminho + nc - 4, ".idx") == 0 && idx_conjunto(caminho)) {
        /* O manifesto de 512 bytes do conjunto híbrido (iso_conjunto.c); o índice da 1.2.0 tem 40 + 8 N bytes. */
        ia_iniciar(&sArquivos,NULL);
        if (!IsoConjunto_Abrir(&sConjunto,&sArquivos,caminho)) {
            Diario_Escrever("iso: conjunto %s com manifesto ou partes inválidos", caminho);
            return ISO_ILEGIVEL;
        }
        sConjuntoAtivo = 1;
        sIso = (HANDLE)sConjunto.h[0];
    } else if (nc >= 4 && strcmp(caminho + nc - 4, ".idx") == 0) {
        motivo = partes_abrir(caminho);
        if (motivo != ISO_OK) return motivo;
    } else {
        sIso = CreateFile(caminho, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (sIso == INVALID_HANDLE_VALUE) {
        erro = GetLastError();
        Diario_Escrever("iso: não abriu %s (erro %u)", caminho, (unsigned)erro);
        return erro == ERROR_FILE_NOT_FOUND || erro == ERROR_PATH_NOT_FOUND ? ISO_AUSENTE : ISO_ILEGIVEL;
    }
    motivo = identificar();
    if (motivo == ISO_OK && !sBT4) {
        marca = tem_marca(caminho);
        /* Convertida por outra versão do conversor: o usuário vê o mesmo pedido de conversão da original. */
        motivo = marca > 0 ? ISO_OK : marca == 0 || marca == -2 ? ISO_ORIGINAL : ISO_ILEGIVEL;
    }
    Diario_Escrever("iso: %s: identificação e marca, resultado %d", caminho, motivo);
    if (motivo != ISO_OK) {
        bt4_limpar();
        if (sNPartes) partes_fechar(0);
        else if (sConjuntoAtivo) IsoConjunto_Fechar(&sConjunto);
        else CloseHandle(sIso);
        sNPartes = 0;
        sConjuntoAtivo = 0;
        free(sHibrido.b);memset(&sHibrido,0,sizeof(sHibrido));
        sIso = INVALID_HANDLE_VALUE;
    }
    return motivo;
}

/* Os nomes públicos, nesta ordem: bt4-x360.idx, bt3-x360.iso, bt3-x360.iso.idx (decisão do mantenedor, 12/11/2026: com as
   duas imagens boas na pasta, abre o BT4; quem instala o BT4 por cima de uma pasta do BT3 cai no BT4). Depois, todas as
   .iso da pasta do .xex até achar uma convertida compatível. A primeira imagem boa vence, e uma recusada não esconde a
   boa que vem depois. BT3_ISO é explícito: sem outra tentativa.
   Sem nenhuma boa, a recusa mostrada não depende da ordem das tentativas: é a da primeira que não é ausente na precedência
   de antes (bt3-x360.iso, bt3-x360.iso.idx, bt4-x360.idx), e a USA original, que permite orientar a conversão, vale mais
   que qualquer outra recusa das .iso. */
void Iso_Iniciar(void) {
    WIN32_FIND_DATA d;
    HANDLE h = INVALID_HANDLE_VALUE;
    char caminho[512];
    const char *escolhido = getenv("BT3_ISO");
    int pedida = escolhido != NULL && escolhido[0] != '\0';
    int i, m_bt4 = ISO_AUSENTE, m_iso = ISO_AUSENTE, m_idx = ISO_AUSENTE, m_man = ISO_AUSENTE;
    int motivo;
    LARGE_INTEGER t0;

    if (sIniciado) {
        return;
    }
    InitializeCriticalSection(&sTrava);
    InitializeCriticalSection(&sTravaLeitora);
    InitializeCriticalSection(&sTravaTabela);
    sIniciado = 1;
    if (pedida) {
        strncpy(caminho, escolhido, sizeof(caminho) - 1);
    } else {
        /* Imagem do BT4 em partes, pelo nome próprio dela, antes das do BT3. */
        m_bt4 = tentar("game:\\" ISO_NOME_BT4_IDX);
        if (m_bt4 == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\" ISO_NOME_BT4_IDX); goto carregar; }
        /* O nome público do BT3, mesmo com outras imagens na pasta. */
        m_iso = tentar("game:\\" ISO_NOME);
        if (m_iso == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\" ISO_NOME); goto carregar; }
        /* Partes do BT3 preparadas no PC: o índice é a entrada do transporte. */
        m_idx = tentar("game:\\" ISO_NOME ".idx");
        if (m_idx == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\" ISO_NOME ".idx"); goto carregar; }
        /* O conjunto do piloto híbrido (manifesto de 512 bytes), depois dos nomes da 1.2.0. */
        m_man = tentar("game:\\" IP_MANIFESTO);
        if (m_man == ISO_OK) { sRecusada = ISO_OK; strcpy(sNomeIso, "game:\\" IP_MANIFESTO); goto carregar; }
        /* Nenhuma boa: a recusa que já se mostrava. A primeira que não é ausente, na ordem BT3, partes do BT3,
           conjunto híbrido, BT4; a recusa da imagem que está lá vale mais que a ausência de outra. */
        sRecusada = m_iso;
        strcpy(sNomeIso, "game:\\" ISO_NOME);
        if (m_idx != ISO_AUSENTE && sRecusada == ISO_AUSENTE) {
            sRecusada = m_idx;
            strcpy(sNomeIso, "game:\\" ISO_NOME ".idx");
        }
        if (m_man != ISO_AUSENTE && sRecusada == ISO_AUSENTE) {
            sRecusada = m_man;
            strcpy(sNomeIso, "game:\\" IP_MANIFESTO);
        }
        if (m_bt4 != ISO_AUSENTE && sRecusada == ISO_AUSENTE) {
            sRecusada = m_bt4;
            strcpy(sNomeIso, "game:\\" ISO_NOME_BT4_IDX);
        }
        h = FindFirstFile("game:\\*.iso", &d);
        if (h == INVALID_HANDLE_VALUE) return;
    }
    do {
        if (!pedida) {
            _snprintf(caminho, sizeof(caminho) - 1, "game:\\%s", d.cFileName);
        }
        caminho[sizeof(caminho) - 1] = '\0';
        motivo = tentar(caminho);
        if(pedida && motivo==ISO_AUSENTE && !_stricmp(caminho,"game:\\" ISO_NOME)) {
            motivo=tentar("game:\\" IP_MANIFESTO);
            strcpy(caminho,"game:\\" IP_MANIFESTO);
        }
        if (motivo == ISO_OK || sRecusada == ISO_OK || sRecusada == ISO_AUSENTE || motivo == ISO_ORIGINAL) {
            sRecusada = motivo;
            strncpy(sNomeIso, caminho, sizeof(sNomeIso) - 1);
        }
        if (motivo == ISO_OK || pedida) {
            break;
        }
    } while (FindNextFile(h, &d));
    if (h != INVALID_HANDLE_VALUE) {
        FindClose(h);
    }
    if (sRecusada != ISO_OK) {
        return;
    }
carregar:
    if(sHibrido.b)Diario_Escrever("iso: %s; carga pelo manifesto híbrido",sNomeIso);
    else Diario_Escrever("iso: %s; os arquivos com conversor já vêm convertidos: a carga só lê (sem Conv_Arquivo)", sNomeIso);
    /* (F6) as três tabelas aqui, antes das threads: a do PZS3US2.AFS (65.201 entradas, 509 KiB) era lida no primeiro
       ADX da partição 2, dentro do afs(), na thread do jogo e com a trava comum */
    QueryPerformanceCounter(&t0);
    for (i = 0; i < (sBT4 ? 4 : 3); i++) {
        afs(i);
    }
    if (sBT4) Diario_Escrever("iso: as tabelas dos quatro volumes lidas no boot em %.1f ms", ms_desde(t0));
    else Diario_Escrever("iso: as tabelas dos três AFS lidas no boot em %.1f ms", ms_desde(t0));
    if (sNPartes) partes_leitora(sNomeIso);
    else if (sConjuntoAtivo) {
        if (IsoConjunto_Abrir(&sConjuntoLeitora, &sArquivos, sNomeIso)) sIsoLeitora = (HANDLE)sConjuntoLeitora.h[0];
    } else sIsoLeitora = CreateFile(sNomeIso, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (sIsoLeitora == INVALID_HANDLE_VALUE) {
        Diario_Escrever("iso: o segundo handle (o da leitura dos fluxos de som) não abriu (erro %u): ela lê pelo comum",
                        (unsigned)GetLastError());
    }
}

/* (F6) Chamada pela thread de leitura dos fluxos de som (som/fluxo.c) ao começar: daí em diante o que ela lê da ISO vai
   pelo segundo handle, com a trava dele. Sem o segundo handle, nada muda (o comum, com a sTrava). */
void Iso_LeitoraPropria(void) {
    if (sIsoLeitora != INVALID_HANDLE_VALUE && !sTemLeitora) {
        sLeitora = GetCurrentThreadId();
        __lwsync(); /* a thread gravada antes da marca */
        sTemLeitora = 1;
        Diario_Escrever("iso: a leitura dos fluxos de som lê pelo handle dela, sem a trava comum");
    }
}

/* ISO_* do iso360.h: diferente de zero impede o início do jogo. */
int Iso_Recusada(void) {
    return sRecusada;
}

/* O caminho escolhido, inclusive quando recusado pela busca automática. */
const char *Iso_Pedida(void) {
    return sNomeIso;
}

int Iso_BT4Convertida(void) {
    return sBT4 && sRecusada == ISO_OK;
}

/* Compara um nome do caminho com o do registro (sem caixa, sem o ";1" da versão nem o "." de quem não tem
   extensão). */
static int mesmo_nome(const char *a, size_t na, const unsigned char *b, unsigned nb) {
    size_t i;
    const unsigned char *v = (const unsigned char *)memchr(b, ';', nb);
    if (v != NULL) {
        nb = (unsigned)(v - b);
    }
    if (nb > 0 && b[nb - 1] == '.') {
        nb--;
    }
    if (nb != na) {
        return 0;
    }
    for (i = 0; i < na; i++) {
        char x = a[i], y = (char)b[i];
        if (x >= 'a' && x <= 'z') {
            x = (char)(x - 32);
        }
        if (y >= 'a' && y <= 'z') {
            y = (char)(y - 32);
        }
        if (x != y) {
            return 0;
        }
    }
    return 1;
}

/* "DATA/PZS3US1.AFS" -> posição e tamanho na ISO; 0 se não há, -1 se ilegível. Registros não cruzam setores. */
static int achar(const char *caminho, __int64 *ini, unsigned *tam) {
    unsigned lba = sRaizLba, dirTam = sRaizTam;
    unsigned char setor[SETOR];
    const char *p = caminho;

    for (;;) {
        const char *fim = p;
        size_t n;
        unsigned s, achou = 0, ultimo;
        while (*fim != '\0' && *fim != '/') {
            fim++;
        }
        n = (size_t)(fim - p);
        ultimo = *fim == '\0';
        if (dirTam == 0 || dirTam > 1024 * 1024 ||
            (__int64)lba * SETOR + ((dirTam + SETOR - 1) / SETOR) * SETOR > sVolumeTam) {
            return -1;
        }
        for (s = 0; s < (dirTam + SETOR - 1) / SETOR && !achou; s++) {
            unsigned k = 0;
            if (!ler((__int64)(lba + s) * SETOR, setor, SETOR)) {
                return -1;
            }
            while (k < SETOR && setor[k] != 0) {
                unsigned len = setor[k], nl;
                unsigned disponivel = dirTam - s * SETOR;
                if (disponivel > SETOR) {
                    disponivel = SETOR;
                }
                if (k >= disponivel || !registro_valido(setor + k, disponivel - k)) {
                    return -1;
                }
                nl = setor[k + 32];
                if (mesmo_nome(p, n, setor + k + 33, nl)) {
                    int dir = (setor[k + 25] & 2) != 0;
                    if (ultimo != (unsigned)!dir) {
                        return 0; /* pasta onde se queria arquivo, ou o contrário */
                    }
                    lba = le32(setor + k + 2);
                    dirTam = le32(setor + k + 10);
                    achou = 1;
                    break;
                }
                k += len;
            }
        }
        if (!achou) {
            return 0;
        }
        if (ultimo) {
            *ini = (__int64)lba * SETOR;
            *tam = dirTam;
            return 1;
        }
        p = fim + 1;
    }
}

/* A tabela do AFS DATA/PZS3USn.AFS ("AFS\0", n, depois deslocamento e tamanho de cada entrada), lida no boot
   (Iso_Iniciar). Depois de lida, sem
   trava (a thread do jogo abre uma entrada a cada ADXT_Start* e não pode esperar a leitura de outra thread). A carga é
   sob a trava (duas threads podem pedir a primeira entrada ao mesmo tempo), e a tabela só aparece já na ordem do host,
   antes do `lido`. A trava é recursiva (seção crítica): ler() a toma de novo. */
static Afs *afs(int n) {
    static const char *nomes[3] = {"DATA/PZS3US0.AFS", "DATA/PZS3US1.AFS", "DATA/PZS3US2.AFS"};
    Afs *a = &sAfs[n];
    unsigned char cab[8];
    unsigned *tab = NULL;
    unsigned i, cont = 0;
    __int64 ini = 0;
    unsigned tam;
    if (sBT4) return a->lido && a->tab != NULL ? a : NULL;
    if (a->lido) { /* já lida: sem trava */
        __lwsync(); /* a tabela gravada antes do `lido` */
        return a->tab != NULL ? a : NULL;
    }
    EnterCriticalSection(&sTrava);
    if (a->lido) {
        LeaveCriticalSection(&sTrava);
        return a->tab != NULL ? a : NULL;
    }
    if (achar(nomes[n], &ini, &tam) <= 0 || !ler(ini, cab, 8) || memcmp(cab, "AFS", 4) != 0) {
        Diario_Escrever("iso: %s não está na ISO ou não é AFS", nomes[n]);
    } else {
        cont = le32(cab + 4);
        tab = (unsigned *)malloc((size_t)cont * 8);
        if (tab == NULL || !ler(ini + 8, tab, (unsigned long)cont * 8)) {
            Diario_Escrever("iso: tabela de %s ilegível", nomes[n]);
            free(tab);
            tab = NULL;
        } else {
            for (i = 0; i < cont * 2; i++) {
                tab[i] = le32((unsigned char *)tab + i * 4);
            }
            Diario_Escrever("iso: %s com %u entradas", nomes[n], cont);
        }
    }
    a->ini = ini;
    a->n = cont;
    a->tab = tab;
    __lwsync(); /* a tabela antes do `lido`: quem a vê sem trava a vê inteira */
    a->lido = 1;
    LeaveCriticalSection(&sTrava);
    return tab != NULL ? a : NULL;
}

/* Conv_Arquivo sobre um arquivo solto inteiro (mods/, ou dados sem ISO); falha é fatal (decisão 12: formato que não bate não segue). */
static void converter(const char *rel, unsigned char *dados, long tam, double msLer) {
    char msg[240];
    LARGE_INTEGER t0;
    unsigned char *feito = (unsigned char *)calloc((size_t)tam + 1, 1);
    QueryPerformanceCounter(&t0);
    if (feito == NULL) {
        Diario_Escrever("iso: %s (%ld bytes): sem memória para a marcação", rel, tam);
        Port_Abortar();
    }
    if (Conv_Arquivo(rel, (conv_u8 *)dados, (conv_ofs)tam, feito, msg, sizeof(msg)) < 0) {
        Diario_Escrever("iso: conversão de %s: %s", rel, msg);
        Port_Abortar();
    }
    free(feito);
    /* de onde vem a pausa da carga (decisão 18): leitura ou conversão */
    Diario_Escrever("iso: %s, %ld bytes: leitura %.1f ms, conversão %.1f ms", rel, tam, msLer, ms_desde(t0));
}

static IsoArq *novo(__int64 ini, long tam) {
    int i;
    IsoArq *r = NULL;
    EnterCriticalSection(&sTravaTabela); /* um lugar (não a sTrava: ela fica pega durante uma leitura) */
    for (i = 0; i < MAX_ABERTOS; i++) {
        if (!sAbertos[i].usado) {
            r = &sAbertos[i];
            r->usado = 1;
            break;
        }
    }
    LeaveCriticalSection(&sTravaTabela);
    if (r == NULL) {
        Diario_Escrever("iso: mais de %d arquivos abertos", MAX_ABERTOS);
        return NULL;
    }
    r->mod = 0;
    r->semantica = NULL;
    r->ini = ini;
    r->tam = tam;
    r->pos = 0;
    r->dados = NULL;
    r->blocos = NULL;
    r->filme = 0;
    r->nome[0] = '\0';
    return r;
}

/* (F6, etapa 6) Um filme do disco (disc/DATA/<nome>.PSS): com BT3_FILME=1, lido em blocos de BT3_FILME_BLOCO_KB (256) pela
   thread de leitura do blocos.c, na thread de hardware 1 (a irmã da main, que só vigia; a 4 e a 5 são do áudio e não
   fazem E/S). Cada pedaço de 64 KB de um bloco é um ler(), com a trava: as outras leituras da ISO esperam no máximo
   um pedaço. Quem lê (o decodificador, na thread do jogo) só copia da memória, e espera só se o bloco não chegou. */
#define FILME_HW 1
static int eh_filme(const char *rel) {
    size_t n = strlen(rel);
    return strncmp(rel, "disc/", 5) == 0 && n > 4 && _stricmp(rel + n - 4, ".PSS") == 0 && strrchr(rel, '/') != NULL;
}
static int ler_blocos(void *ctx, long pos, void *buf, long n) {
    IsoArq *r = (IsoArq *)ctx;
    return ler(r->ini + pos, buf, (unsigned long)n);
}

/* a espera da thread do jogo pelos blocos do filme aberto, somada (Filme360: a parte "leitura" de cada imagem); 0 sem
   filme em blocos. Da thread que lê (os contadores da espera são dela). */
static IsoArq *sFilmeBlocos;
int Iso_FilmeEspera(double *ms, unsigned *esperas) {
    BlocosConta c;
    if (sFilmeBlocos == NULL || sFilmeBlocos->blocos == NULL) {
        return 0;
    }
    Blocos_Conta(sFilmeBlocos->blocos, &c);
    *ms = c.msEspera;
    *esperas = c.esperas;
    return 1;
}

/* (Pendência 34) A pré-carga da seleção de personagens e de arenas. Cada movimento do cursor abria um arquivo novo
   (retrato, prévia), lido inteiro na thread do jogo; às vezes o disco demorava 60 a 114 ms (a música lê do mesmo HD) e o
   quadro esperava junto. Ao entrar na tela, o bloco de entradas é lido de uma vez para a memória (Iso_Precarregar), o
   Iso_Abrir copia dali, e na saída tudo volta (Iso_PrecargaLiberar). Só as entradas que o Iso_Abrir já leria inteiras
   (as que têm conversor); um teto de memória para o bloco. */
#define PRECARGA_TETO (24L * 1024 * 1024)
/* (13/11/2026) BT4: as prévias das 99 arenas (0x6B9 a 0x71B, ~13 MB) e os retratos dos 250 personagens (0x71C a 0x815,
   ~14 MB) do pzs4us1. Teto maior e um teto por arquivo: o 0x815 tem 4 MB e não é retrato. */
#define PRECARGA_TETO_BT4 (32L * 1024 * 1024)
#define PRECARGA_ARQ_BT4 (512L * 1024)
static unsigned char **sPre;
static long *sPreTam;
static int sPreParte = -1, sPrePrimeiro, sPreN;

void Iso_PrecargaLiberar(void) {
    int i;
    if (sPre == NULL) {
        return;
    }
    for (i = 0; i < sPreN; i++) {
        free(sPre[i]);
    }
    free(sPre);
    free(sPreTam);
    sPre = NULL;
    sPreTam = NULL;
    sPreParte = -1;
    sPreN = 0;
}

void Iso_Precarregar(int parte, int primeiro, int ultimo) {
    LARGE_INTEGER t0;
    Afs *a;
    char rel[32];
    long total = 0;
    int i, n, lidos = 0;

    Iso_PrecargaLiberar();
    if (!sIniciado) {
        Iso_Iniciar();
    }
    if (sRecusada || sIso == INVALID_HANDLE_VALUE || parte < 0 || parte > 2 || ultimo < primeiro) {
        return;
    }
    a = afs(parte);
    if (a == NULL) {
        return;
    }
    if ((unsigned)ultimo >= a->n) {
        ultimo = (int)a->n - 1;
    }
    n = ultimo - primeiro + 1;
    if (n <= 0) {
        return;
    }
    sPre = (unsigned char **)calloc((size_t)n, sizeof(*sPre));
    sPreTam = (long *)calloc((size_t)n, sizeof(*sPreTam));
    if (sPre == NULL || sPreTam == NULL) {
        free(sPre);
        free(sPreTam);
        sPre = NULL;
        sPreTam = NULL;
        return;
    }
    sPreParte = parte;
    sPrePrimeiro = primeiro;
    sPreN = n;
    QueryPerformanceCounter(&t0);
    for (i = 0; i < n; i++) {
        long tam = (long)a->tab[(primeiro + i) * 2 + 1];
        _snprintf(rel, sizeof(rel) - 1, sBT4 ? "pzs4us%d/%05d.bin" : "pzs3us%d/%05d.bin", parte, primeiro + i);
        rel[sizeof(rel) - 1] = 0;
        /* (no BT3 só as entradas que o Iso_Abrir já leria inteiras, as que têm conversor; no BT4 a imagem já vem
           convertida, e o Iso_Abrir serve da pré-carga qualquer entrada do bloco) */
        if (tam <= 0 || (sBT4 ? tam > PRECARGA_ARQ_BT4 || total + tam > PRECARGA_TETO_BT4
                              : Conv_FormatoDe(rel) == NULL || total + tam > PRECARGA_TETO)) {
            continue;
        }
        sPre[i] = (unsigned char *)malloc((size_t)tam);
        if (sPre[i] == NULL || !ler(a->ini + a->tab[(primeiro + i) * 2], sPre[i], (unsigned long)tam)) {
            free(sPre[i]);
            sPre[i] = NULL;
            continue;
        }
        sPreTam[i] = tam;
        total += tam;
        lidos++;
    }
    Diario_Escrever("iso: pré-carga de pzs%dus%d/%05d a %05d: %d arquivos, %ld KB em %.1f ms", sBT4 ? 4 : 3, parte,
                    primeiro, ultimo, lidos, total >> 10, ms_desde(t0));
}

/* rel: o caminho sob a raiz de dados, com '/' ("pzs3us1/00042.bin", "disc/SLUS_216.78"). NULL se não há, e
   ISO_SEM se não há ISO (aí o chamador abre o arquivo de verdade). */
/* BT4: toda abertura recusada vai ao diário (a carga que fica esperando um arquivo não existente mostrava só tela
   preta); com BT3_LOG_ABRIR=1, também cada abertura aceita, com o tamanho. Só log, nenhuma mudança de comportamento. */
static int log_abrir(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("BT3_LOG_ABRIR");
        v = e != NULL && e[0] == '1';
    }
    return v;
}

static void *abrir_bt4_log(const char *rel, void *r, long tam) {
    if (r == NULL) {
        Diario_Escrever("iso: BT4 recusou abrir %s", rel);
    } else if (log_abrir() && r != (void *)-1) {
        Diario_Escrever("iso: BT4 abriu %s (%ld bytes)", rel, tam);
    } else if (log_abrir()) {
        Diario_Escrever("iso: BT4 %s fora da imagem (arquivo de verdade)", rel);
    }
    return r;
}

static void *abrir_interno(const char *rel, long *ptam);

void *Iso_Abrir(const char *rel) {
    long tam = -1;
    void *r = abrir_interno(rel, &tam);
    return sBT4 ? abrir_bt4_log(rel, r, tam) : r;
}

static void *abrir_interno(const char *rel, long *ptam) {
    __int64 ini;
    unsigned tam;
    int part = -1, ent = -1;
    char resto[8];
    IsoArq *r;

    if (!sIniciado) {
        Iso_Iniciar();
    }
    if (sRecusada) {
        return NULL; /* (o jogo nem começa; por garantia, nada da ISO recusada) */
    }
    if (sBT4 && strncmp(rel, "mods/", 5) == 0) return NULL;
    if (!strncmp(rel, "mods/", 5)) {
        const conv_u8 *e = Mods360_Achar(rel + 5);
        if (e) {
            const conv_u8 *a = e + 128;
            r = novo((__int64)Hb_Ler64(a + 8), (long)Hb_Ler32(a + 16));
            if (!r) return NULL;
            r->mod = 1;
            if (Conv_FormatoDe(rel + 5)) {
                r->semantica = a;
                strncpy(r->nome, rel + 5, sizeof(r->nome) - 1);
                r->dados = (unsigned char *)malloc((size_t)r->tam + 1);
                if (!r->dados || !Mods360_Ler(r->ini, r->dados, r->tam) ||
                    !Hb_ConferirEntrada(a, r->dados, r->tam)) {
                    Diario_Escrever("mods: falha de integridade na abertura: %s",rel + 5);Port_Abortar();
                }
            } else if (!Mods360_Conferir(e)) {
                Diario_Escrever("mods: falha de integridade na abertura: %s",rel + 5);Port_Abortar();
            }
            return r;
        }
        return (void *)-1;
    }
    if (sIso == INVALID_HANDLE_VALUE) {
        return (void *)-1;
    }
    if (strncmp(rel, "disc/", 5) == 0) {
        if (achar(rel + 5, &ini, &tam) <= 0) {
            return NULL;
        }
    } else if (sBT4 && bt4_cauda_achar(rel, &ini, &tam)) {
        /* Metadados já autenticados, pela mesma API usada para as entradas. */
    } else if (sBT4 && strlen(rel) == 17 &&
               sscanf(rel, "pzs4us%1d/%5d.%3s", &part, &ent, resto) == 3 && part >= 0 && part <= 3 &&
               strcmp(resto, "bin") == 0) {
        Afs *a = afs(part);
        if (a == NULL || ent < 0 || (unsigned)ent >= a->n) return NULL;
        ini = a->ini + a->tab[ent * 2];
        tam = (long)a->tab[ent * 2 + 1];
    } else if (sscanf(rel, "pzs3us%1d/%5d.%3s", &part, &ent, resto) == 3 && part >= 0 && part <= 2 &&
               strcmp(resto, "bin") == 0) {
        Afs *a;
        if (sBT4) return NULL;
        a = afs(part);
        if (a == NULL || ent < 0 || (unsigned)ent >= a->n) {
            return NULL;
        }
        ini = a->ini + a->tab[ent * 2];
        tam = a->tab[ent * 2 + 1];
    } else {
        return (void *)-1; /* sob a raiz mas não do disco (fases, músicas de fora): o arquivo de verdade */
    }
    if(tam>0x7fffffffU) {
        Diario_Escrever("iso: entrada individual acima de 2 GiB: %s",rel);return NULL;
    }
    *ptam = (long)tam;
    r = novo(ini, (long)tam);
    if (r == NULL) {
        return NULL;
    }
    /* (pendência 34, BT4) a entrada que está na pré-carga da seleção vem da memória, inteira; as outras seguem lidas da
       ISO a cada fread */
    if (sBT4 && sPre != NULL && part == sPreParte && ent >= sPrePrimeiro && ent < sPrePrimeiro + sPreN &&
        sPre[ent - sPrePrimeiro] != NULL && sPreTam[ent - sPrePrimeiro] == tam) {
        r->dados = (unsigned char *)malloc((size_t)tam + 1);
        if (r->dados != NULL) {
            memcpy(r->dados, sPre[ent - sPrePrimeiro], (size_t)tam);
            Diario_Escrever("iso: %s, %ld bytes: da pré-carga", rel, tam);
            return r;
        }
    }
    if(sHibrido.b && strncmp(rel,"disc/",5)) {
        r->semantica=Hb_Entrada(&sHibrido,(unsigned)part,(unsigned)ent);
        if(!r->semantica || Hb_Ler64(r->semantica+8)!=(conv_u64)ini || Hb_Ler32(r->semantica+16)!=tam) {
            Diario_Escrever("iso: arquivo fora do contrato híbrido: %s",rel);Port_Abortar();
        }
        strncpy(r->nome,rel,sizeof(r->nome)-1);r->nome[sizeof(r->nome)-1]=0;
    }
    if (!sBT4 && Conv_FormatoDe(rel) != NULL) { /* lido inteiro como antes, para a carga ler da memória; já convertido */
        LARGE_INTEGER t0;
        QueryPerformanceCounter(&t0);
        r->dados = (unsigned char *)malloc((size_t)tam + 1);
        if (r->dados != NULL && sPre != NULL && part == sPreParte && ent >= sPrePrimeiro && ent < sPrePrimeiro + sPreN &&
            sPre[ent - sPrePrimeiro] != NULL && sPreTam[ent - sPrePrimeiro] == tam) {
            memcpy(r->dados, sPre[ent - sPrePrimeiro], (size_t)tam); /* (pendência 34: sem disco) */
            Diario_Escrever("iso: %s, %ld bytes: da pré-carga", rel, tam);
            return r;
        }
        if (r->dados == NULL || !ler(ini, r->dados, (unsigned long)tam)) {
            Diario_Escrever("iso: %s (%ld bytes): sem memória ou leitura falhou", rel, tam);
            Port_Abortar();
        }
        if(r->semantica && !Hb_ConferirEntrada(r->semantica,r->dados,tam)) {
            Diario_Escrever("iso: hash do arquivo híbrido mudou: %s",rel);Port_Abortar();
        }
        Diario_Escrever("iso: %s, %ld bytes: leitura %.1f ms (da ISO convertida, sem conversão)", rel, tam,
                        ms_desde(t0));
    } else if (eh_filme(rel) && Filme360_BlocoKb() > 0) {
        r->filme = 1; /* (os blocos na primeira leitura: o handle do jogo, aberto pelo ADXF, não lê com BT3_FILME) */
        _snprintf(r->nome, sizeof(r->nome) - 1, "%s", strrchr(rel, '/') + 1);
    }
    return r;
}

/* Um arquivo de verdade sob a raiz (mods/, ou dados soltos sem ISO) que tem conversor: lido inteiro e convertido,
   como a entrada da ISO. NULL se não deu para ler; o chamador fecha f. */
void *Iso_DeArquivo(FILE *f, const char *rel) {
    LARGE_INTEGER t0;
    IsoArq *r;
    long tam;
    if (!sIniciado) {
        Iso_Iniciar();
    }
    QueryPerformanceCounter(&t0);
    if (fseek(f, 0, SEEK_END) != 0 || (tam = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        return NULL;
    }
    r = novo(0, tam);
    if (r == NULL) {
        return NULL;
    }
    r->dados = (unsigned char *)malloc((size_t)tam + 1);
    if (r->dados == NULL || fread(r->dados, 1, (size_t)tam, f) != (size_t)tam) {
        Diario_Escrever("iso: %s (%ld bytes, arquivo solto): sem memória ou leitura falhou", rel, tam);
        Port_Abortar();
    }
    converter(rel, r->dados, tam, ms_desde(t0));
    return r;
}

int Iso_Eh(const void *f) {
    return (const IsoArq *)f >= sAbertos && (const IsoArq *)f < sAbertos + MAX_ABERTOS;
}

size_t Iso_Ler(void *buf, size_t tam, size_t n, void *f) {
    IsoArq *r = (IsoArq *)f;
    size_t quer = tam * n, tem;
    if (tam == 0 || n == 0 || r->pos >= r->tam) {
        return 0;
    }
    tem = (size_t)(r->tam - r->pos);
    if (quer > tem) {
        quer = tem - tem % tam; /* só itens inteiros */
    }
    if (r->filme == 1 && r->blocos == NULL) {
        r->blocos = Blocos_Abrir(ler_blocos, r, r->tam, (long)Filme360_BlocoKb() * 1024, FILME_HW);
        r->filme = r->blocos != NULL ? 1 : 2;
        sFilmeBlocos = r->blocos != NULL ? r : sFilmeBlocos;
        Diario_Escrever("iso: %s, %ld bytes: em blocos de %d KB, o seguinte adiantado na thread de hardware %d%s", r->nome,
                        r->tam, Filme360_BlocoKb(), FILME_HW, r->blocos == NULL ? " (SEM MEMÓRIA: lido a cada fread)" : "");
    }
    if (r->dados != NULL) {
        memcpy(buf, r->dados + r->pos, quer);
    } else if (r->blocos != NULL) {
        long g = Blocos_Ler(r->blocos, r->pos, buf, (long)quer);
        if (g < 0) {
            return 0;
        }
        quer = (size_t)g - (size_t)g % tam;
    } else if (quer > 0 && !(r->mod ? Mods360_Ler(r->ini + r->pos, buf, (unsigned)quer) :
                           ler(r->ini + r->pos, buf, (unsigned long)quer))) {
        return 0;
    }
    if(r->semantica && r->dados && quer) {
        if(!r->mod && (r->pos || quer!=(size_t)r->tam)) {
            Diario_Escrever("iso: carga parcial fora do piloto: %s",r->nome);Port_Abortar();
        }
        Port_HbCarga(r->nome,buf,(unsigned)quer,Hb_Ler32(r->semantica+20));
    }
    r->pos += (long)quer;
    return quer / tam;
}

int Iso_Posicionar(void *f, long desl, int origem) {
    IsoArq *r = (IsoArq *)f;
    long p = origem == SEEK_SET ? desl : origem == SEEK_CUR ? r->pos + desl : r->tam + desl;
    if (p < 0) {
        return -1;
    }
    r->pos = p;
    return 0;
}

long Iso_Posicao(void *f) {
    return ((IsoArq *)f)->pos;
}

int Iso_Fechar(void *f) {
    IsoArq *r = (IsoArq *)f;
    if (r->blocos != NULL) {
        BlocosConta c;
        Blocos_Conta(r->blocos, &c);
        Diario_Escrever("iso: %s em blocos: %u blocos lidos na thread de leitura (%.1f ms por bloco, pior %.1f), %u faltas; a "
                        "thread do jogo esperou %u vezes, %.1f ms ao todo (pior %.1f)", r->nome, c.blocos,
                        c.blocos ? c.msLeitura / c.blocos : 0.0, c.msLeituraPior, c.faltas, c.esperas, c.msEspera,
                        c.msEsperaPior);
        Blocos_Fechar(r->blocos);
        r->blocos = NULL;
        if (sFilmeBlocos == r) {
            sFilmeBlocos = NULL;
        }
    }
    free(r->dados);
    r->dados = NULL;
    EnterCriticalSection(&sTravaTabela); /* o lugar volta (não a sTrava, como no novo()) */
    r->usado = 0;
    LeaveCriticalSection(&sTravaTabela);
    return 0;
}

int Iso_Caractere(void *f) {
    unsigned char c;
    return Iso_Ler(&c, 1, 1, f) == 1 ? c : EOF;
}

/* Identidade original autenticada pelo instalador, sem reler a ISO inteira no boot. */
int Iso_BaseMods(conv_u8 base[32]) {
    unsigned char m[MARCA_TAM];
    if (sHibrido.b) {memcpy(base,sHibrido.b+40,32);return 1;}
    if (sIso == INVALID_HANDLE_VALUE || !ler(MARCA_POS,m,sizeof(m)) ||
        memcmp(m,"BT3X360-ISO\0\0\0\0\0",16) || le32(m+16)!=ISO_MARCA_VERSAO) return 0;
    Mod_BaseUsa(base);return 1;
}
