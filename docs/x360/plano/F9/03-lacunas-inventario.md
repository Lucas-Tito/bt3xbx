# F9, inventário preliminar das lacunas para a etapa 3

Comparação textual dos corpos C, retirados comentários e espaços, contra a
v0.1.37. Fontes: troca/ref/tagteam-nativo e troca/ref/bt4decomp. O número da
terceira coluna vem do anexo do Lucas, sem reinterpretá-lo como cobertura.
Um delta de fonte pode ser do upstream posterior ou de outro recurso do mod.
Esta tabela localiza candidatos; não prova equivalência com o MIPS do BT4,
nem que um corpo sob #if 0 entre no build. Funções ausentes podem ter outro
nome no segundo fork. Nenhuma lacuna foi preenchida por esta comparação.

| Endereço BT3 | Função | Anexo | Tag Team | BT4decomp | Entre forks | Fonte localizado |
|---|---|---:|---|---|---|---|
| 001008f8 | `Dma_ResetBuffers` | 60 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/dma.c` |
| 001108a0 | `ObjDraw_UploadTextures` | 48 | igual à v0.1.37 | delta de fonte | diferentes | `src/sys/gfxm_d_c.c` |
| 001131d8 | `BtlObjMdl_InitAlphaSlots` | 4 | igual à v0.1.37 | delta de fonte | diferentes | `src/sys/gfxm_e_b.c` |
| 001132f8 | `BtlObjMdl_BindFiles` | 36 | igual à v0.1.37 | delta de fonte | diferentes | `src/sys/gfxm_e_b.c` |
| 0011fe78 | `IVec_Stub` | 8 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/vu0_a_c.c` |
| 00126f18 | `Battle_ResetWork` | 2 | delta de fonte | delta de fonte | diferentes | `src/battle/battle_work.c` |
| 001272b0 | `BtlLoad_StepStageReload` | 16 | delta de fonte | delta de fonte | diferentes | `src/battle/battle_load.c` |
| 00127430 | `BtlLoad_StepStageChange` | 16 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/battle_load.c` |
| 00127680 | `BtlLoad_StepObject` | 108 | delta de fonte | delta de fonte | diferentes | `src/battle/battle_load.c` |
| 001278b0 | `BtlLoad_StepChara` | 93 | delta de fonte | delta de fonte | diferentes | `src/battle/battle_load.c` |
| 00127c40 | `BtlLoad_StepInitial` | 120 | delta de fonte | delta de fonte | diferentes | `src/battle/battle_load.c` |
| 00128790 | `BtlLoad_FreeAll` | 3 | delta de fonte | delta de fonte | diferentes | `src/battle/battle_load.c` |
| 00129a68 | `BtlMember_Init` | 4 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/battle_load.c` |
| 0012b4f0 | `BattleSide_IsCharaUsable` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/battle_load.c` |
| 00130ba8 | `EftGfx_UpdateClipPlanes` | 1 | delta de fonte | delta de fonte | diferentes | `src/battle/eft_a.c` |
| 00147928 | `EftStorm_Init` | 3 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/eft_g.c` |
| 0019bce0 | `EftBladeMgr_Init` | 720 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/eft_aa.c` |
| 0019c800 | `EftBlade_Update` | 56 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/eft_aa.c` |
| 0019d200 | `EftBlade_FindDef` | 44 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/eft_aa.c` |
| 001b6008 | `BtlAiStep_Unk14` | 21 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_ai_seq.c` |
| 001c0058 | `BtlChar_BindObject` | 4 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_mgr.c` |
| 001c02c8 | `BtlChar_Reset` | 15 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_mgr.c` |
| 001c2318 | `BtlChar_PostScene` | 33 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_mgr.c` |
| 001c4bf8 | `ChrCam_GetOffset` | 20 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_cam.c` |
| 001c8580 | `BtlHit_CheckDodge` | 10 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_char_hit.c` |
| 001c9010 | `BtlHit_CheckClash` | 8 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_hit.c` |
| 001c9258 | `BtlHit_CheckRush` | 21 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_hit.c` |
| 001c97c0 | `BtlHit_TestHit` | 8 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_hit.c` |
| 001c9b50 | `BtlHit_ApplyHit` | 25 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_hit.c` |
| 001ca6d0 | `BtlColl_StartThrow` | 24 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_coll_b.c` |
| 001cb630 | `BtlColl_HitByBlast` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_coll_b.c` |
| 001cbd70 | `BtlColl_ApplyRushHit` | 8 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_coll_b.c` |
| 001cc820 | `BtlColl_TryDodge` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_coll_b.c` |
| 001cdd40 | `BtlMember_LoadParams` | 4 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_member.c` |
| 001cf220 | `BtlMembers_UpdateQueuedDamage` | 3 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_member.c` |
| 001d3170 | `BtlPartner_HandleEvents` | 28 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_char_fx_c.c` |
| 001d3a98 | `BtlPartner_SetFlag80` | 7 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_fx_c.c` |
| 001d4cd0 | `BtlInput_Push` | 12 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_input.c` |
| 001d4ce8 | `BtlInput_Pop` | 52 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_input.c` |
| 001d8e50 | `BtlClash_UpdateA` | 1 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_flag_clash.c` |
| 001d9518 | `BtlClash_UpdateC` | 35 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_char_flag_clash.c` |
| 001dffe0 | `BtlMove_UpdateDefenseTimers` | 10 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_char_move.c` |
| 001e0d68 | `BtlAct_PrepareAttack` | 4 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_action.c` |
| 001e10f8 | `BtlAct_SetFormRandom` | 184 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_action.c` |
| 001e12d0 | `BtlAct_CheckForced` | 3 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_char_action.c` |
| 001e16c0 | `BtlAct_UpdateGauges` | 4 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_char_action.c` |
| 001e2a88 | `BtlAct_Action04` | 4 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_action.c` |
| 001e3f48 | `BtlAct_RushRapidHandler` | 4 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_act_a.c` |
| 001ec058 | `BtlAct_Action39` | 3 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_act_c.c` |
| 001ece38 | `BtlAct_Action42` | 2 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_act_c.c` |
| 001ecfc0 | `BtlAct_Action43` | 3 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_act_c.c` |
| 001ee968 | `BtlAct_NeutralHandler` | 4 | ausente | ausente | sem par | `não localizado` |
| 001f03f8 | `BtlAct_AscendHandler` | 2 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_act_d.c` |
| 001f0640 | `BtlAct_DescendHandler` | 2 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_act_d.c` |
| 001f2558 | `BtlAct_VanishStepHandler` | 4 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_act_e.c` |
| 001f47c8 | `BtlAct_ClashBlowsHandler` | 3 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_e.c` |
| 001f4e98 | `BtlAct_ClashExchangeHandler` | 22 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_e.c` |
| 001f55a8 | `BtlSuper_RequestHitStop` | 4 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_act_f.c` |
| 001f6518 | `BtlAct_SuperBeamHandler` | 12 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_act_f.c` |
| 001f6bc0 | `BtlAct_SuperWarpBeamHandler` | 7 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_act_f.c` |
| 001fb660 | `BtlAct_ClashStruggleHandler` | 3 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_f.c` |
| 001fba90 | `BtlAct_ClashLostHandler` | 12 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_f.c` |
| 001fc598 | `BtlAct_Throw` | 1 | ausente | ausente | sem par | `não localizado` |
| 001fc918 | `BtlAct_Thrown` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_h_b.c` |
| 001fdfa8 | `BtlAct_TransformA` | 3 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_h_b.c` |
| 001fe358 | `BtlAct_TransformB` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_h_b.c` |
| 001fe620 | `BtlAct_TransformC` | 5 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_h_b.c` |
| 001fe960 | `BtlAct_TransformD` | 3 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_h_b.c` |
| 001fee08 | `BtlAct_TransformE` | 3 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_h_b.c` |
| 002004c8 | `BtlSkill_Apply` | 1412 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_act_h_b.c` |
| 00200b60 | `BtlAct_SkillBasic` | 6 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_act_h_b.c` |
| 00200f20 | `BtlAct_SkillTeleport` | 3 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_act_h_b.c` |
| 00201218 | `BtlAct_SkillInstant` | 3 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_act_h_b.c` |
| 00201e18 | `BtlDecide_Attack` | 4 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_act_h_b.c` |
| 002033c8 | `BtlAct_CanTransform` | 1 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_j.c` |
| 00203610 | `BtlAct_QueueTransform` | 31 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_act_j.c` |
| 002039b0 | `BtlAct_QueueFusion` | 45 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_act_j.c` |
| 00203ce0 | `BtlAct_CanUseTechnique` | 8 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_act_j.c` |
| 00203fb0 | `BtlAct_CanUseSkill` | 4 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_act_j.c` |
| 00207170 | `BtlCharApi_GetMemberUnk60` | 12 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_api.c` |
| 00207210 | `BtlCharApi_IsAction103OrFlagA6` | 90 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_char_api.c` |
| 0020ab60 | `BtlCtrl_Transform` | 21 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_capi_b.c` |
| 0020ae88 | `BtlCtrl_UseTechnique` | 1 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_capi_b.c` |
| 0020c5c8 | `BtlCtrl_GetChangePrompt` | 4 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_tech_a.c` |
| 0020d2c0 | `BtlAtk_ApplyAbilities` | 2 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_tech_a.c` |
| 0020e090 | `BtlParam_GetFlags` | 20 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_tech_a.c` |
| 0020e1b0 | `BtlParam_GetSlotCost` | 8 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_tech_a.c` |
| 0020e250 | `BtlParam_GetSlotA8` | 36 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_tech_a.c` |
| 0020e5c0 | `BtlParam_GetType` | 22 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_tech_a.c` |
| 00211718 | `BtlSuper_GetThrowChara` | 69 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_tech_b.c` |
| 002117c0 | `BtlSuper_GetThrowCostume` | 148 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_tech_b.c` |
| 00211af0 | `BtlSuper_GetDamage` | 1 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/btl_tech_b.c` |
| 00211e78 | `BtlSuper_GetStagePlacement` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_tech_b.c` |
| 0021c5b0 | `HudGauge_UpdateHp` | 2 | delta de fonte | delta de fonte | diferentes | `src/battle/hud_a_d.c` |
| 0021e0e0 | `HudGauge_UpdateBlast` | 28 | delta de fonte | delta de fonte | diferentes | `src/battle/hud_b.c` |
| 0021e518 | `HudGauge_UpdateStatIcons` | 456 | delta de fonte | delta de fonte | diferentes | `src/battle/hud_b.c` |
| 0021f438 | `HudGauge_ClearFaceTexMark` | 25 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/hud_b.c` |
| 0021f480 | `HudGauge_DrawFace` | 7 | delta de fonte | delta de fonte | diferentes | `src/battle/hud_b.c` |
| 0021f8b0 | `HudGauge_SetStatIcons` | 9 | delta de fonte | delta de fonte | diferentes | `src/battle/hud_b.c` |
| 0021fc10 | `HudGauge_Init` | 641 | delta de fonte | delta de fonte | diferentes | `src/battle/hud_b.c` |
| 0022ab28 | `HudNotice_GetVoiceBase` | 12 | delta de fonte | delta de fonte | diferentes | `src/battle/hud_e.c` |
| 0023d510 | `DemoCam_Update` | 9 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_demo_cam.c` |
| 00240940 | `StgDbg_FreeFile` | 48 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/stg_a.c` |
| 00243470 | `BtlStage_GetChangeTarget` | 16 | delta de fonte | delta de fonte | diferentes | `src/battle/stg_b.c` |
| 00243ed0 | `StgAmb_Start` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/stg_b.c` |
| 00249a28 | `BtlObj_Setup` | 52 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_obj.c` |
| 00249c60 | `BtlObj_RequestCharaModel` | 88 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_obj.c` |
| 0024b510 | `BtlRes_Init` | 57 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_obj.c` |
| 0024bbe8 | `BtlObjAnim_Retarget` | 34 | delta de fonte | delta de fonte | diferentes | `src/battle/bobj_a.c` |
| 0024eb38 | `BtlObjFace_Init` | 25 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/bobj_a.c` |
| 0024f8a8 | `BtlObj_GetFaceTexture` | 13 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/bobj_a.c` |
| 0024fa50 | `BtlObj_BindTables` | 275 | delta de fonte | delta de fonte | diferentes | `src/battle/bobj_a.c` |
| 0024ffe8 | `BtlObj_BindCommonTables` | 200 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/bobj_a.c` |
| 002500e8 | `BtlObj_SetColorMode` | 1 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/bobj_a.c` |
| 00259680 | `BtlScript_GetVoiceFile` | 29 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_script.c` |
| 0025aa38 | `BtlScriptCmd_LoadText` | 13 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_script_cmd.c` |
| 0025aaa0 | `BtlScriptCmd_LoadFile8` | 6 | delta de fonte | delta de fonte | diferentes | `src/battle/btl_script_cmd.c` |
| 0025adb8 | `BtlScriptCmd_PlayBgm` | 2 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/btl_script_cmd.c` |
| 0025b5b8 | `BtlScriptCmd_Battle` | 1 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/btl_script_cmd.c` |
| 0025d468 | `ChrView_GetModelFile` | 64 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_d.c` |
| 0025d578 | `ChrView_SetupCamera` | 5 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_a_d.c` |
| 0025d638 | `ChrView_StepLoad` | 27 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_d.c` |
| 0025d850 | `ChrView_StepLoadStage` | 2 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/view_a_d.c` |
| 0025dc20 | `ChrView_Init` | 23 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_d.c` |
| 0025df30 | `Progress_ClearSession` | 4 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/view_a_e.c` |
| 0025ef98 | `ChrGrid_IsSelectable` | 8 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025efc8 | `ChrGrid_MoveRight` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f048 | `ChrGrid_MoveLeft` | 4 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f0d0 | `ChrGrid_MoveDown` | 8 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f190 | `ChrGrid_MoveUp` | 8 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f248 | `ChrGrid_NextForm` | 10 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f298 | `ChrGrid_PrevForm` | 10 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f2e8 | `ChrGrid_FixCursor` | 9 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f380 | `StgGrid_IsSelectable` | 7 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f398 | `StgGrid_MoveRight` | 10 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f400 | `StgGrid_MoveLeft` | 10 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f458 | `StgGrid_MoveRightWrap` | 10 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f4c8 | `StgGrid_MoveDown` | 10 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f570 | `StgGrid_MoveUp` | 10 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025f610 | `ChrGrid_Build` | 15 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025fc50 | `StgGrid_ApplyUnlocks` | 8 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025fd60 | `BgmList_ApplyUnlocks` | 2 | delta de fonte | delta de fonte | diferentes | `src/battle/view_a_e.c` |
| 0025fe00 | `TextBox_Init` | 26 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/view_a_e.c` |
| 00261650 | `ChrTbl_IsRelated` | 76 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/battle/view_b_c.c` |
| 00261738 | `CpuLevel_FromSetting` | 29 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/view_b_c.c` |
| 002617f0 | `Demo_SetupBattle` | 3 | igual à v0.1.37 | delta de fonte | diferentes | `src/battle/view_b_c.c` |
| 00262890 | `ShenScene_StepLoad` | 2 | delta de fonte | igual à v0.1.37 | diferentes | `src/battle/view_b_d.c` |
| 00264ab8 | `File_LoadPartitionNw` | 8 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/file.c` |
| 00264af0 | `File_IsPartitionLoaded` | 3 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/file.c` |
| 00264b18 | `File_WaitPartition` | 3 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/file.c` |
| 00264b68 | `File_WaitPartitionTimeout` | 3 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/file.c` |
| 00264bd0 | `File_Init` | 2 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/file.c` |
| 00264bf0 | `File_InitAdx` | 12 | delta de fonte | igual à v0.1.37 | diferentes | `src/sys/file.c` |
| 002654d8 | `File_OpenById` | 52 | delta de fonte | delta de fonte | diferentes | `src/sys/file.c` |
| 00265528 | `File_StartAdxById` | 63 | delta de fonte | delta de fonte | diferentes | `src/sys/file.c` |
| 00265850 | `Adx_Play` | 3 | delta de fonte | igual à v0.1.37 | diferentes | `src/sys/adx.c` |
| 002659a0 | `Adx_PlayPaused` | 3 | delta de fonte | igual à v0.1.37 | diferentes | `src/sys/adx.c` |
| 00265e38 | `Voice_PlayCharaEx` | 32 | delta de fonte | igual à v0.1.37 | diferentes | `src/sys/adx.c` |
| 00266088 | `Save_UnlockAll` | 6 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/save.c` |
| 002662a8 | `Save_SetDefaults` | 46 | igual à v0.1.37 | igual à v0.1.37 | iguais | `src/sys/save.c` |
| 00269550 | `ADXF_LoadPartitionRangeNw` | 828 | ausente | ausente | sem par | `não localizado` |
| 0026bcc0 | `ADXF_GetNumFiles` | 860 | ausente | ausente | sem par | `não localizado` |
| 00271618 | `adxstmf_stat_exec` | 136 | ausente | ausente | sem par | `não localizado` |
| 00282018 | `PS2RNA_GetStartSmpl` | 212 | ausente | ausente | sem par | `não localizado` |
| 00282230 | `PS2RNA_SetTotalNumSmpl` | 68 | ausente | ausente | sem par | `não localizado` |
| 00297dd0 | `sceMpegAddCallback` | 516 | ausente | ausente | sem par | `não localizado` |
| 0029c250 | `sceMpegAddStrCallback` | 56 | ausente | ausente | sem par | `não localizado` |
| 002bd230 | `Shen_Main` | 3 | igual à v0.1.37 | delta de fonte | diferentes | `src/sys/late_a.c` |
| 002c3480 | `gBattleTimeLimitTbl` | 2 | ausente | ausente | sem par | `não localizado` |
| 002c7038 | `gAfsPartitionTbl` | 5 | ausente | ausente | sem par | `não localizado` |
| 002c70e8 | `gAdxChannelGainTbl` | 3 | ausente | ausente | sem par | `não localizado` |
| 002eb6a0 | `gGfxLensCornerOfs` | 56 | ausente | ausente | sem par | `não localizado` |
| 002ec2f0 | `gVu0AxisZW` | 49 | ausente | ausente | sem par | `não localizado` |
| 002ef290 | `gBtlSndBankMask` | 285 | ausente | ausente | sem par | `não localizado` |
| 002f1ad8 | `gBtlClockTickMs` | 52 | ausente | ausente | sem par | `não localizado` |
| 002f34c0 | `gFileDirName` | 4 | ausente | ausente | sem par | `não localizado` |
| 002fc328 | `gVu0HalfPi` | 41 | ausente | ausente | sem par | `não localizado` |
| 002fe940 | `gMcFlow` | 9 | ausente | ausente | sem par | `não localizado` |
