/* Adaptador FATX do núcleo C89. Nenhuma E/S na thread que apresenta ou nas 4 e 5. */
#include <xtl.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include "iso_instalar.h"
#include "iso360.h"
#include "iso_conv.h"
#include "iso_selo.h"
#include "diario.h"
#include "iso_arquivos360.h"
/* A leitura dos índices é antecipada e fica em cache imutável após iniciar().
   Na passagem sequencial o lote vem inteiro da original, num ReadFile só, e o
   cache é comparado com ele: nada é emendado por memcpy no meio de um buffer
   que recebe DMA (a primeira passagem no console, 29/10, autenticou errado). */
#define MAX_META 32
typedef struct Meta {
    conv_u64 pos;
    unsigned n;
    conv_u8 *buf;
} Meta;
/* ms e bytes por arquivo: [0] original ou gravação, [1] releitura do temporário. */
typedef struct Operacao {
    HANDLE pedir, pronto, thread;
    int parar, pendente, ok, escrita, qual;
    conv_u64 pos;
    unsigned n;
    void *buf;
    void *dono;
    IsoSha sha;
    DWORD ms[2], hash_ms;
    conv_u32 bytes[2];
} Operacao;
typedef struct Instalar {
    HANDLE origem;
    IsoArquivos arquivos;
    IsoConjunto saida;
    conv_u64 total;
    Meta meta[MAX_META];
    unsigned nmeta;
    int fluxo;
    Operacao leitora, escritora;
} Instalar;
static volatile LONG sFase, sPorcento, sHibrido;
static conv_u32 sMaximo; /* o maior já mostrado; só a thread da conversão escreve */
int IsoInstalar_Hibrido(void) {return (int)InterlockedCompareExchange(&sHibrido,0,0);}
static char sRecusado[32];
const char *IsoInstalar_Recusado(void) {return sRecusado;}
/* Contagem por categoria para a tela, publicada campo a campo com Interlocked (a tela só lê). */
static volatile LONG sTotal[IC_NCATS], sFeito[IC_NCATS], sAtual = -1, sBatidas, sVerif, sVerifTotal, sVerifBlocos, sPasse, sPasseTotal,
    sPasseBlocos;
static const char *const sEtapas[5] = {"identificar", "copiar", "converter", "verificar", "publicar"};
static int sEtapa = -1;
static DWORD sEtapaInicio;
static int tamanho(void *ctx, int qual, conv_u64 *n) {
    Instalar *c = (Instalar *)ctx;
    LARGE_INTEGER t;
    if (qual) {*n=c->saida.partes.total;return 1;}
    if (!GetFileSizeEx(c->origem, &t) || t.QuadPart < 0)
        return 0;
    *n = c->total = (conv_u64)t.QuadPart;
    return 1;
}
static int ler_direto(Instalar *c, int qual, conv_u64 pos, void *buf, unsigned n) {
    LARGE_INTEGER p;
    DWORD lidos = 0;
    HANDLE h = c->origem;
    if (qual) return IsoConjunto_Ler(&c->saida,pos,buf,n);
    p.QuadPart = pos;
    return SetFilePointerEx(h, p, NULL, FILE_BEGIN) && ReadFile(h, buf, n, &lidos, NULL) && lidos == n;
}
static int ler(void *ctx, int qual, conv_u64 pos, void *buf, unsigned n) {
    Instalar *c = (Instalar *)ctx;
    unsigned i;
    conv_u8 *dest = (conv_u8 *)buf;
    if (qual)
        return ler_direto(c, qual == 1, pos, buf, n);
    if (!c->fluxo) {
        Meta *m;
        for (i = 0; i < c->nmeta; i++)
            if (c->meta[i].pos == pos && c->meta[i].n == n) {
                memcpy(buf, c->meta[i].buf, n);
                return 1;
            }
        if (c->nmeta == MAX_META || n > 1024U * 1024U)
            return 0;
        m = c->meta + c->nmeta;
        m->buf = (conv_u8 *)malloc(n);
        if (!m->buf)
            return 0;
        m->pos = pos;
        m->n = n;
        c->nmeta++;
        if (!ler_direto(c, 0, pos, m->buf, n))
            return 0;
        memcpy(buf, m->buf, n);
        return 1;
    }
    if (!ler_direto(c, 0, pos, dest, n))
        return 0;
    /* Os índices usados no inventário precisam ser os bytes autenticados. */
    for (i = 0; i < c->nmeta; i++) {
        const Meta *m = c->meta + i;
        conv_u64 a = m->pos > pos ? m->pos : pos, b = m->pos + m->n < pos + n ? m->pos + m->n : pos + n;
        if (a < b && memcmp(dest + (a - pos), m->buf + (a - m->pos), (size_t)(b - a))) {
            Diario_Escrever("conversão: índice em cache difere da original em %u, lote em %u", (unsigned)a,
                            (unsigned)pos);
            return 0;
        }
    }
    return 1;
}
static int gravar(void *ctx, conv_u64 pos, const void *buf, unsigned n) {
    Instalar *c = (Instalar *)ctx;
    return IsoConjunto_Gravar(&c->saida,pos,buf,n);
}
/* Chamadas síncronas em handles distintos, sobrepostas por duas threads:
   não dependem de extensões OVERLAPPED de arquivo ausentes em alguns XDKs. */
