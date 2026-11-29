/* Piloto: materialização tipada uma vez por carga. Descritores têm geração,
   intervalo e representação. Nenhum despacho é inserido no laço de desenho. */
#include "hibrido_carga.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _XBOX
#include <xtl.h>
void Diario_Escrever(const char *,...);
void Port_Abortar(void);
#else
#include <time.h>
#endif
#define HB_DESCRITORES 1024
typedef struct HbBuffer {
    conv_u8 *b;
    unsigned n,geracao,estado,nativo,relocado;
    unsigned bpeLegado; /* BPE de dentro já nativos pela receita do arquivo (luta_bt3) */
} HbBuffer;
static HbBuffer sBuf[HB_DESCRITORES];
typedef struct HbCabBpe {
    void *p;
    unsigned geracao,bruto,comp;
} HbCabBpe;
static HbCabBpe sCab[HB_DESCRITORES];
static unsigned sGeracao;
static conv_u8 *sBits;
static int sMedir=-1;
static conv_u64 sBytes,sRecursos,sBpe,sAcertos;

static conv_u64 agora(void) {
#ifdef _XBOX
    LARGE_INTEGER q;QueryPerformanceCounter(&q);return (conv_u64)q.QuadPart;
#else
    struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    return (conv_u64)t.tv_sec*1000000000U+t.tv_nsec;
#endif
}
static void erro(const char *msg) {
#ifdef _XBOX
    Diario_Escrever("híbrido: %s",msg);Port_Abortar();
#else
    fprintf(stderr,"híbrido: %s\n",msg);abort();
#endif
}
static int medir(void) {
    if(sMedir<0) {
        const char *p;
#ifdef _MSC_VER /* (o getenv é o de posix360.c, que lê o environment.txt) */
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
        p=getenv("BT3_HIBRIDO_MEDIR");sMedir=p && !strcmp(p,"1");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
#ifdef _XBOX
        if(sMedir) {
            LARGE_INTEGER f;QueryPerformanceFrequency(&f);
            Diario_Escrever("hibrido_relogio: frequencia=%I64u",(conv_u64)f.QuadPart);
        }
#endif
    }
    return sMedir;
}
static void conta(const char *tipo,unsigned n,conv_u64 inicio) {
    if(medir()) {
        conv_u64 dt=agora()-inicio;
        if(strcmp(tipo,"bpe"))sBytes+=n;
        sRecursos++;
#ifdef _XBOX
        Diario_Escrever("hibrido_carga: %s bytes=%u recursos=1 ticks=%I64u",tipo,n,dt);
#else
        fprintf(stderr,"hibrido_carga: %s bytes=%u recursos=1 ns=%llu\n",tipo,n,dt);
#endif
    }
}
static HbBuffer *achar(void *buf,unsigned n) {
    unsigned i;size_t p=(size_t)buf;
    /* Sem nenhuma carga híbrida (a USA, o BT4), nenhum descritor existe: um teste e nada mais. */
    if(!sGeracao)return NULL;
    for(i=0;i<HB_DESCRITORES;i++) {
        HbBuffer *b=sBuf+i;size_t a=(size_t)b->b;
        if(b->geracao && p>=a && p-a<=b->n && n<=b->n-(p-a))return b;
    }
    return NULL;
}
/* Recursos emprestados do vizinho (conv.h, ConvAlias): a cópia que o jogo lê no lugar do vizinho, por (pacote, entrada).
   Só a carga tolerante de um CRU_LE os registra; sem eles (a USA, o BT4 normal) a tabela está vazia e
   Port_HbAliasPacote é um teste e nada mais. */
