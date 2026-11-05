/* Entradas neutras dos serviços de PC da v0.1.37, ausentes no console e
   nas referências sem janela. Nenhuma delas abre rede, janela ou thread. */
#include <stdint.h>
#include <stddef.h>
int gPortOverlayOpen, gPortTboSpar, gPortScreen;
void PortA11y_GameTick(void) {}
void PortA11y_StreamStart(const char *path) { (void)path; }
float PortA11y_StreamGain(const void *player) { (void)player; return 1.0f; }
void PortPanels_GameTick(void) {}
int Port_NetFixedStart(void) { return 0; }
int Port_NetSpeedMilli(void) { return 1000; }
void PortInput_Fresh(void) {}
void Port_PadVibrate(int socket, int small, int large) { (void)socket; (void)small; (void)large; }
void PortLanguage_Run(void) {}
int PortScreen_Main(void) { return 0; }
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
