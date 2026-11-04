/* Sonda limitada e somente leitura. Não monta volume nem abre arquivos do usuário.
   Os limites de diagnóstico impedem laços em mídias avariadas. */
#ifndef EXFAT_EXAME_H
#define EXFAT_EXAME_H
#include <string.h>
#ifdef _MSC_VER
typedef unsigned __int64 ExU64;
#else
typedef unsigned long long ExU64;
#endif
typedef unsigned char ExByte;
typedef struct ExExame {
    void *ctx;
    int (*ler)(void *, ExU64, void *, unsigned);
    void (*log)(const char *, ...);
    ExU64 base;
    unsigned setor, spc, fat, heap, clusters, raiz;
} ExExame;
static unsigned ex32(const ExByte *b) {
    return (unsigned)b[0] | (unsigned)b[1]<<8 | (unsigned)b[2]<<16 | (unsigned)b[3]<<24;
}
static ExU64 ex64(const ExByte *b) { return (ExU64)ex32(b) | (ExU64)ex32(b+4)<<32; }
static int ex_setor(ExExame *e, ExU64 s, ExByte *b) {
    return e->ler(e->ctx, e->base + s * e->setor, b, e->setor);
}
static unsigned ex_utf8(char *s, unsigned c) {
    if (c < 128) { s[0]=(char)c; return 1; }
    if (c < 2048) { s[0]=(char)(192|(c>>6)); s[1]=(char)(128|(c&63)); return 2; }
    if (c < 65536) { s[0]=(char)(224|(c>>12)); s[1]=(char)(128|((c>>6)&63)); s[2]=(char)(128|(c&63)); return 3; }
    s[0]=(char)(240|(c>>18)); s[1]=(char)(128|((c>>12)&63)); s[2]=(char)(128|((c>>6)&63)); s[3]=(char)(128|(c&63)); return 4;
}
static int Exfat_Examinar(ExExame *e) {
    ExByte b[4096];
    unsigned i, c, s, k, voltas, chars=0, esperado=0, usado=0, alto=0, secundarios=0;
    ExU64 tamanho=0;
    char nome[1024];
    e->base=0; e->setor=512;
    if (!e->ler(e->ctx,0,b,4096)) { e->log("exfat: setor 0 ilegível"); return 0; }
    e->log("exfat: setor 0 assinatura %02X%02X OEM %.8s", b[510],b[511],b+3);
    if (memcmp(b+3,"EXFAT   ",8)) {
        if (b[510]!=0x55 || b[511]!=0xaa) return 0;
        for (i=0;i<4;i++) {
            const ExByte *p=b+446+16*i;
            if (p[4]==7 && ex32(p+12)) { e->base=(ExU64)ex32(p+8)*512; break; }
        }
        if (!e->base) { e->log("exfat: nenhuma partição MBR tipo 07 (GPT pendente)"); return 0; }
        if (!e->ler(e->ctx,e->base,b,4096)) return 0;
    }
    e->log("exfat: boot em %u:%08X assinatura %.8s",(unsigned)(e->base>>32),(unsigned)e->base,b+3);
    if (memcmp(b+3,"EXFAT   ",8) || b[510]!=0x55 || b[511]!=0xaa || b[108]<9 || b[108]>12 || b[109]>25-b[108] || b[110]!=1) {
        e->log("exfat: boot incompatível"); return 0;
    }
    e->setor=1U<<b[108]; e->spc=1U<<b[109]; e->fat=ex32(b+80); e->heap=ex32(b+88);
    e->clusters=ex32(b+92); e->raiz=ex32(b+96);
    if (!e->clusters || e->clusters>0xfffffff5U || e->raiz<2 || e->raiz-2>=e->clusters || !e->fat ||
        e->heap<=e->fat || (ExU64)e->heap+(ExU64)e->clusters*e->spc>ex64(b+72)) return 0;
    e->log("exfat: setor %u bytes, cluster %u setores, raiz %u",e->setor,e->spc,e->raiz);
    c=e->raiz;
    for (voltas=0;voltas<4096;voltas++) {
        if (c<2 || c-2>=e->clusters) { e->log("exfat: cluster fora do volume"); return 0; }
        for (s=0;s<e->spc;s++) {
            if (!ex_setor(e,(ExU64)e->heap+(ExU64)(c-2)*e->spc+s,b)) return 0;
            for (k=0;k<e->setor;k+=32) {
                ExByte *p=b+k;
                if (!p[0]) { e->log("exfat: fim da raiz"); return 1; }
                if (p[0]==0x85) { secundarios=p[1]; chars=usado=esperado=alto=0; tamanho=0; }
                else if (p[0]==0xc0 && secundarios) { esperado=p[3]; tamanho=ex64(p+24); secundarios--; }
                else if (p[0]==0xc1 && secundarios && esperado) {
                    for (i=0;i<15 && chars<esperado;i++,chars++) {
                        unsigned u=(unsigned)p[2+2*i]|(unsigned)p[3+2*i]<<8;
                        if (u>=0xd800 && u<=0xdbff) { alto=u; continue; }
                        if (u>=0xdc00 && u<=0xdfff && alto) { u=0x10000+((alto-0xd800)<<10)+u-0xdc00; alto=0; }
                        else if (alto) { u=0xfffd; alto=0; }
                        usado+=ex_utf8(nome+usado,u);
                    }
                    secundarios--;
                    if (chars==esperado) { nome[usado]=0; e->log("exfat: raiz '%s', tamanho %u:%08X bytes",nome,(unsigned)(tamanho>>32),(unsigned)tamanho); esperado=0; }
                }
            }
        }
        if (!ex_setor(e,(ExU64)e->fat+(ExU64)c*4/e->setor,b)) return 0;
        c=ex32(b+(unsigned)(((ExU64)c*4)%e->setor));
        if (c>=0xfffffff8U) return 1;
    }
    e->log("exfat: raiz excedeu o limite da sonda ou FAT cíclica"); return 0;
}
#endif
