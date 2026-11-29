/* Modelo file[0]: leitores e relocação reais, duas ligações e recarga no mesmo
   endereço. O pequeno alocador da linha alfa é substituído por valores fixos. */
#include "sys/gfxm_e.h"
#include "battle/bobj_b.h"
#include "../src/hibrido_carga.h"
#undef malloc
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
extern void BtlObjMdl_BindFiles(ObjMdlObj *);
int BtlObjVis_AllocFreeBit(void) {return 2;}
/* A 1.2.0 pergunta o perfil em BObjFile_GetEntry (o B14 tem índices próprios); a sonda é do BT3. */
int PortGame_IsBT4(void) {return 0;}
int BtlObjVis_AllocBit(int i) {return i;}
void Port_UnpackCheck(const char *onde) {(void)onde;}
void *Heap_Alloc(int n,unsigned a,int t,int h) {(void)n;(void)a;(void)t;(void)h;return NULL;}
static unsigned resumo(ObjMdlObj *o,u8 *b) {
    unsigned hash=2166136261U,i,j;
    ObjMdlMesh *m=o->mdl.meshes;
    for(;;) {
        u32 *v=(u32 *)m;
        hash=(hash^m->next)*16777619U;
        hash=(hash^m->last)*16777619U;
        hash=(hash^m->enabled)*16777619U;
        for(i=4;i<(m->enabled?(unsigned)m->next/4:16);i++)hash=(hash^v[i])*16777619U;
        if(m->last)break;
        m=(ObjMdlMesh *)((u8 *)m+m->next);
    }
    for(i=0;i<o->mdl.tex->count;i++) {
        TexEntry *e=o->mdl.tex->ent+i;
        hash=(hash^(e->pix?(u32)((u8 *)e->pix-b):0))*16777619U;
        hash=(hash^(e->clut?(u32)((u8 *)e->clut-b):0))*16777619U;
        if(e->clut)for(j=0;j<16;j++)hash=(hash^((u8 *)e->clut)[0x60+j*4+3])*16777619U;
    }
    return hash;
}
int main(int argc,char **argv) {
    FILE *f;
    long tam,pagina=sysconf(_SC_PAGESIZE);
    unsigned reserva,geracao=0,passo,i,hash=0;
    u8 *b,*copia,*mapa;
    BObjFile arquivo;
    ObjMdlObj obj;
    if(argc<3 || !(f=fopen(argv[1],"rb")))return 2;
    if(fseek(f,0,SEEK_END) || (tam=ftell(f))<1024 || tam%16 || fseek(f,0,SEEK_SET))return 2;
    reserva=((unsigned)tam+pagina-1)/pagina*pagina;
    mapa=mmap(NULL,reserva+pagina,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(mapa==MAP_FAILED || mprotect(mapa+reserva,pagina,PROT_NONE))return 2;
    b=mapa+reserva-tam;copia=malloc(tam);
    if(!copia || fread(copia,1,tam,f)!=(size_t)tam || fclose(f))return 2;
    for(passo=0;passo<2;passo++) {
        memcpy(b,copia,tam);
#ifdef PORT_BIG_ENDIAN
        Port_HbCarga(argv[2],b,(unsigned)tam,HB_CRU_LE);
        if(passo && Port_HbExigirGeracao(b,geracao))return 3;
        geracao=Port_HbGeracao(b);
        if(argc==4) {
            Port_HbInvalidar(b,(unsigned)tam);
            if(Port_HbExigirGeracao(b,geracao))return 3;
            puts("geração antiga recusada antes da ligação");return 1;
        }
#endif
        memset(&arquivo,0,sizeof(arquivo));arquivo.buf=(u32 *)b;arquivo.size=tam;
        memset(&obj,0,sizeof(obj));obj.mdl.file=BObjFile_GetEntry(&arquivo,3);
        obj.mdl.texFile=BObjFile_GetEntry(&arquivo,12);
        for(i=0;i<8;i++)obj.mdl.extra[i]=BObjFile_GetEntry(&arquivo,4+i);
        if(!obj.mdl.file || !obj.mdl.texFile)return 3;
        BtlObjMdl_BindFiles(&obj);
        if(!passo)hash=resumo(&obj,b);
        if(resumo(&obj,b)!=hash)return 3;
        BtlObjMdl_BindFiles(&obj);
        if(resumo(&obj,b)!=hash)return 3;
        printf("carga %u modelo %lx malhas %lx texturas %lu hash %08x\n",passo,
               (unsigned long)((u8 *)obj.mdl.file-b),(unsigned long)((u8 *)obj.mdl.meshes-b),
               (unsigned long)obj.mdl.tex->count,hash);
#ifdef PORT_BIG_ENDIAN
        Port_HbInvalidar(b,(unsigned)tam);
#endif
    }
    munmap(mapa,reserva+pagina);free(copia);return 0;
}