#define HB_ALIASES 16
typedef struct HbAlias {
    void *base;
    unsigned idx,n;
    conv_u8 *dados;
} HbAlias;
static HbAlias sAlias[HB_ALIASES];
static unsigned sNAlias;
static void alias_liberar(unsigned i) {
    free(sAlias[i].dados);
    sAlias[i]=sAlias[--sNAlias];
}
void *Port_HbAliasPacote(void *base,int idx) {
    unsigned i;
    for(i=0;i<sNAlias;i++)
        if(sAlias[i].base==base && sAlias[i].idx==(unsigned)idx)return sAlias[i].dados;
    return NULL;
}
#ifdef PORT_BIG_ENDIAN
extern void *(*gBtlPackAlias)(void *base,int idx); /* src/battle/btl_scene.c */
#endif
static void alias_registrar(void *base,unsigned idx,unsigned n,conv_u8 *dados) {
    unsigned i;
#ifdef PORT_BIG_ENDIAN
    gBtlPackAlias=Port_HbAliasPacote;
#endif
    for(i=0;i<sNAlias;i++)
        if(sAlias[i].base==base && sAlias[i].idx==idx) {free(sAlias[i].dados);break;}
    if(i==sNAlias) {
        if(sNAlias==HB_ALIASES)erro("sem lugar para recurso emprestado do vizinho");
        sNAlias++;
    }
    sAlias[i].base=base;sAlias[i].idx=idx;sAlias[i].n=n;sAlias[i].dados=dados;
}
static void alias_invalidar(void *buf,unsigned n) {
    unsigned i=0;
    size_t a=(size_t)buf;
    while(i<sNAlias) {
        size_t p=(size_t)sAlias[i].base;
        if(p>=a && p-a<n)alias_liberar(i);else i++;
    }
}
void Port_HbInvalidar(void *buf,unsigned n) {
    unsigned i;size_t a=(size_t)buf;
    if(!sGeracao)return;
    alias_invalidar(buf,n);
    for(i=0;i<HB_DESCRITORES;i++) {
        HbBuffer *b=sBuf+i;size_t p=(size_t)b->b;
        if(b->geracao && a<p+b->n && p<a+n)b->geracao=0;
    }
}
static HbBuffer *registrar(void *buf,unsigned n,unsigned estado) {
    unsigned i;
    Port_HbInvalidar(buf,n);
    /* Uma nova carga no mesmo intervalo substitui também a lápide anterior. */
    for(i=0;i<HB_DESCRITORES;i++) {
        size_t a=(size_t)sBuf[i].b,p=(size_t)buf;
        if(!sBuf[i].geracao && a<p+n && p<a+sBuf[i].n)sBuf[i].estado=0;
    }
    if(++sGeracao==0)erro("geração esgotada");
    for(i=0;i<HB_DESCRITORES;i++)if(!sBuf[i].geracao) {
        HbBuffer *b=sBuf+i;memset(b,0,sizeof(*b));
        b->b=(conv_u8 *)buf;b->n=n;b->estado=estado;b->geracao=sGeracao;return b;
    }
    erro("sem descritor livre na carga");return NULL;
}
unsigned Port_HbGeracao(void *buf) {HbBuffer *b=achar(buf,0);return b?b->geracao:0;}
int Port_HbExigirGeracao(void *buf,unsigned g) {return g && Port_HbGeracao(buf)==g;}

/* Conversão tolerante (decisão do mantenedor, 19/11): um CRU_LE com defeito de forma conhecida (conv.h, Conv_Cru)
   converte tudo o que a estrutura permite e deixa cru só o pedaço delimitado; o diário diz qual foi, uma linha por
   tipo de defeito. Defeito sem limite seguro continua parando o jogo com a mensagem da receita. */
