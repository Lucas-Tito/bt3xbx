/* Ponte local do Tag Team para o GS do 360 e suas referências sem janela.
   Catálogo de opções e regras provenientes do Tag Team nativo, AGPL-3.0. */
#include "common.h"
#include "battle/tag_options.h"
#include "battle/tag_controls.h"
#include "battle/tag_hud_data.h"
#include "battle/tag_challenge.h"
#include "menu/tag_labels.h"
#include "menu/port_screen.h"
#include "sys/pad.h"
#include <string.h>
extern int Port_Setting(const char *,int);
extern void Port_SettingSave(const char *,int),Port_SettingsWrite(void);
extern int Port_PadConnected(int);
extern int PortGame_IsBT4(void);
extern void Font_PushStyle(void),Font_PopStyle(void),Font_SetScaleXY(f32,f32),Font_SetScale(f32);
extern void Font_SetColor(u32),Font_SetAlign(s32),Font_PrintAsciiAt(s32,s32,char *),Font_FlushAll(void);
extern s32 Font_GetWidthAscii(char *);
#ifdef _XBOX
/* O cl do XDK em C89 não tem snprintf (o link do 360 caía num stub que encerra o jogo ao formatar as opções do
   Tag Team); a versão com stdarg real mora no posix360.c, compilado direto pelo cl. */
extern int Port_X360Snprintf(char *, unsigned, const char *, ...);
#define snprintf Port_X360Snprintf
#else
extern int snprintf(char *,unsigned,const char *,...);
#endif
static s32 options[TAG_OPT_COUNT],loaded,checking,players;

/* (pendência 30, 13/11/2026) Os nomes de botão do PS2 nos textos do mod viram os do controle do 360, pela tabela do
   pad360.c: X = A, círculo = B, quadrado = X, triângulo = Y, L1/R1 = LB/RB, L2/R2 = LT/RT, L3/R3 = LS/RS,
   Select = Back. Só palavras inteiras. "Select" também é verbo ("Cross - Select"): no texto livre só vira Back quando
   é o botão de um par ("Select - ..." ou "Select / ..."); nos valores das opções, sempre. */
static const char *const sBotoesPs2[]={"Cross","Circle","Square","Triangle","L1","R1","L2","R2","L3","R3","Select"};
static const char *const sBotoes360[]={"A","B","X","Y","LB","RB","LT","RT","LS","RS","Back"};
#define BOTOES_N 11
static const char *botao360(const char *ps2) {
    s32 i;
    for(i=0;i<BOTOES_N;i++)if(strcmp(ps2,sBotoesPs2[i])==0)return sBotoes360[i];
    return ps2;
}
static s32 letra(char c) {return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9');}
static const char *botoes360(const char *in,char *out,u32 tam) {
    u32 o=0,n;
    s32 i,trocou=0;
    const char *p=in;
    while(*p && o+1<tam) {
        if(p==in || !letra(p[-1])) {
            for(i=0;i<BOTOES_N;i++) {
                n=(u32)strlen(sBotoesPs2[i]);
                if(strncmp(p,sBotoesPs2[i],n)==0 && !letra(p[n]) &&
                   (i!=BOTOES_N-1 || strncmp(p+n," - ",3)==0 || strncmp(p+n," / ",3)==0)) {
                    const char *t=sBotoes360[i];
                    while(*t && o+1<tam)out[o++]=*t++;
                    p+=n;trocou=1;
                    break;
                }
            }
            if(i<BOTOES_N)continue;
        }
        out[o++]=*p++;
    }
    out[o]=0;
    return trocou && !*p ? out : in;
}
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
    if(id==TAG_OPT_TARGET_BUTTON || id==TAG_OPT_LOCKOFF_BUTTON)snprintf(out,size,"%s",botao360(TagControl_Name(value)));
    else if(id==TAG_OPT_MENU_BUTTON)snprintf(out,size,"%s",botao360(TagControl_Name(TagControl_MenuButton(value))));
    else if(tagOptionInfo[id].max==1)snprintf(out,size,"%s",value?"On":"Off");
    else snprintf(out,size,"%d",value);
}
void Port_TagOptionValue(s32 id,u32 address,s32 size) {Port_TagOptionFormat(id,Port_TagOption(id),address,size);}
void Port_LocalMusicName(s32 kind,s32 id,u32 address,s32 size) {(void)kind;snprintf((char *)address,size,"Track %d",id);}
void Port_TagControllersBegin(s32 count) {players=count;checking=1;}
void Port_TagControllersPoll(void) {}
s32 Port_TagControllersReady(s32 count) {s32 i;for(i=0;i<count;i++)if(!Port_PadConnected(i))return 0;return 1;}
s32 Port_TagControllersCommit(void) {if(!Port_TagControllersReady(players))return 0;checking=0;return 1;}
void Port_TagControllersCancel(void) {checking=0;}
s32 Port_TagControllersActive(void) {return checking;}
void Port_TagControllersName(s32 player,u32 address,s32 size) {
    snprintf((char *)address,size,"Controller %d: %s",player+1,Port_PadConnected(player)?"connected":"not connected");
}
void Port_LocalText(f32 x,f32 y,char *text,f32 sx,f32 sy,f32 width,u32 color,s32 align) {
    static char troca[512];
    f32 w;
    if(!text || !*text)return;
    text=(char *)botoes360(text,troca,sizeof(troca));
    Font_PushStyle();Font_SetScale(1);Font_SetScaleXY(sx,sy);Font_SetColor(color);
    w=Font_GetWidthAscii(text);
    if(width>0 && w>width)Font_SetScaleXY(sx*width/w,sy);
    Font_SetAlign(align==1?1:align==2?2:0);
    Font_PrintAsciiAt((s32)x,(s32)y,text);Font_FlushAll();Font_PopStyle();
}
/* Os nomes das entradas do menu do mod, em inglês como no PC (port/src/gs/menu_text.c). Os ids especiais vêm antes da
   lista base: o TAG_LABEL_CPU (9) é o mesmo número do último "Back" dela. */
const char *Port_LocalTagLabel(s32 id) {
    static const char *base[]={"Team Battle","Free For All","Modded Training","Mod Settings","Back",
        "One Player","Two Players","Three Players","Four Players","Back"};
    static const char *tours[]={"World Tournament","World Martial Arts Big Tournament","Cell Games",
        "Otherworld Tournament","Yamcha Game"};
    const char *nome;
    if(id==TAG_LABEL_CPU)return "CPU Only";
    if(id==TAG_LABEL_CHOOSE)return "Choose Characters";
    if(id==TAG_LABEL_GAUNTLET)return "Fighter Gauntlet";
    if(id==TAG_LABEL_TOURNAMENT)return "Tag Team Tournament";
    if(id==TAG_LABEL_PREV)return "Previous page";
    if(id==TAG_LABEL_NEXT)return "Next page";
    if(id>=TAG_LABEL_PRESETS && id<TAG_LABEL_PRESETS+26) {
        nome=TagChallenge_Name(id-TAG_LABEL_PRESETS);
        return nome?nome:"Back";
    }
    if(id>=TAG_LABEL_TOURS && id<TAG_LABEL_TOURS+5)
        return PortGame_IsBT4()&&id==TAG_LABEL_TOURS+4?"Tournament of Power":tours[id-TAG_LABEL_TOURS];
    if(id>=0 && id<10)return base[id];
    return "Back";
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
