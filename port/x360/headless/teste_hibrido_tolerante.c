/* Frente A do conversor global: a conversão tolerante na carga (hibrido_carga.c, materializar; conv.h, Conv_Cru).
   Uso: teste_hibrido_tolerante carga|estrita ARQUIVO_CRU NOME FORMATO SAIDA
   carga: os bytes crus pelo Port_HbCarga CRU_LE, como no jogo; o diário (stderr, "híbrido: parcial ...") diz o que
   ficou cru, e uma recusa aborta pela mensagem do hibrido_carga.c, como no jogo.
   estrita: a receita antecipada (Conv_Formato, mapa de bytes), a referência da cópia normalizada.
   Grava o buffer em SAIDA e sai com 0; a receita estrita que recusa sai com 4 e a mensagem.
   carga ... SAIDA [BASE:IDX:TAM | !BASE:IDX]...: depois da carga, o alias (Port_HbAliasPacote) do pacote em BASE (deslocamento
   no arquivo) e da entrada IDX tem de existir (e vai a SAIDA.alias-BASE-IDX, TAM bytes) ou, com "!", não existir (sai com 5). */
#include "../src/hibrido_carga.h"
#undef malloc /* port_compat.h: a sonda roda fora do heap do jogo */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void *Heap_Alloc(int n,unsigned a,int t,int h) {(void)a;(void)t;(void)h;return malloc((unsigned)n);}
int main(int argc,char **argv) {
    FILE *f;
    long tam;
    conv_u8 *buf,*marcas;
    char msg[400];
    int k;
    if(argc<6 || !(f=fopen(argv[2],"rb")))return 2;
    if(fseek(f,0,SEEK_END) || (tam=ftell(f))<16 || fseek(f,0,SEEK_SET))return 2;
    buf=malloc(tam);marcas=calloc(tam+1,1);
    if(!buf || !marcas || fread(buf,1,tam,f)!=(size_t)tam || fclose(f))return 2;
    if(!strcmp(argv[1],"carga")) {
        Port_HbCarga(argv[3],buf,(unsigned)tam,HB_CRU_LE); /* recusa: aborta aqui, como no jogo */
    } else if(!strcmp(argv[1],"estrita")) {
        if(Conv_Formato(argv[4],argv[3],buf,(conv_ofs)tam,marcas,msg,sizeof(msg))!=1) {
            printf("receita estrita recusou: %s\n",msg);return 4;
        }
    } else return 2;
    for(k=6;k<argc;k++) {
        unsigned long base,idx,n=0;
        char nome[1024];
        int ausente=argv[k][0]=='!';
        if(sscanf(argv[k]+ausente,"%lu:%lu:%lu",&base,&idx,&n)<2)return 2;
        {
            void *a=Port_HbAliasPacote(buf+base,(int)idx);
            if(ausente) {
                if(a) {printf("alias inesperado %lu:%lu\n",base,idx);return 5;}
                continue;
            }
            if(!a) {printf("alias ausente %lu:%lu\n",base,idx);return 5;}
            sprintf(nome,"%s.alias-%lu-%lu",argv[5],base,idx);
            if(!(f=fopen(nome,"wb")) || fwrite(a,1,n,f)!=n || fclose(f))return 2;
        }
    }
    if(!(f=fopen(argv[5],"wb")) || fwrite(buf,1,tam,f)!=(size_t)tam || fclose(f))return 2;
    printf("%s %s %s: %ld bytes\n",argv[1],argv[3],argv[4],tam);
    return 0;
}
