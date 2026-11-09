/* Ponte local do Tag Team para o GS do 360 e suas referências sem janela.
   Catálogo de opções e regras provenientes do Tag Team nativo, AGPL-3.0. */
#include "common.h"
#include "battle/tag_options.h"
#include "battle/tag_controls.h"
#include "battle/tag_hud_data.h"
#include "menu/tag_labels.h"
#include "menu/port_screen.h"
#include "sys/pad.h"
extern int Port_Setting(const char *,int);
extern void Port_SettingSave(const char *,int),Port_SettingsWrite(void);
extern int Port_PadConnected(int);
extern void Font_PushStyle(void),Font_PopStyle(void),Font_SetScaleXY(f32,f32),Font_SetScale(f32);
extern void Font_SetColor(u32),Font_SetAlign(s32),Font_PrintAsciiAt(s32,s32,char *),Font_FlushAll(void);
extern s32 Font_GetWidthAscii(char *);
#ifdef _XBOX
/* O cl do XDK em C89 não tem snprintf (o link do 360 caía num stub que encerra o jogo ao formatar as opções do
   Tag Team): _vsnprintf com o terminador garantido, como o resto do port/x360 faz com _snprintf. */
#include <stdarg.h>
#include <stdio.h>
static int local_snprintf(char *out, unsigned size, const char *fmt, ...) {
    va_list a;
    int n;
    if (size < 1) return -1;
    va_start(a, fmt);
    n = _vsnprintf(out, size - 1, fmt, a);
    va_end(a);
    out[size - 1] = 0;
    return n;
}
#define snprintf local_snprintf
#else
extern int snprintf(char *,unsigned,const char *,...);
#endif
static s32 options[TAG_OPT_COUNT],loaded,checking,players;
static TagHudState hud;
static void load(void) {
    s32 i,v;
    if(loaded)return;
    for(i=0;i<TAG_OPT_COUNT;i++) {
        v=Port_Setting(tagOptionInfo[i].key,tagOptionInfo[i].initial);
        options[i]=v<tagOptionInfo[i].min?tagOptionInfo[i].min:v>tagOptionInfo[i].max?tagOptionInfo[i].max:v;
    }
    loaded=1;
}
s32 Port_TagOption(s32 id) {load();return (u32)id<TAG_OPT_COUNT?options[id]:0;}
void Port_TagOptionSet(s32 id,s32 value) {
    load();if((u32)id>=TAG_OPT_COUNT)return;
    options[id]=value<tagOptionInfo[id].min?tagOptionInfo[id].min:value>tagOptionInfo[id].max?tagOptionInfo[id].max:value;
    Port_SettingSave(tagOptionInfo[id].key,options[id]);Port_SettingsWrite();
}
const char *Port_TagText(const char *text) {return text;}
void Port_TagOptionFormat(s32 id,s32 value,u32 address,s32 size) {
    char *out=(char *)address;
    if((u32)id>=TAG_OPT_COUNT || size<1)return;
    if(id==TAG_OPT_TARGET_BUTTON || id==TAG_OPT_LOCKOFF_BUTTON)snprintf(out,size,"%s",TagControl_Name(value));
    else if(id==TAG_OPT_MENU_BUTTON)snprintf(out,size,"%s",TagControl_Name(TagControl_MenuButton(value)));
    else if(tagOptionInfo[id].max==1)snprintf(out,size,"%s",value?"Ligado":"Desligado");
    else snprintf(out,size,"%d",value);
}
void Port_TagOptionValue(s32 id,u32 address,s32 size) {Port_TagOptionFormat(id,Port_TagOption(id),address,size);}
void Port_LocalMusicName(s32 kind,s32 id,u32 address,s32 size) {(void)kind;snprintf((char *)address,size,"Faixa %d",id);}
void Port_TagControllersBegin(s32 count) {players=count;checking=1;}
void Port_TagControllersPoll(void) {}
s32 Port_TagControllersReady(s32 count) {s32 i;for(i=0;i<count;i++)if(!Port_PadConnected(i))return 0;return 1;}
s32 Port_TagControllersCommit(void) {if(!Port_TagControllersReady(players))return 0;checking=0;return 1;}
void Port_TagControllersCancel(void) {checking=0;}
s32 Port_TagControllersActive(void) {return checking;}
void Port_TagControllersName(s32 player,u32 address,s32 size) {
    snprintf((char *)address,size,"Controle %d: %s",player+1,Port_PadConnected(player)?"conectado":"desconectado");
}
void Port_LocalText(f32 x,f32 y,char *text,f32 sx,f32 sy,f32 width,u32 color,s32 align) {
    f32 w;
    if(!text || !*text)return;
    Font_PushStyle();Font_SetScale(1);Font_SetScaleXY(sx,sy);Font_SetColor(color);
    w=Font_GetWidthAscii(text);
    if(width>0 && w>width)Font_SetScaleXY(sx*width/w,sy);
    Font_SetAlign(align==1?1:align==2?2:0);
    Font_PrintAsciiAt((s32)x,(s32)y,text);Font_FlushAll();Font_PopStyle();
}
const char *Port_LocalTagLabel(s32 id) {
    static const char *base[]={"Luta em equipe","Todos contra todos","Treino em equipe","Opcoes","Voltar",
        "Um jogador","Dois jogadores","Tres jogadores","Quatro jogadores","Voltar"};
    if((u32)id<10)return base[id];
    if(id==TAG_LABEL_CHOOSE)return "Escolher lutadores";
    if(id==TAG_LABEL_CPU)return "Somente CPU";
    if(id==TAG_LABEL_GAUNTLET)return "Desafio de lutadores";
    if(id==TAG_LABEL_TOURNAMENT)return "Torneio em equipe";
    if(id==TAG_LABEL_PREV)return "Pagina anterior";
    if(id==TAG_LABEL_NEXT)return "Proxima pagina";
    return "Selecionar";
}
void Port_TagHudArt(u32 address) {(void)address;}
void Port_TagHudClear(void) {hud.active=0;}
void Port_TagRevived(s32 actor,s32 helper,s32 hp) {(void)actor;(void)helper;(void)hp;}
void Port_TagHudSubmit(u32 address) {
    s32 v,i,r[4];
    hud=*(TagHudState *)address;
    if(!hud.active || !hud.shown || hud.paused || Port_TagOption(TAG_OPT_HIDE_ALL_HUD))return;
    for(v=0;v<hud.views;v++) {
        TagHudView *view=&hud.view[v];
        TagHudActor *actor;
        if(view->actor<0 || view->actor>=hud.count)continue;
        actor=&hud.actors[view->actor];
        for(i=0;i<hud.count;i++) {
            TagHudActor *other=&hud.actors[i];
            TagHudPoint *point=&view->heads[i];
            f32 x=point->x,y=point->y,ratio;
            u32 color=other->team==actor->team?0x80ffc050u:0x805050ffu;
            if(i==view->actor || !point->visible || other->absent || other->eliminated)continue;
            if(!Port_TagOption(other->team==actor->team?TAG_OPT_ALLY_OVERHEAD:TAG_OPT_ENEMY_OVERHEAD))continue;
            ratio=other->hpMax>0?(f32)other->hp/other->hpMax:0;
            if(ratio<0)ratio=0;if(ratio>1)ratio=1;
            Ps_Rect(x-15,y-8,x+15,y-4,0x80000000u,0x80000000u);
            Ps_Rect(x-15,y-8,x-15+30*ratio,y-4,color,color);
            if(actor->target==i && Port_TagOption(TAG_OPT_TARGET_MARKER))
                Ps_Quad(x-4,y-16,x+4,y-16,x,y-11,x,y-11,0x8000ffffu,0x8000ffffu,0x8000ffffu,0x8000ffffu);
        }
    }
}
