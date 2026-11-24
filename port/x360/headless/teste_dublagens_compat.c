/*
 * Funções PortGame_* que os fontes do jogo (bobj_a.c, btl_scene.c...) pedem desde o BT4, para os testes teste_dublagens_*
 * que compilam esses fontes sem o port inteiro. Valem para o BT3 normal. São fracas: um teste cuja própria fonte (ou o
 * port de verdade) define a sua vence sem conflito.
 */
int PortGame_IsBT4(void) __attribute__((weak));
int PortGame_IsBT4(void) { return 0; }
int PortGame_ModelCharacter(int id) __attribute__((weak));
int PortGame_ModelCharacter(int id) { return (id - 1424) / 10; }
void PortGame_RepairModelBody(void *body, int size, int model) __attribute__((weak));
void PortGame_RepairModelBody(void *body, int size, int model) { (void)body; (void)size; (void)model; }
void *PortGame_Metadata(int chara, int kind) __attribute__((weak));
void *PortGame_Metadata(int chara, int kind) { (void)chara; (void)kind; return 0; }
void *PortGame_AnimationBuffer(void *original) __attribute__((weak));
void *PortGame_AnimationBuffer(void *original) { return original; }
int PortGame_AnimationCapacity(void) __attribute__((weak));
int PortGame_AnimationCapacity(void) { return 0xC000; }
int PortGame_CheckAnimation(void *data, int size) __attribute__((weak));
int PortGame_CheckAnimation(void *data, int size) { (void)data; (void)size; return 0; }
/* O gancho big-endian do BPE (carga híbrida): sem a carga híbrida, devolve 0 e o bpe.c segue o caminho normal. */
int Port_HbBpe(void *src, void *dst, int *raw, void **res) __attribute__((weak));
int Port_HbBpe(void *src, void *dst, int *raw, void **res) { (void)src; (void)dst; (void)raw; (void)res; return 0; }
