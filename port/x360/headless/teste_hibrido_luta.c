/* Etapa 3 (Latino): as famílias da luta do BT3 materializadas na carga (hibrido_carga.c, luta_bt3).
   Uso: teste_hibrido_luta ARQUIVO_CRU NOME FORMATO
   Duas cópias dos mesmos bytes crus: a do caminho híbrido (Port_HbCarga CRU_LE) e a da receita antecipada
   (Conv_Formato, a LEGADO_BE). As duas têm de sair iguais byte a byte. No personagem_anim, cada animação da tabela
   é expandida pelo Bpe_Decode real (src/sys/bpe.c, com o gancho Port_HbBpe) e convertida por Conv_Animacao, como
   em BtlObjAnim_Load, nas duas cópias: as saídas também têm de sair iguais. Sai com 0 e uma linha de resumo; com
   recusa do gancho, aborta pela mensagem do hibrido_carga.c. */
#include "../src/hibrido_carga.h"
#undef malloc /* port_compat.h: a sonda roda fora do heap do jogo */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void *Heap_Alloc(int n,unsigned a,int t,int h) {(void)a;(void)t;(void)h;return malloc((unsigned)n);}
extern void *Bpe_Decode(void *src,void *dst,int *rawSize);
static unsigned fnv(const conv_u8 *p,unsigned n,unsigned h) {
    unsigned i;
    for(i=0;i<n;i++)h=(h^p[i])*16777619U;
    return h;
}
int main(int argc,char **argv) {
    FILE *f;
    long tam;
    conv_u8 *hib,*leg,*marcas,*sa,*sb;
    char msg[400];
    unsigned hash=2166136261U,i,n,anims=0;
    if(argc<4 || !(f=fopen(argv[1],"rb")))return 2;
    if(fseek(f,0,SEEK_END) || (tam=ftell(f))<16 || fseek(f,0,SEEK_SET))return 2;
    hib=malloc(tam);leg=malloc(tam);marcas=calloc(tam+1,1);
    if(!hib || !leg || !marcas || fread(hib,1,tam,f)!=(size_t)tam || fclose(f))return 2;
    memcpy(leg,hib,tam);
    Port_HbCarga(argv[2],hib,(unsigned)tam,HB_CRU_LE); /* recusa: aborta aqui, como no jogo */
    if(Conv_Formato(argv[3],argv[2],leg,(conv_ofs)tam,marcas,msg,sizeof(msg))!=1) {
        printf("receita antecipada recusou: %s\n",msg);return 4;
    }
    if(memcmp(hib,leg,tam)) {
        for(i=0;i<(unsigned)tam && hib[i]==leg[i];i++);
        printf("carga diverge da receita antecipada em 0x%X\n",i);return 3;
    }
    hash=fnv(hib,(unsigned)tam,hash);
    if(!strcmp(argv[3],"personagem_anim")) {
        sa=malloc(0x10000*4);sb=malloc(0x10000*4);
        if(!sa || !sb)return 2;
        n=((conv_u32 *)hib)[0];
        for(i=1;i<=n;i++) {
            conv_u32 a=((conv_u32 *)hib)[i]&~3U,b=((conv_u32 *)hib)[i+1]&~3U;
            int ta=0,tb=0;
            if(a==b)continue; /* BObjFile_GetEntry: entrada vazia */
            if(((conv_u32 *)(hib+a))[0]>0x40000)return 5;
            Bpe_Decode(hib+a,sa,&ta);
            Bpe_Decode(leg+a,sb,&tb);
            if(ta!=tb || ta<0)return 6;
            if(!ta)continue; /* "BPE vazio": Port_ConvertAnim não converte nada */
            if(Conv_Animacao(sa,(conv_ofs)ta,msg,sizeof(msg))<0 || Conv_Animacao(sb,(conv_ofs)tb,msg,sizeof(msg))<0) {
                printf("animação %u: %s\n",i,msg);return 7;
            }
            if(memcmp(sa,sb,(size_t)ta)) {printf("animação %u diverge da USA\n",i);return 8;}
            hash=fnv(sa,(unsigned)ta,hash);anims++;
        }
    }
    printf("%s %s: %ld bytes iguais à receita antecipada, %u animações iguais, hash %08x\n",
           argv[2],argv[3],tam,anims,hash);
    return 0;
}
