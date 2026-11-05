# F9, pontos de rede preservados na contraparte original

Inventário de chamadas e pontos de apresentação na integração. Os ramos locais
estão sob PORT_X360 ou PORT_TEST_X360; o original fica no #else ou num bloco
explicitamente ausente nas builds locais. Declarações sem chamada não abrem
rede. A tabela nm é conferida por sem_online.py, incluindo os objetos de stub.
Os arquivos tag_lobby*, tag_online*, tag_session.c e os GS net*, tag_net*
permanecem no repositório e ficam fora da seleção de fontes. A sessão local
está em port/x360/src/tag/sessao_local.c, derivada da sessão AGPL do autor.

Os menus locais têm sete entradas e não oferecem lobby nem modo online.
Port_Net* da base continua com as implementações neutras em sem_janela.c.
O kit Ps_ só desenha formas e usa a fonte do próprio jogo no caminho local.

| Fonte | Linha da contraparte original | Ponto |
|---|---:|---|
| `src/battle/hud_0_b.c` | 241 | `if(TagNet_Enabled() && n==5)return room;` |
| `src/battle/hud_0.c` | 360 | `if(TagNet_Enabled())PauseMenu_PortRemove(&gPauseMenuVersus,0xF);` |
| `src/battle/tag_beam_test.c` | 262 | `if(activeFrames==20 && !TagNet_Active())Port_TagOptionSet(TAG_OPT_SHARED_CLASH,1);` |
| `src/battle/tag_beam_test.c` | 267 | `if(activeFrames==30 && !TagNet_Active()) {` |
| `src/battle/tag_beam_test.c` | 275 | `if(activeFrames==40 && !TagNet_Active())Port_TagOptionSet(TAG_OPT_SHARED_CLASH,0);` |
| `src/battle/tag_beam_test.c` | 280 | `if(activeFrames==50 && !TagNet_Active()) {` |
| `src/battle/tag_beam_test.c` | 294 | `if(!TagNet_Active()) {` |
| `src/battle/tag_spawn.c` | 94 | `if(TagLobby_Practice()) {` |
| `src/battle/tag_spawn.c` | 114 | `for(k=0;k<(TagLobby_Practice()?257:193);k++) {` |
| `src/battle/tag_spawn.c` | 130 | `if(TagLobby_Practice() && k>=193) {` |
| `src/battle/tag_spawn.c` | 175 | `if(TagLobby_Practice() && k>=193) {` |
| `src/battle/tag_spawn.c` | 202 | `if(!TagTeam_Active() &#124;&#124; (TagSession_Mode()!=TAG_MODE_FREE_FOR_ALL && !TagLobby_Practice()) &#124;&#124;` |
| `src/battle/tag_spawn.c` | 216 | `if(TagLobby_Practice() && actor>=TL_MEMBERS-1) {rot->y=practiceFacing;return 1;}` |
| `src/battle/tag_spawn.c` | 221 | `if(TagLobby_Practice()) {rot->y=Stg_CalcYaw(pos->x,pos->z,(placed[9].x+placed[14].x)*.5f,(placed[9].z+placed[14].z)*.5f);return 1;}` |
| `src/battle/btl_cam.c` | 610 | `if (idx >= 0 &#124;&#124; (!TagNet_Active() && TagTeam_VisibleViews() == 1)) {` |
| `src/battle/btl_cam.c` | 847 | `s32 TagOnline_PresentationActor(s32 fallback) { return onlineDrawing?onlineActor:fallback; }` |
| `src/battle/btl_cam.c` | 848 | `s32 TagOnline_BeginDraw(void) {` |
| `src/battle/btl_cam.c` | 849 | `s32 actor,chosen,view=0,role=TagNet_Role(),i,t,m,shared;` |
| `src/battle/btl_cam.c` | 851 | `if(!TagNet_Active() &#124;&#124; !TagTeam_Active())return 0;` |
| `src/battle/btl_cam.c` | 852 | `if(role>=0 && role<TN_PLAYERS && !TagNet_Observer())actor=TagTeam_ViewActor(role);` |
| `src/battle/btl_cam.c` | 854 | `TagNet_CopyConfig((u32)&c);chosen=TagNet_View();actor=0;` |
| `src/battle/btl_cam.c` | 870 | `Port_TagViewTrace(role,actor,TagTeam_ControlActor(role),TagTeam_CameraCount(),shared,nativeSharedActor,TagNet_IsPractice()); }` |
| `src/battle/btl_cam.c` | 887 | `if(TagNet_Observer() && TagNet_FreeCamera((float *)&nativeViews[0].pos,(float *)&nativeViews[0].rot))BtlCam_SetLayout(0,1);` |
| `src/battle/btl_cam.c` | 891 | `void TagOnline_EndDraw(void) {` |
| `src/battle/btl_char_coll_b.c` | 1527 | `TagLobby_Contact(hit->ownerId,chr->side);` |
| `src/battle/tag_revive.c` | 72 | `s32 TagRevive_Enabled(void) { return !TagLobby_Practice() && Port_TagOption(TAG_OPT_REVIVE) && TagSession_Mode()!=TAG_MODE_FREE_FOR_ALL; }` |
| `src/battle/tag_revive.c` | 118 | `if(TagLobby_Practice() &#124;&#124; TagSession_Mode()!=TAG_MODE_TRAINING &#124;&#124; !BtlSeq_IsFighting() &#124;&#124;` |
| `src/battle/tag_hud.c` | 62 | `TagLobby_AfterUpdate();TagLobby_TestTick();` |
| `src/battle/tag_hud.c` | 73 | `if (!TagTeam_Active() &#124;&#124; TagLobby_LocalMenu()) { Port_TagHudSubmit((u32)&s); return; }` |
| `src/battle/tag_hud.c` | 99 | `a->absent=TagChallenge_Hidden(i) &#124;&#124; TagLobby_Hidden(i);` |
| `src/battle/tag_hud.c` | 105 | `const char *label=TagLobby_Label(i);s32 j;` |
| `src/battle/tag_hud.c` | 134 | `h->actor = TagOnline_PresentationActor(TagTeam_ViewActor(v));` |
| `src/battle/tag_hud.c` | 142 | `if(TagNet_Active()) {` |
| `src/battle/tag_hud.c` | 147 | `s32 role=TagNet_Role();` |
| `src/battle/tag_hud.c` | 158 | `h->takeover=TagNet_Observer()?-1:TagTeam_TakeoverCandidate(role);}` |
| `src/battle/tag_hud.c` | 166 | `if(TagNet_Active()){h->rect[0]=h->rect[1]=0;h->rect[2]=512;h->rect[3]=448;}` |
| `src/battle/btl_ai_mgr.c` | 288 | `if(!TagLobby_CpuActive(i) &#124;&#124; TagChallenge_BetweenWaves() &#124;&#124; (TagTeam_Active() && !TagTeam_IsAlive(i))) {` |
| `src/battle/tag_stage.c` | 20 | `s32 requested=TagLobby_Practice()?200:TagTeam_Active()?Port_TagOption(TAG_OPT_MAP_SIZE):100;` |
| `src/battle/tag_team.c` | 70 | `TagLobby_Contact(attacker,victim);` |
| `src/battle/tag_team.c` | 88 | `(TagFusion_Hidden(actor) &#124;&#124; TagLobby_Hidden(actor) &#124;&#124; TagLobby_Editing(actor) &#124;&#124; TagChallenge_ModelHidden(actor) &#124;&#124; BtlSeq_WaveIntroPaused(actor) &#124;&#124; (cinematicPaused&(1u<<actor))!=0);` |
| `src/battle/tag_team.c` | 145 | `if(!TagLobby_CanContact(attacker,victim))return 0;` |
| `src/battle/tag_team.c` | 193 | `s32 maximum=TagNet_Active()&#124;&#124;TagLobby_Practice()?TN_PLAYERS:4;` |
| `src/battle/tag_team.c` | 206 | `s32 TagTeam_ViewCount(void) { return TagTeam_Active() ? (TagNet_Active()?1:viewCount) : 2; }` |
| `src/battle/tag_team.c` | 231 | `if(TagNet_Active())return view==0;` |
| `src/battle/tag_team.c` | 242 | `if(TagNet_Active())return 1;` |
| `src/battle/tag_team.c` | 253 | `if(TagNet_Active()){r[0]=r[1]=0;r[2]=512;r[3]=448;return;}` |
| `src/battle/tag_team.c` | 286 | `if(TagLobby_Practice())return TagLobby_Enemy(a,b);` |
| `src/battle/tag_team.c` | 293 | `s32 TagTeam_RingOutEnabled(void) { return !TagLobby_Practice() && TagSession_Mode()!=TAG_MODE_TRAINING && Port_TagOption(TAG_OPT_RING_OUT); }` |
| `src/battle/tag_team.c` | 402 | `if(TagLobby_Practice()) {` |
| `src/battle/tag_team.c` | 407 | `slot=TagLobby_BuildSides(sides,teams,nativeSides,assignment);assigned=1;` |
| `src/battle/tag_team.c` | 415 | `viewCount = TagNet_Active()?wantedViews:wantedViews > count ? count : wantedViews;` |
| `src/battle/tag_team.c` | 436 | `if(assigned && !TagNet_Active() && !TagLobby_Practice()) {` |
| `src/battle/tag_team.c` | 539 | `TagLobby_TestSetup();` |
| `src/battle/tag_team.c` | 559 | `TagLobby_Reset();` |
| `src/battle/tag_team.c` | 565 | `if(TagNet_Active() &#124;&#124; TagLobby_Practice()) {` |
| `src/battle/tag_team.c` | 583 | `if(!TagNet_Active() && !TagLobby_Practice()) {` |
| `src/battle/tag_team.c` | 605 | `return !TagFusion_Hidden(i) && !TagLobby_Hidden(i) && !TagChallenge_Hidden(i) && BtlMember_GetActiveGauge(BtlChar_Get(i))->health > 0 && !BtlChar_TestFlag(BtlChar_Get(i), 7);` |
| `src/battle/tag_team.c` | 655 | `for (i=0;i<viewCount;i++) if ((TagNet_Active()&#124;&#124;TagTeam_ViewVisible(i))&&TagTeam_ViewActor(i)==actor) { v=i; break; }` |
| `src/battle/tag_team.c` | 761 | `for(i=0;i<viewCount;i++) if((TagNet_Active()&#124;&#124;TagTeam_ViewVisible(i))&&TagTeam_ViewActor(i)==actor) {v=i;break;}` |
| `src/battle/tag_team.c` | 853 | `if (!TagTeam_Active() &#124;&#124; TagLobby_Practice() &#124;&#124; (u32)player>=(u32)wantedPlayers &#124;&#124; !Port_TagOption(TAG_OPT_TAKEOVER)) return -1;` |
| `src/battle/tag_team.c` | 933 | `TagLobby_Update();` |
| `src/battle/tag_team.c` | 938 | `if(TagNet_IsParty() && TagNet_Active() && !TagLobby_Practice())for(i=0;i<count;i++) {` |
| `src/battle/tag_team.c` | 944 | `if(p>=0 && !TagNet_MemberPresent(p)) {bind_control(i,-1);controlActors[p]=-1;BtlAiMgr_ResetSide(i);}` |
| `src/battle/tag_team.c` | 973 | `if(TagNet_Active() && actor<0)continue;` |
| `src/battle/tag_team.c` | 1017 | `if(TagLobby_Practice())return 0;` |
| `src/battle/btl_seq.c` | 1659 | `&& !TagNet_Enabled()` |
| `src/battle/battle.c` | 232 | `if (!TagNet_Active() && !TagTeam_ViewVisible(i)) continue;` |
| `src/menu/port_screen.c` | 819 | `TagNet_Party(screen==PORT_SCREEN_TAG_LOBBY);TagNet_Enable(1);result=TagNet_Room();` |
| `src/menu/port_screen.c` | 824 | `if(result==1)Port_TagOnlineSetup();else {result=0;TagMenu_Request(1);gProgress->mode=4;}` |
| `src/menu/tag_session.c` | 81 | `else TagNet_MenuName(2,id,(u32)name,sizeof(name));` |
| `src/menu/menu_a.c` | 92 | `if(page==1) return TagNet_HostMenu()?7:8;` |
| `src/menu/menu_a.c` | 110 | `if(page==1) {static const s32 labels[]={0,1,2,TAG_LABEL_GAUNTLET,TAG_LABEL_TOURNAMENT,TAG_LABEL_LOBBY,3,4};return TagNet_HostMenu() && row==6?TAG_LABEL_CLOSE_LOBBY:labels[TagNet_HostMenu() && row>=5?row+1:row];}` |
| `src/menu/menu_a.c` | 283 | `else if(tagPage==1 && (u32)row<7) Ps_Copy(message,TagNet_HostMenu() && row==6?"Close the online lobby and disconnect its guests.":descriptions[TagNet_HostMenu() && row==5?6:row],sizeof(message));` |
| `src/menu/menu_a.c` | 722 | `if(TagNet_HostMenu())Ps_Text(256,427,TagNet_HostChoosing()?"BRINGING GUESTS TO BATTLE SETUP":"CHOOSE A MODE FOR THE LOBBY",0.65f,470,3);` |
| `src/menu/menu_a.c` | 733 | `if(TagNet_HostMenu())TagLobbyRoster_Draw(1);` |
| `src/menu/menu_a.c` | 796 | `if(TagNet_HostMenu()) {` |
| `src/menu/menu_a.c` | 802 | `if(TagNet_HostPoll()) {gPortScreen=PORT_SCREEN_TAG_LOBBY;MAINMENU_CHOOSE(MPROG_MODE_PORT_SCREEN);return;}` |
| `src/menu/menu_a.c` | 807 | `if(TagNet_HostChoosing())return;` |
| `src/menu/menu_a.c` | 812 | `if(TagLobbyRoster_Input())return;` |
| `src/menu/menu_a.c` | 819 | `if(!TagNet_HostMenu() && tagLabelsReady && !Port_TagControllersActive() && (gPad[0].pressed&TagControl_Button(TagControl_MenuButton(Port_TagOption(TAG_OPT_MENU_BUTTON))))) {` |
| `src/menu/menu_a.c` | 894 | `if(TagNet_HostMenu())TagNet_ChoosePreset(tagMode,presetPage*8+item);` |
| `src/menu/menu_a.c` | 900 | `} else if(item==n+2) TagMenu_SetPage(TagNet_HostMenu()?1:2);` |
| `src/menu/menu_a.c` | 915 | `else if(tagPage==1 && TagNet_HostMenu()) {` |
| `src/menu/menu_a.c` | 920 | `if(item<3)TagNet_ChoosePreset(item,0);` |
| `src/menu/menu_a.c` | 927 | `else TagNet_Leave();` |
| `src/menu/menu_a.c` | 1016 | `if(tagPage==1 && TagNet_HostMenu()){Snd_PlaySe(1,2);return;}` |
| `src/menu/menu_a.c` | 1021 | `if(tagPage) { TagMenu_SetPage(tagPage==TAG_MENU_PRESET?(TagNet_HostMenu()?1:2):tagPage>=5?4:tagPage==4?1:tagPage==3?2:tagPage==2?1:0); Snd_PlaySe(1,2); return; }` |
| `src/menu/menu_e_b.c` | 2739 | `TagNet_MenuPoll();TagNet_Status(&status);` |
| `port/src/headless.c` | 133 | `if(TagNet_Enabled()) {` |
| `port/src/headless.c` | 143 | `{int result=TagNet_Room();` |
| `port/src/headless.c` | 148 | `if(result==1){gPortMenuMode=0;Port_TagOnlineSetup();sFromMenu=1;sBattles++;return 0;}` |
| `port/src/headless.c` | 157 | `TagSession_Leave();TagLobby_LeavePractice();BattleResult_Clear();` |
| `port/src/gs/snd_adx.c` | 120 | `return on &#124;&#124; Port_NetSession() &#124;&#124; TagNet_Enabled();` |
