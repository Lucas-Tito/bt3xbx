/* Entradas neutras dos serviços de PC da v0.1.37, ausentes no console e
   nas referências sem janela. Nenhuma delas abre rede, janela ou thread. */
#include <stdint.h>
#include <stddef.h>
int gPortOverlayOpen, gPortTboSpar;
void PortA11y_GameTick(void) {}
void PortA11y_StreamStart(const char *path) { (void)path; }
float PortA11y_StreamGain(const void *player) { (void)player; return 1.0f; }
void PortPanels_GameTick(void) {}
int Port_NetFixedStart(void) { return 0; }
int Port_NetSpeedMilli(void) { return 1000; }
void PortInput_Fresh(void) {}
void Port_PadVibrate(int socket, int small, int large) { (void)socket; (void)small; (void)large; }
void PortLanguage_Run(void) {}
int Ui_QuitAsk(void) { return 0; }
void Port_VerifyStart(void) {}
const char *Port_DataSummary(void) { return ""; }
void PortA11y_FontText(int kind, int arg, int flags) { (void)kind; (void)arg; (void)flags; }
void PortQuit_Draw(int vsyncs) { (void)vsyncs; }
void PortSongs_Mp3Start(const char *dir) { (void)dir; }
int PortSongs_Mp3Made(void) { return 0; }
void PortTbo_SparSign(void) {}
int Port_NetSideOptions(int *camera, int *shake) { (void)camera; (void)shake; return 0; }
unsigned Port_NetSeed(void) { return 0; }
int Port_RumbleTest(void) { return 0; }
void Port_TestSlow(int what, int amount) { (void)what; (void)amount; }
void Port_UiNotice(const char *text) { (void)text; }
const uint16_t *UiText_TranslateLine(const uint32_t *table, int line, const uint16_t *original) {
    (void)table; (void)line; return original;
}
const uint16_t *UiText_TranslateString(const uint16_t *original) { return original; }
int MenuTranslation_Ensure(void) { return 0; }
const char *const *MenuTranslation_SongNames(void) { return NULL; }
const char *const *MenuTranslation_StageNames(void) { return NULL; }
void MenuText_RegisterGlyphs(int tbp, int cbp, const void *glyphs, int count, int lineHeight) {
    (void)tbp; (void)cbp; (void)glyphs; (void)count; (void)lineHeight;
}
/* As fontes do disco e suas métricas continuam sendo as do jogo. */
#include "../../src/gs/menu_text.h"
void MenuText_Poll(void) {}
void MenuText_BootLanguageChosen(void) {}
int MenuText_GetFont(void) { return 0; }
int MenuText_GetBattleFont(void) { return 0; }
int MenuText_GetSharedFont(void) { return 0; }
int MenuText_FontId(int choice) { (void)choice; return 0; }
int MenuText_FontIdToSave(void) { return 0; }
int MenuText_BattleFontIdToSave(void) { return 0; }
void MenuText_SetFont(int choice) { (void)choice; }
void MenuText_SetBattleFont(int choice) { (void)choice; }
void MenuText_SetSharedFont(int choice) { (void)choice; }
void MenuText_SetFontId(int id) { (void)id; }
void MenuText_SetBattleFontId(int id) { (void)id; }
void MenuText_SetSharedFontId(int id) { (void)id; }
int MenuText_MapGlyph(int tbp, int cbp, int width, int height,
                     float u0, float v0, float u1, float v1, float *rect) {
    (void)tbp; (void)cbp; (void)width; (void)height; (void)u0; (void)v0; (void)u1; (void)v1; (void)rect;
    return 0;
}

int Port_DataState(void) { return 3; } /* DATA_OFF, sem verificação de PC */
#ifdef PORT_X360
volatile int gPortNetWindowClose;
#endif
int MenuTranslation_ArtPath(int id, char *out, size_t size) { (void)id; (void)out; (void)size; return 0; }
uint32_t TboText_Version(uint32_t id) { (void)id; return 0; }
uint32_t *TboText_Pixels(uint32_t id, uint32_t *version, uint32_t *w, uint32_t *h) {
    (void)id; (void)version; (void)w; (void)h; return NULL;
}
uint32_t MenuText_TexKey(int w, int h, int indexed, int tbp, int cbp, int scale) {
    (void)w; (void)h; (void)indexed; (void)tbp; (void)cbp; (void)scale; return 0;
}
int MenuText_RasterScale(int scale) { return scale; }
int MenuText_MayHaveBattleTexture(int w, int h, int indexed) { (void)w; (void)h; (void)indexed; return 0; }
int MenuText_IsBattleTexture(const uint8_t *rgba, int w, int h, int indexed) {
    (void)rgba; (void)w; (void)h; (void)indexed; return 0;
}
uint8_t *MenuText_Render(const uint8_t *rgba, int w, int h, int indexed, int scale, int *ow, int *oh) {
    (void)rgba; (void)w; (void)h; (void)indexed; (void)scale; (void)ow; (void)oh; return NULL;
}
uint8_t *MenuText_RenderGlyphs(const uint8_t *rgba, int w, int h, int tbp, int cbp, int scale, int *ow, int *oh) {
    (void)rgba; (void)w; (void)h; (void)tbp; (void)cbp; (void)scale; (void)ow; (void)oh; return NULL;
}
unsigned MenuLabels_ArtKey(void) { return 0; }
int MenuLabels_ArtSwap(unsigned char *rgba, int w, int h) { (void)rgba; (void)w; (void)h; return 0; }