static DWORD WINAPI trabalhar(LPVOID p) {
    Operacao *o = (Operacao *)p;
    for (;;) {
        DWORD inicio;
        if (WaitForSingleObject(o->pedir, INFINITE) != WAIT_OBJECT_0)
            return 1;
        if (o->parar)
            return 0;
        inicio = GetTickCount();
        if (o->escrita) {
            IsoSha_Atualizar(&o->sha, o->buf, o->n);
            o->hash_ms += GetTickCount() - inicio;
            inicio = GetTickCount();
            o->ok = gravar(o->dono, o->pos, o->buf, o->n);
        } else {
            o->ok = ler(o->dono, o->qual, o->pos, o->buf, o->n);
        }
        o->ms[o->qual] += GetTickCount() - inicio;
        if (o->ok)
            o->bytes[o->qual] += o->n;
        SetEvent(o->pronto);
    }
}
static int abrir_operacao(Instalar *c, Operacao *o, int escrita) {
    o->dono = c;
    o->escrita = escrita;
    IsoSha_Iniciar(&o->sha);
    o->pedir = CreateEvent(NULL, FALSE, FALSE, NULL);
    o->pronto = CreateEvent(NULL, FALSE, FALSE, NULL);
    if (!o->pedir || !o->pronto)
        return 0;
    o->thread = CreateThread(NULL, 64 * 1024, trabalhar, o, CREATE_SUSPENDED, NULL);
    if (!o->thread)
        return 0;
    /* A 1 é irmã da main (0); a 3 é irmã da conversão (2). O hash pesado
       da saída fica no outro núcleo físico, enquanto a 3 espera E/S. */
    XSetThreadProcessor(o->thread, escrita ? 1 : 3);
    ResumeThread(o->thread);
    return 1;
}
static int esperar(Operacao *o) {
    int ok;
    if (!o->pendente)
        return 1;
    ok = WaitForSingleObject(o->pronto, INFINITE) == WAIT_OBJECT_0 && o->ok;
    o->pendente = 0;
    return ok;
}
static int pedir(Operacao *o, int qual, conv_u64 pos, void *buf, unsigned n) {
    if (o->pendente)
        return 0;
    o->qual = qual;
    o->pos = pos;
    o->buf = buf;
    o->n = n;
    o->pendente = 1;
    if (!SetEvent(o->pedir)) {
        o->pendente = 0;
        return 0;
    }
    return 1;
}
static int antecipar(void *ctx, int qual, conv_u64 pos, void *buf, unsigned n) {
    return pedir(&((Instalar *)ctx)->leitora, qual, pos, buf, n);
}
static int esperar_leitura(void *ctx) { return esperar(&((Instalar *)ctx)->leitora); }
static int enviar(void *ctx, conv_u64 pos, const void *buf, unsigned n) {
    return pedir(&((Instalar *)ctx)->escritora, 0, pos, (void *)buf, n);
}
static int esperar_gravacao(void *ctx) { return esperar(&((Instalar *)ctx)->escritora); }
static void hash_saida(void *ctx, conv_u8 *hash) {
    Instalar *c=(Instalar *)ctx;
    IsoSha_Final(&c->escritora.sha,hash);memcpy(c->saida.partes.sha,hash,32);
}
static void *alocar(unsigned n) { return _aligned_malloc(n, 128); }
static void liberar(void *p) { _aligned_free(p); }
static conv_u32 relogio(void) { return (conv_u32)GetTickCount(); }
static void fechar_operacao(Operacao *o) {
    if (o->thread) {
        esperar(o);
        o->parar = 1;
        SetEvent(o->pedir);
        WaitForSingleObject(o->thread, INFINITE);
        CloseHandle(o->thread);
    }
    if (o->pedir)
        CloseHandle(o->pedir);
    if (o->pronto)
        CloseHandle(o->pronto);
}
static int espaco(void *ctx) {
    ULARGE_INTEGER livre, total, disponivel;
    Instalar *c=(Instalar *)ctx;
    return GetDiskFreeSpaceEx("game:\\", &livre, &total, &disponivel) &&
           livre.QuadPart >= c->total+1024U*1024U;
}
static int iniciar(void *ctx) {
    Instalar *c = (Instalar *)ctx;
    const char *teste;
    conv_u32 limite=IP_LIMITE;
#ifdef _MSC_VER /* (o getenv é o de posix360.c, que lê o environment.txt) */
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
    teste=getenv("BT3_TESTE_PARTE_MIB");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    if(teste && *teste) {
        unsigned mib=(unsigned)atoi(teste);
        if(mib<128 || mib>4095)return 0;
        limite=mib*1024U*1024U;
        if(limite>IP_LIMITE)return 0;
    }
    ia_iniciar(&c->arquivos,"game:\\");
    if(!IsoConjunto_Criar(&c->saida,&c->arquivos,c->total,limite,c->total>limite))return 0;
    c->fluxo=1;return 1;
}
static int dimensionar(void *ctx,conv_u64 n) {
    Instalar *c=(Instalar *)ctx;c->total=n;return 1;
}
static void aviso_hibrido(void *ctx,const char *msg) {
    (void)ctx;Diario_Escrever("%s",msg);
    /* A tela já apresenta as mensagens do processo de instalação. */
    InterlockedExchange(&sHibrido,1);
}
static int reabrir(void *ctx) {return IsoConjunto_Reabrir(&((Instalar *)ctx)->saida);}
/* Compara literalmente todos os índices antecipados, inclusive a tabela de
   65.201 entradas do AFS2, mesmo onde a amostragem de lacunas não passa. */