static void parcial(const char *nome,const ConvCru *crus,unsigned n) {
    unsigned i;
    for(i=0;i<n;i++) {
#ifdef _XBOX
        Diario_Escrever("híbrido: parcial %s: %s, %lu bytes crus em 0x%lX (%lu pedaços, %lu bytes além do arquivo)",
#else
        fprintf(stderr,"híbrido: parcial %s: %s, %lu bytes crus em 0x%lX (%lu pedaços, %lu bytes além do arquivo)\n",
#endif
            nome,crus[i].tipo,(unsigned long)crus[i].cru,(unsigned long)crus[i].primeiro,
            (unsigned long)crus[i].pedacos,(unsigned long)crus[i].fora);
    }
}
static void materializar(HbBuffer *b,const char *tipo,const char *nome) {
    char msg[240];ConvMedidas medidas;conv_u64 inicio=medir()?agora():0;
    ConvCru crus[CONV_CRUS];unsigned ncrus;
    ConvAlias alias[CONV_ALIASES];unsigned nalias,i;
    if(b->nativo) {if(medir())sAcertos++;return;}
    if(b->n>CONV_JOGO_MAX)erro("recurso acima da reserva de conversão");
    if(!sBits) {sBits=(conv_u8 *)malloc(CONV_JOGO_MAX/8);if(!sBits)erro("sem mapa da conversão");}
    memset(sBits,0,(b->n+7)/8);
    if(Conv_FormatoCarga(tipo,nome,b->b,b->n,sBits,msg,sizeof(msg),medir()?&medidas:NULL,crus,&ncrus,alias,&nalias)!=1)erro(msg);
    for(i=0;i<nalias;i++)alias_registrar(b->b+alias[i].base,alias[i].idx,(unsigned)alias[i].tam,alias[i].dados);
    if(ncrus)parcial(nome,crus,ncrus);
    b->nativo=1;
    conta(tipo,medir()?medidas.u16+medidas.u32+medidas.u64:0,inicio);
}
/* Etapa 3 (Latino): as famílias da luta do BT3 que a Latino traz modificadas, materializadas inteiras na carga
   pela mesma receita da conversão antecipada (o buffer sai igual ao da LEGADO_BE). Nenhuma delas é lida em partes
   (Iso_Ler recusa carga parcial); fora o cenário, nenhuma receita delas aloca memória no BT3 além do mapa de bits
   do piloto, reservado uma vez.
   - personagem_anim (file[1], BtlObjAnim_Load): a receita converte a tabela e os cabeçalhos BPE; o fluxo fica em
     bytes. Cada animação segue depois pelo caminho da USA: Bpe_Decode lê o cabeçalho já nativo e Port_ConvertAnim
     converte a saída. O Port_HbBpeValidar deixa esses BPE passar (bpeLegado) em vez de recusar o recurso já
     materializado; um BPE cru de outra família continua recusado ali.
   - personagem_efeitos (file[2]), roteiro_luta (Gsc_LoadFile) e cenario (BtlStage_*): tudo na receita, sem BPE.
     O cenario no modo de bits confere os aliases por uma tabela própria (cenario.c, ja), criada e liberada a cada
     conversão: o único extra de memória desta etapa (teste_cenario_bits.py mede o pico).
   - labio_luta (etapa 4, BR BETA2): as bocas das falas da História (BtlScript_RequestFile8, File_Request do arquivo
     inteiro; BtlScript_GetFile8Entry), como os textos_luta do piloto: tudo na receita, sem BPE.
   A receita que recusa os bytes (recusas do conversor) para o jogo na carga, com o arquivo e a mensagem, salvo o
   defeito que a receita tolerante delimita (materializar, parcial). */
static int luta_bt3(HbBuffer *b,const char *tipo,const char *nome) {
    if(!strcmp(tipo,"personagem_anim")) {
        materializar(b,tipo,nome);b->bpeLegado=1;return 1;
    }
    if(!strcmp(tipo,"personagem_efeitos") || !strcmp(tipo,"roteiro_luta") || !strcmp(tipo,"cenario") ||
       !strcmp(tipo,"labio_luta")) {
        materializar(b,tipo,nome);return 1;
    }
    return 0;
}
void Port_HbCarga(const char *nome,void *buf,unsigned n,unsigned estado) {
    HbBuffer *b;
    const char *tipo;
    unsigned i,inicio;
    conv_u64 t=0;
    if(estado<HB_LEGADO_BE || estado>HB_OPACO)erro("estado inválido antes da carga");
    b=registrar(buf,n,estado);
    if(estado!=HB_CRU_LE) {b->nativo=1;return;}
    t=medir()?agora():0;
    tipo=Conv_FormatoDe(nome);if(!tipo)erro("arquivo cru sem contrato");
    if(!strcmp(tipo,"menu_pacote")) {
        /* MPACK_AT não usa a contagem declarada. A primeira entrada limita
           a tabela física, que conserva palavras extras e entradas vazias.
           Os BPE permanecem LE e só serão decodificados quando solicitados. */
        if(n<8 || (inicio=Hb_Ler32((conv_u8 *)buf+4))<8 || inicio>n || inicio%4)
            erro("índice externo de menu inválido");
        for(i=0;i<inicio;i+=4) {
            conv_u32 v=Hb_Ler32((conv_u8 *)buf+i);
            if(i && v && (v<inicio || v>n))erro("entrada externa de menu fora do arquivo");
            ((conv_u32 *)buf)[i/4]=v;
        }
        conta("indice_menu",inicio,t);
        return;
    }
    if(!strcmp(tipo,"menu_bpe") || !strcmp(tipo,"folha_bpe"))return;
    /* Infraestrutura residente alcançada pelo boot e pelas telas do piloto.
       As receitas tipadas já existentes são comuns aos dois caminhos. */
    if(!strncmp(tipo,"comum",5) || !strcmp(tipo,"hud") || !strcmp(tipo,"som") ||
       !strcmp(tipo,"rosto") || !strcmp(tipo,"textos_luta") || !strcmp(tipo,"personagem")) {
        materializar(b,tipo,nome);return;
    }
    if(luta_bt3(b,tipo,nome))return;
    erro("família crua fora do piloto");
}
int Port_HbBpeValidar(void *src) {
    HbBuffer *b;
    unsigned n,pack,resto,i,livre=HB_DESCRITORES;
    conv_u64 t=0;
    if(!sGeracao)return 0; /* ISO suportada: nem descritor nem lápide */
    b=achar(src,8);
    if(!b) {
        unsigned i;size_t p=(size_t)src;
        for(i=0;i<HB_DESCRITORES;i++)if(sBuf[i].estado==HB_CRU_LE && !sBuf[i].geracao &&
            p>=(size_t)sBuf[i].b && p-(size_t)sBuf[i].b<sBuf[i].n)
            erro("geração do buffer inválida antes do BPE");
        return 0;
    }
    if(b->estado!=HB_CRU_LE)return 0;
    if(b->nativo && b->bpeLegado)return 0; /* luta_bt3: cabeçalho nativo pela receita, caminho da USA */
    if(b->nativo)erro("BPE sobre recurso já materializado");
    for(i=0;i<HB_DESCRITORES;i++) {
        HbCabBpe *c=sCab+i;
        if(c->p==src && c->geracao==b->geracao) {
            if(((conv_u32 *)src)[0]!=c->bruto || ((conv_u32 *)src)[1]!=c->comp)
                erro("cabeçalho BPE mudou depois da validação");
            if(medir())sAcertos++;
            return 1;
        }
        if(livre==HB_DESCRITORES && (!c->p ||
           !Port_HbExigirGeracao(c->p,c->geracao)))livre=i;
    }
    if(livre==HB_DESCRITORES)erro("sem descritor de cabeçalho BPE");
    t=medir()?agora():0;
    resto=b->n-(unsigned)((conv_u8 *)src-b->b);
    n=Hb_Ler32((conv_u8 *)src);pack=Hb_Ler32((conv_u8 *)src+4);
    if(!n || n>CONV_JOGO_MAX || pack>resto-8 || !Conv_BpeFecha((conv_u8 *)src+8,pack))
        erro("cabeçalho BPE cru inválido antes do consumo");
    if((size_t)src%4)erro("cabeçalho BPE desalinhado");
    /* O chamador também lê pack[0] depois de Sprite_Unpack. Só o cabeçalho
       se torna nativo; o fluxo e a saída continuam com contratos separados. */
    ((conv_u32 *)src)[0]=n;((conv_u32 *)src)[1]=pack;
    sCab[livre].p=src;sCab[livre].geracao=b->geracao;
    sCab[livre].bruto=n;sCab[livre].comp=pack;
    conta("cabecalho_bpe",8,t);
    return 1;
}
int Port_HbBpe(void *src,void *dst,int *n,void **saida) {
    unsigned tam,pack,geracao;
    conv_u64 inicio;
    if(!Port_HbBpeValidar(src)) {
        /* Expansão pelo caminho normal (LEGADO_BE, ou o BPE já nativo do luta_bt3): a saída deixa de ser o que um
           descritor antigo no mesmo lugar descrevia. O retrato da CharSel expande num buffer fixo ora um arquivo
           cru, ora um convertido; sem isto, o Port_HbConteudo achava o descritor do retrato cru anterior e parava
           o Duelo da Latino em "conteúdo ou geração incompatível". Com ISO suportada, sGeracao é 0: nada muda. */
        if(sGeracao && dst)Port_HbInvalidar(dst,((conv_u32 *)src)[0]);
        return 0;
    }
    geracao=Port_HbGeracao(src);
    tam=((conv_u32 *)src)[0];pack=((conv_u32 *)src)[1];
    inicio=medir()?agora():0;
    if(!dst) {
        extern void *Heap_Alloc(int,unsigned,int,int);
        dst=Heap_Alloc((int)tam,0x20,0,2);
    }
    if(!Port_HbExigirGeracao(src,geracao))erro("geração mudou durante o BPE");
    if(!dst || !Conv_BpeAbrir((conv_u8 *)src+8,pack,(conv_u8 *)dst,tam))
        erro("expansão BPE crua inválida antes do consumidor");
    registrar(dst,tam,HB_CRU_LE);if(n)*n=(int)tam;*saida=dst;
    if(medir())sBpe++;
    conta("bpe",tam,inicio);return 1;
}
int Port_HbConteudo(void *buf,int n,const char *tipo) {
    HbBuffer *b=achar(buf,0);
    if(!b || b->estado!=HB_CRU_LE)return 0;
    if(!tipo && !n)n=(int)b->n;
    if(n<=0 || b->b!=buf || b->n!=(unsigned)n)erro("conteúdo ou geração incompatível");
    if(tipo)materializar(b,tipo,"conteúdo BPE cru");else b->nativo=1;
    return 1;
}
void Port_HbRelocar(void *buf) {
    HbBuffer *b=achar(buf,1);
    if(b && b->estado==HB_CRU_LE) {
        if(!b->nativo)erro("relocação antes da materialização");
        if(b->relocado && medir())sAcertos++;
        b->relocado=1;
    }
}
void Port_HbRegiao(const char *nome,int inicio) {
    static conv_u64 t,bytes,recursos,bpe,acertos;
    if(!medir())return;
    if(inicio) {t=agora();bytes=sBytes;recursos=sRecursos;bpe=sBpe;acertos=sAcertos;}
    else {
#ifdef _XBOX
        Diario_Escrever("hibrido_regiao: %s bytes=%I64u recursos=%I64u bpe=%I64u acertos=%I64u ticks=%I64u",
#else
        fprintf(stderr,"hibrido_regiao: %s bytes=%llu recursos=%llu bpe=%llu acertos=%llu ns=%llu\n",
#endif
            nome,sBytes-bytes,sRecursos-recursos,sBpe-bpe,sAcertos-acertos,agora()-t);
    }
}