void GsGpu_Vsync(int on) { (void)on; }
void GsGl_Vsync(int on) { (void)on; }

#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
uint64_t SDL_GetTicksNS(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000ull+(uint64_t)t.tv_nsec;
}
#ifndef PORT_X360
int Port_PadConnected(int socket) {return socket>=0 && socket<4;}
#endif
void Port_TagPreview(int option) {(void)option;}
/* Só o kit de telas de PC consulta estas imagens. A contraparte local imprime
   diretamente com a fonte do disco, antes de sair do escopo do texto. */
int PortTbo_TextId(const char *text,int kind) {(void)text;(void)kind;return -1;}
int PortTbo_TextInfo(int id,int what) {(void)id;(void)what;return 0;}
int PortTbo_TextMeasure(const char *text,int kind) {(void)text;(void)kind;return 0;}
static uint32_t local_le32(const unsigned char *p) {
    return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
/* Expansor limitado de menu_labels.c, Tag Team nativo, AGPL-3.0. */
static long ml_unpack_bytes(const uint8_t *data, size_t len, uint8_t *out, size_t size) {
    size_t p = 8, n = 0, end;
    if (len < 8) { return -1; }
    end = 8 + (size_t)((uint32_t)data[4] | (uint32_t)data[5] << 8 | (uint32_t)data[6] << 16 | (uint32_t)data[7] << 24);
    if (end > len || end < 8) { return -1; }
    while (p < end) {
        uint8_t left[256], right[256], stack[512];
        int ch = 0, i, sp;
        size_t block, k;
        for (i = 0; i < 256; i++) { left[i] = (uint8_t)i; right[i] = 0; }
        while (ch < 256) {
            int count;
            if (p >= end) { return -1; }
            count = data[p++];
            if (count > 127) { ch += count - 127; count = 0; }
            if (ch == 256) { break; }
            for (i = 0; i <= count; i++) {
                if (ch >= 256 || p >= end) { return -1; }
                left[ch] = data[p++];
                if (ch != left[ch]) {
                    if (p >= end) { return -1; }
                    right[ch] = data[p++];
                }
                ch++;
            }
        }
        if (end - p < 2) { return -1; }
        block = (size_t)data[p] * 256 + data[p + 1];
        p += 2;
        if (end - p < block) { return -1; }
        for (k = 0; k < block; k++) {
            sp = 0;
            stack[sp++] = data[p + k];
            while (sp > 0) {
                uint8_t v = stack[--sp];
                if (left[v] == v) {
                    if (n >= size) { return -1; }
                    out[n++] = v;
                } else {
                    if (sp + 2 > 256) { return -1; }
                    stack[sp++] = right[v];
                    stack[sp++] = left[v];
                }
            }
        }
        p += block;
    }
    return p == end ? (long)n : -1;
}

/* Catálogo lido do próprio seletor de estágio. Nunca usa os IDs BT3 no BT4. */
int MenuLabels_MusicIds(const char *root,int *ids,int capacity) {
    char path[1600];FILE *f;
    unsigned char *file=NULL,*screen=NULL,*packed,*list;
    long length;uint32_t n,at,size,listAt,count,i,id;
    unsigned char seen[256]={0};int result=0;
    snprintf(path,sizeof(path),"%s/pzs4us1/00448.bin",root);
    f=fopen(path,"rb");if(!f)return 0;
    if(fseek(f,0,SEEK_END)!=0){fclose(f);return 0;}
    length=ftell(f);rewind(f);
    if(length<16 || length>16*1024*1024){fclose(f);return 0;}
    file=malloc((size_t)length);
    if(!file || fread(file,1,(size_t)length,f)!=(size_t)length){fclose(f);free(file);return 0;}
    fclose(f);n=local_le32(file);at=local_le32(file+8)&~3u;
#ifdef PORT_BIG_ENDIAN
    /* O contêiner no diretório de ensaio já passou pelo conversor. */
    if(n>1024){memcpy(&n,file,4);memcpy(&at,file+8,4);at&=~3u;}
#endif
    if(n<2 || n>1024 || at>(uint32_t)length-8)goto fim;
    packed=file+at;size=local_le32(packed);
#ifdef PORT_BIG_ENDIAN
    if(size>16*1024*1024){
        unsigned char t;
        for(i=0;i<8;i+=4){t=packed[i];packed[i]=packed[i+3];packed[i+3]=t;t=packed[i+1];packed[i+1]=packed[i+2];packed[i+2]=t;}
        size=local_le32(packed);
    }
#endif
    if(size<240 || size>16*1024*1024)goto fim;
    screen=malloc(size);if(!screen || ml_unpack_bytes(packed,(size_t)length-at,screen,size)!=(long)size)goto fim;
    n=local_le32(screen);listAt=local_le32(screen+56*4)&~3u;
    if(n<56 || n>1024 || listAt>size-16)goto fim;
    list=screen+listAt;count=local_le32(list);
    if(count>=1024 || count>(size-listAt-16)/4)goto fim;
    for(i=0;i<count;i++) {
        id=local_le32(list+16+i*4);
        if(id<256 && id!=24 && !seen[id]) {
            if(result>=capacity){result=0;goto fim;}
            seen[id]=1;ids[result++]=(int)id;
        }
    }
fim:
    free(screen);free(file);return result;
}