static int conferir_indices(void *ctx, conv_u64 *relidos) {
    Instalar *c = (Instalar *)ctx;
    conv_u8 buf[2048];
    unsigned i;
    for (i = 0; i < c->nmeta; i++) {
        const Meta *m = c->meta + i;
        unsigned p = 0;
        while (p < m->n) {
            unsigned z = m->n - p > sizeof(buf) ? sizeof(buf) : m->n - p;
            if (!ler_direto(c, 1, m->pos + p, buf, z) || memcmp(buf, m->buf + p, z))
                return 0;
            p += z;
            *relidos += z;
        }
    }
    return 1;
}
static int publicar(void *ctx) {
    return IsoConjunto_Publicar(&((Instalar *)ctx)->saida);
}
static void descartar(void *ctx) {IsoConjunto_Descartar(&((Instalar *)ctx)->saida);}
/* Tempo de parede de cada etapa no diário; fase < 0 só fecha a última. */
static void etapa(int fase) {
    DWORD agora = GetTickCount();
    if (sEtapa >= 0 && sEtapa < 5)
        Diario_Escrever("conversão: etapa %s em %u ms", sEtapas[sEtapa], (unsigned)(agora - sEtapaInicio));
    sEtapa = fase;
    sEtapaInicio = agora;
}
/* Uma porcentagem só: o núcleo informa o processo inteiro, pesado por bytes. */
static void progresso(void *ctx, int fase, conv_u32 p, conv_u32 n) {
    unsigned porcento = IsoContas_Porcento(&sMaximo, p, n);
    (void)ctx;
    if (fase != sEtapa)
        etapa(fase);
    InterlockedExchange(&sFase, fase);
    InterlockedExchange(&sPorcento, (LONG)porcento);
}
static void categorias(void *ctx, const IcContas *c) {
    int i;
    (void)ctx;
    for (i = 0; i < IC_NCATS; i++) {
        InterlockedExchange(&sTotal[i], (LONG)c->total[i]);
        InterlockedExchange(&sFeito[i], (LONG)c->feito[i]);
    }
    InterlockedExchange(&sAtual, (LONG)c->atual);
    InterlockedExchange(&sBatidas, (LONG)c->batidas);
    InterlockedExchange(&sVerif, (LONG)c->verif_mb);
    InterlockedExchange(&sVerifTotal, (LONG)c->verif_total_mb);
    InterlockedExchange(&sVerifBlocos, (LONG)c->verif_blocos);
    InterlockedExchange(&sPasse, (LONG)c->passe_mb);
    InterlockedExchange(&sPasseTotal, (LONG)c->passe_total_mb);
    InterlockedExchange(&sPasseBlocos, (LONG)c->passe_blocos);
}
/* MB decimais por segundo, a mesma unidade do modelo de tempo da nota. */
static double mbs(conv_u32 bytes, DWORD ms) { return ms ? (double)bytes / 1000.0 / (double)ms : 0.0; }
void IsoInstalar_Progresso(int *fase, unsigned *porcento) {
    *fase = (int)InterlockedCompareExchange(&sFase, 0, 0);
    *porcento = (unsigned)InterlockedCompareExchange(&sPorcento, 0, 0);
}
void IsoInstalar_Contas(IcContas *c) {
    int i;
    for (i = 0; i < IC_NCATS; i++) {
        c->total[i] = (conv_u32)InterlockedCompareExchange(&sTotal[i], 0, 0);
        c->feito[i] = (conv_u32)InterlockedCompareExchange(&sFeito[i], 0, 0);
    }
    c->atual = (int)InterlockedCompareExchange(&sAtual, 0, 0);
    c->batidas = (conv_u32)InterlockedCompareExchange(&sBatidas, 0, 0);
    c->verif_mb = (conv_u32)InterlockedCompareExchange(&sVerif, 0, 0);
    c->verif_total_mb = (conv_u32)InterlockedCompareExchange(&sVerifTotal, 0, 0);
    c->verif_blocos = (conv_u32)InterlockedCompareExchange(&sVerifBlocos, 0, 0);
    c->passe_mb = (conv_u32)InterlockedCompareExchange(&sPasse, 0, 0);
    c->passe_total_mb = (conv_u32)InterlockedCompareExchange(&sPasseTotal, 0, 0);
    c->passe_blocos = (conv_u32)InterlockedCompareExchange(&sPasseBlocos, 0, 0);
    c->extra_total = c->extra_feito = 0;
}
static int origem_reservada(const char *origem,const char *nome) {
    const char *base=origem,*p=origem;
    if(!origem)return 0;
    while(*p) {if(*p=='/' || *p=='\\')base=p+1;p++;}
    while(*base && *nome) {
        unsigned a=(unsigned char)*base++,b=(unsigned char)*nome++;
        if(a>='A' && a<='Z')a+='a'-'A';
        if(b>='A' && b<='Z')b+='a'-'A';
        if(a!=b)return 0;
    }
    return !*base && !*nome;
}
int IsoInstalar_Limpar(const char *origem) {
    DWORD erro;
    unsigned i;
    char nome[40],caminho[64];
    for(i=0;i<=IP_MAX;i++) {
        if(i==IP_MAX)strcpy(nome,"bt3-x360.itmp");
        else IsoPartes_Nome(nome,i,1);
        if(origem_reservada(origem,nome))return 0;
        sprintf(caminho,"game:\\%s",nome);
        if(!DeleteFile(caminho)) {
            erro=GetLastError();
            if(erro!=ERROR_FILE_NOT_FOUND && erro!=ERROR_PATH_NOT_FOUND)return 0;
        }
    }
    if(origem_reservada(origem,IC_TEMP))return 0;
    if (DeleteFile("game:\\" IC_TEMP))
        return 1;
    erro = GetLastError();
    return erro == ERROR_FILE_NOT_FOUND || erro == ERROR_PATH_NOT_FOUND;
}
int IsoInstalar_Executar(const char *origem) {
    Instalar c;
    IsoConvIO io;
    int r;
    unsigned i;
    char erro[240], hash[65];
    DWORD inicio = GetTickCount();
    sEtapa = -1;
    sMaximo = 0;
    InterlockedExchange(&sPorcento, 0);
    sRecusado[0]=0;InterlockedExchange(&sHibrido,0);
    memset(&c, 0, sizeof(c));
    c.origem = CreateFile(origem, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (c.origem == INVALID_HANDLE_VALUE)
        return IC_ORIGEM;
    memset(&io, 0, sizeof(io));
    io.ctx = &c;
    io.tamanho = tamanho;
    io.ler = ler;
    io.antecipar = antecipar;
    io.esperar_leitura = esperar_leitura;
    io.enviar = enviar;
    io.esperar_gravacao = esperar_gravacao;
    io.hash_saida = hash_saida;
    io.relogio = relogio;
    io.alocar = alocar;
    io.liberar = liberar;
    io.espaco = espaco;
    io.iniciar = iniciar;
    io.dimensionar = dimensionar;
    io.aviso_hibrido = aviso_hibrido;
    io.reabrir = reabrir;
    io.conferir_indices = conferir_indices;
    io.publicar = publicar;
    io.descartar = descartar;
    io.progresso = progresso;
    io.categorias = categorias;
    for (i = 0; i < IC_NCATS; i++) {
        InterlockedExchange(&sTotal[i], 0);
        InterlockedExchange(&sFeito[i], 0);
    }
    InterlockedExchange(&sAtual, -1);
    InterlockedExchange(&sBatidas, 0);
    InterlockedExchange(&sVerif, 0);
    InterlockedExchange(&sVerifTotal, 0);
    InterlockedExchange(&sVerifBlocos, 0);
    InterlockedExchange(&sPasse, 0);
    InterlockedExchange(&sPasseTotal, 0);
    InterlockedExchange(&sPasseBlocos, 0);
    progresso(&c, IC_IDENTIFICAR, 0, 1);
    if(!tamanho(&c,0,&c.total)) {CloseHandle(c.origem);return IC_ORIGEM;}
    /* A origem deste adaptador é um arquivo FATX. Partes de origem exigem o PC;
       o núcleo portátil conserva posições de 64 bits para produzir a saída. */
    if(c.total>((conv_u64)0xffffffffU)) {
        Diario_Escrever("conversão: origem acima do limite de arquivo do console; usar o pc-converter no PC");
        CloseHandle(c.origem);
        return IC_ORIGEM_GRANDE;
    }
    Diario_Escrever("conversão: início, %.0f bytes", (double)c.total);
    if (!abrir_operacao(&c, &c.leitora, 0) || !abrir_operacao(&c, &c.escritora, 1)) {
        r = IC_IO;
        strcpy(erro, "falha ao criar as threads de E/S");
    } else {
        r = IsoConv_Executar(&io, sIsoSelo, erro, sizeof(erro));
    }
    if(r==IC_FORMATO && !strncmp(erro,"pzs3us",6)) {
        const char *fim=strchr(erro,':');
        if(fim && fim-erro<(int)sizeof(sRecusado)) {
            memcpy(sRecusado,erro,fim-erro);sRecusado[fim-erro]=0;
        }
    }
    fechar_operacao(&c.leitora);
    fechar_operacao(&c.escritora);
    etapa(-1);
    for (i = 0; i < c.nmeta; i++)
        free(c.meta[i].buf);
    if (r == IC_OK) {
        for (i = 0; i < 32; i++)
            sprintf(hash + i * 2, "%02x", (unsigned)io.sha_saida[i]);
        Diario_Escrever("conversão: SHA256 saída %s, relidos %u bytes", hash, (unsigned)io.relidos);
    }
    Diario_Escrever("conversão: entradas iguais à USA %u, modificadas %u",(unsigned)io.originais,(unsigned)io.modificadas);
    Diario_Escrever("conversão: %u lotes alinhados a 2048 bytes", (unsigned)io.lotes);
    Diario_Escrever("conversão: hash origem %u ms, conversores %u ms, hash releitura %u ms", (unsigned)io.hash_origem_ms,
                    (unsigned)io.conversao_ms, (unsigned)io.hash_releitura_ms);
    /* Tempos acumulados dentro de ReadFile/WriteFile, sem os hashes: a taxa do disco. */
    Diario_Escrever("conversão: leitura da original %u bytes em %u ms, %.1f MB/s", (unsigned)c.leitora.bytes[0],
                    (unsigned)c.leitora.ms[0], mbs(c.leitora.bytes[0], c.leitora.ms[0]));
    Diario_Escrever("conversão: gravação %u bytes em %u ms, %.1f MB/s, hash saída %u ms", (unsigned)c.escritora.bytes[0],
                    (unsigned)c.escritora.ms[0], mbs(c.escritora.bytes[0], c.escritora.ms[0]),
                    (unsigned)c.escritora.hash_ms);
    Diario_Escrever("conversão: releitura %u bytes em %u ms, %.1f MB/s", (unsigned)c.leitora.bytes[1],
                    (unsigned)c.leitora.ms[1], mbs(c.leitora.bytes[1], c.leitora.ms[1]));
    CloseHandle(c.origem);
    Diario_Escrever("conversão: resultado %d, %s, total %u ms", r, erro, (unsigned)(GetTickCount() - inicio));
    return r;
}
