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
    /* (05/12/2026) Só guarda; o menu grava o arquivo ao sair da página (TagMenu_SetPage, src/menu/menu_a.c). */
    Port_SettingSave(tagOptionInfo[id].key,options[id]);
}
/* (13/11/2026) O texto do mod é o do PC, em inglês; aqui só o que não vale no console: o nome da lista de modos (o
   mantenedor prefere "TAG TEAM" a "MODDED MODES", que é o nome do mod) e as menções ao PC e ao teclado. */
static const char *const sTag360[][2]={
    {"%s - MODDED MODES","%s - TAG TEAM"},
    {"Change target and cycle spectator views. Uses your keyboard or controller binding for this button.",
     "Change target and cycle spectator views."},
    {"Choose how many people are playing on this PC.","Choose how many people are playing on this console."},
    {"MODDED MODES","TAG TEAM"},
};
const char *Port_TagText(const char *text) {
    u32 i;
    if(!text)return text;
    for(i=0;i<sizeof(sTag360)/sizeof(sTag360[0]);i++)if(strcmp(text,sTag360[i][0])==0)return sTag360[i][1];
    return text;
}
/* (13/11/2026) Os valores das opções por extenso, como no PC (port/src/gs/tag_hud.cpp, Port_TagOptionFormat): antes o
   360 mostrava só o número em toda opção que não fosse liga e desliga. Os nomes de botão saem com os do Xbox. */
void Port_TagOptionFormat(s32 id,s32 value,u32 address,s32 size) {
    static const char *ordem[]={"Left to right","Nearest first","Selection order"};
    static const char *atacante[]={"Never","Press during warning","When hit"};
    static const char *alavanca[]={"Off","Hold target button and flick","Flick the right stick"};
    static const char *estilo[]={"Arrow","Ring","Corner reticle","Arrow and ring"};
    static const char *menos[]={"Off","Balanced","Strong","Custom"};
    char *out=(char *)address;
    const char *label=NULL;
    s32 v=value;
    if((u32)id>=TAG_OPT_COUNT || size<1)return;
    switch(id) {
    case TAG_OPT_TARGET_BUTTON:case TAG_OPT_LOCKOFF_BUTTON:label=botao360(TagControl_Name(v));break;
    case TAG_OPT_MENU_BUTTON:label=botao360(TagControl_Name(TagControl_MenuButton(v)));break;
    case TAG_OPT_TARGET_HOLD:case TAG_OPT_LOCKOFF_HOLD:snprintf(out,size,"%d.%02d seconds",v/100,v%100);return;
    case TAG_OPT_TARGET_ORDER:label=(u32)v<3?ordem[v]:NULL;break;
    case TAG_OPT_TARGET_ATTACKER:label=(u32)v<3?atacante[v]:NULL;break;
    case TAG_OPT_TARGET_AFTER_KO:label=v?"Game default":"Nearest camera centre";break;
    case TAG_OPT_TARGET_STICK:label=(u32)v<3?alavanca[v]:NULL;break;
    case TAG_OPT_TARGET_STYLE:label=(u32)v<4?estilo[v]:NULL;break;
    case TAG_OPT_OUTNUMBERED:label=(u32)v<4?menos[v]:NULL;break;
    case TAG_OPT_OUT_SCOPE:label=v?"Smaller team or 2+ attackers":"Smaller team";break;
    case TAG_OPT_OUT_PROTECTION:snprintf(out,size,"%d.%d seconds (Custom)",v/10,v%10);return;
    case TAG_OPT_OUT_BREAKER:if(v)snprintf(out,size,"%d hits (Custom)",v);else snprintf(out,size,"Off (Custom)");return;
    case TAG_OPT_CINEMATIC_PAUSE:label=v==TAG_PAUSE_BY_CAMERA?"Follow the camera":v==2?"Pause other fighters":v==1?"Pause only the target":"Keep other fighters moving";break;
    case TAG_OPT_THREE_WIDE:label=v?"Full width bottom view":"Centered bottom view";break;
    case TAG_OPT_UNLOCKED_HUD:label=v==0?"Always shown":v==1?"Only with one enemy":"Hidden";break;
    case TAG_OPT_REVIVE_SECONDS:case TAG_OPT_FUSION_SECONDS:case TAG_OPT_FUSION_SWAP_SECONDS:
        snprintf(out,size,"%d seconds",v);return;
    case TAG_OPT_REVIVE_RADIUS:case TAG_OPT_BEAM_ASSIST_RANGE:case TAG_OPT_REVIVE_WAVE_HEIGHT:snprintf(out,size,"%d units",v);return;
    case TAG_OPT_REVIVE_STOCKS:snprintf(out,size,"%d blast stocks",v);return;
    case TAG_OPT_GIANT_ARMOR:snprintf(out,size,"%d",v);return;
    default:
        if(tagOptionInfo[id].max>2){snprintf(out,size,"%d percent",v);return;}
        if(tagOptionInfo[id].group==2 && id!=TAG_OPT_CINEMATIC_PAUSE && id!=TAG_OPT_LOCAL_CINEMATICS)
            label=v?"Shared camera":"Keep player views";
        else label=v?"On":"Off";
    }
    if(label)snprintf(out,size,"%s",label);else snprintf(out,size,"%d",v);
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
    text=(char *)botoes360(Port_TagText(text),troca,sizeof(troca));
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
