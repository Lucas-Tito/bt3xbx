/*
 * F2: o jogo sem janela no 360 (decisão 15 e plano, F2): a luta de demonstração inteira, sem desenho nem som, para
 * medir quanto a lógica do jogo custa por quadro no Xenon com a FPU de verdade e para comparar o resultado.
 *
 * Com BT3_LOG=1, a thread principal limpa a tela com a cor da fase (nunca para: a Guide congela o console se ela parar):
 *   preto    preparando a memória e as tabelas do disco (antes do D3D, de propósito: ver Preparar)
 *   amarelo  um instante, entre o D3D e o jogo
 *   azul     a luta rodando
 *   verde    terminou bem; qualquer botão volta para o dashboard
 *   vermelho falhou (o log diz onde: game:\bt3xbx.log, game:\output.txt)
 * Sem log, o fundo é preto. Uma exceção gera crash.txt e uma caixa do sistema.
 * A ISO recusada tem uma caixa do sistema sobre o preto, e o jogo não começa (decisão 23).
 * O jogo roda noutra thread, com pilha grande e a FPU em truncamento (o modelo do PS2 para soma e multiplicação).
 * Com BT3_GS=gpu (F3, etapa 7) o jogo desenha: o dispositivo passa para a thread do jogo, que apresenta um quadro por
 * quadro do GS (port/x360/src/gs/gs_d3d.cpp), e a main só espera; quando o jogo termina, ela pega o dispositivo de
 * volta para a cor do fim.
 * Por quadro: game:\hash.txt, só com BT3_HASH no environment.txt (o mesmo formato da build de PC, para
 * port/x360/tools/compara.py), e o tempo de cada
 * quadro no log (port/x360/src/f2/estado360.c).
 */
#include <xtl.h>
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "diario.h"
#include "iso360.h"
#include "iso_avisos.h"
#include "iso_tela.h"
#include "importa_tela.h"
#include "som/som360.h"
#include "queda360.h"
#include "queda_teste360.h"
#include "f2/amostra360.h"
extern "C" void Vn_Configurar(const char *valor);
extern "C" void Vn_ConfigurarBlocos(const char *liga, const char *confere);
extern "C" int gVnBlocos;
extern "C" void Vn_ConfigurarDireto(const char *liga, const char *confere);
extern "C" int gVnDireto;
extern "C" void Vn_ConfigurarDireto2(const char *liga, const char *confere);
extern "C" int gVnDireto2;
extern "C" int gVnDireto2Estraga;
extern "C" void Vn_ConfigurarLuz(const char *liga, const char *confere);
extern "C" int gVnLuz;
extern "C" int gVnLuzEstraga;

extern "C" {
void Port_MapMemory(void);              /* port/src/plat_mem.c, ramo PORT_X360 */
int __real_main(int argc, char **argv); /* src/main.c, renomeado por c89.py */
void *Port_X360Reserve(unsigned addr, unsigned size);
void Port_Sair(int codigo);
int MpegMede_Rodar(void);                   /* mpeg_mede.c (F6, etapa 6): 0 sem BT3_MPEG_MEDE */
void Port_Abortar(void);
void Ambiente_Carregar(const char *caminho); /* posix360.c */
void Estado_Resumo(void);                  /* estado360.c */
void GsD3d_EntregaResumo(int final);      /* gs_d3d.cpp: o BT3_ENTREGA_UNICA da rodada inteira */
void GsDraw_GifEstadoResumo(int final);    /* gs_draw.c: o BT3_GIF_ESTADO da rodada inteira */
void Gs_EnvioPixelResumo(int final);       /* gs_core.c: o BT3_ENVIO_PIXEL da rodada inteira */
void Gs_PaletaResumo(int final);           /* gs_core.c: o BT3_PALETA_RAPIDA da rodada inteira */
void Gs_BrilhoResumo(int final);           /* gs_core.c: o BT3_BRILHO_GPU (ou o BT3_PALETA_DIAG) da rodada inteira */
void Gs_TexAdiadaResumo(int final);        /* gs_core.c: o BT3_TEX_ADIADA da rodada inteira */
void Gs_CopiaAntesResumo(int final);       /* gs_core.c: o BT3_COPIA_ANTES da rodada inteira */
void Gs_SomaMemoResumo(int final);         /* gs_core.c: o BT3_SOMA_MEMO da rodada inteira */
void Gs_ClutDiretoResumo(int final);       /* gs_core.c: o BT3_CLUT_DIRETO da rodada inteira */
void Gs_GifVertResumo(int final);          /* gs_core.c: o decodificador do BT3_GIF_VERTICES da rodada inteira */
void GsDraw_GifSegueResumo(int final);     /* gs_draw.c: o desenho seguido do BT3_GIF_VERTICES da rodada inteira */
void GsVu1_CenarioEnxutoResumo(int final); /* gs_vu1.c: o BT3_CENARIO_ENXUTO da rodada inteira */
void Port_X360FecharSaida(void);           /* posix360.c */
extern const char *volatile gPortStage;    /* plat_mem.c: até onde o arranque chegou */
void GsD3d_Soltar(void);                   /* port/x360/src/gs/gs_d3d.cpp */
void Port_GsPararJa(void);                 /* a mesma, sem esperar (a queda do jogo) */
extern volatile int gGsThreadEstado;       /* gs_core.c: 0 sem thread de gravação, 1 ociosa, 2 gravando, 3 canal da GIF */
extern volatile int gGsDesenhoEstado;      /* gs_draw.c: 0 sem thread de desenho, 1 ociosa, 2 desenhando, 3 repetindo, 4 init */
void GsDraw_DesenhoPararJa(void);          /* gs_draw.c: a de desenho sai sem esperar e solta o dispositivo (uma queda) */
void GsDraw_DesenhoCaiu(void);             /* gs_draw.c: a de desenho caiu: quem espera por ela segue */
int Port_UnpackPendenteNaQueda(char *linha, int n); /* port/x360/conv/conv_jogo.c: a guarda do Sprite_Unpack */
D3DDevice *gX360Dev;                       /* o dispositivo, para o backend do GS */
/* o que o vigia lê da thread do jogo (sem xbdm não há como ler o contexto de outra thread no console) */
extern volatile const char *gGsD3dEtapa;   /* gs_d3d.cpp: onde o fim do quadro está (a thread que desenha) */
extern volatile const char *gGsD3dEtapaGrav; /* gs_d3d.cpp: onde a parte do backend que roda na gravação está */
extern volatile unsigned gGsD3dQuadros;    /* quadros apresentados */
extern volatile unsigned gGsVu1Instr, gGsVu1Prog; /* port/src/gs/gs_vu1.c: instruções interpretadas, programa */
extern unsigned gGsFrame, gPortVBlanks;    /* gs_core.c, plat_stub.c */
extern volatile unsigned gX360Luta;        /* estado360.c */
}

/* BT3_GS=gpu: a main só espera; a cada 50 ms olha se a thread do jogo andou (vblank ou quadro apresentado). Parada
   há 3 s, o log diz onde ela estava, de novo a cada 5 s: a primeira rodada travou no começo da luta sem dizer nada, e
   com o jogo parado ninguém apresenta (nem a Guide abre). (degrau 2, etapa 4) O estado das três threads (o jogo, a
   gravação e o desenho) e as duas etapas do backend (a do desenho e a da gravação). */
static void Vigiar(void) {
    static unsigned vb = ~0u, qd = ~0u, vu, falas;
    static DWORD desde, ultimaFala;
    DWORD agora = GetTickCount();
    if (gPortVBlanks != vb || gGsD3dQuadros != qd) {
        if (falas != 0 && agora - desde >= 3000) {
            Diario_Escrever("vigia: a thread do jogo voltou a andar depois de %u ms", (unsigned)(agora - desde));
        }
        vb = gPortVBlanks;
        qd = gGsD3dQuadros;
        vu = gGsVu1Instr;
        desde = agora;
        falas = 0;
        return;
    }
    if (agora - desde < 3000 || (falas != 0 && agora - ultimaFala < 5000) || falas >= 30) {
        return;
    }
    Diario_Escrever("vigia: a thread do jogo está parada há %u ms: vblank %u, quadro do GS %u, %u apresentados, desenho: %s, luta "
                    "desde o vblank %u; VU1: programa de %u instruções, %u instruções interpretadas desde a última olhada; "
                    "thread de gravação: %s (backend: %s); thread de desenho: %s",
                    (unsigned)(agora - desde), gPortVBlanks, gGsFrame, gGsD3dQuadros, (const char *)gGsD3dEtapa, gX360Luta,
                    gGsVu1Prog, gGsVu1Instr - vu,
                    gGsThreadEstado == 0 ? "não há" : gGsThreadEstado == 1 ? "ociosa (o jogo não entrega)" :
                    gGsThreadEstado == 2 ? "gravando uma lista" : "no canal da GIF", (const char *)gGsD3dEtapaGrav,
                    gGsDesenhoEstado == 0 ? "não há" : gGsDesenhoEstado == 1 ? "ociosa (a gravação não entrega)" :
                    gGsDesenhoEstado == 2 ? "desenhando um retrato" : gGsDesenhoEstado == 3 ? "repetindo o último quadro" :
                    "no init do backend");
    vu = gGsVu1Instr;
    ultimaFala = agora;
    falas++;
}

static volatile DWORD gThreadGravacao;       /* a thread de gravação do gs_core.c (BT3_GS_THREAD), 0 sem ela */
static volatile DWORD gThreadDesenho;        /* a thread de desenho do gs_draw.c (BT3_GS_DESENHO), 0 sem ela */
static volatile DWORD gCor = 0xFFE0C000;     /* amarelo */
static volatile LONG gTerminou = 0;
static volatile LONG gCodigo = 0;
#include "falha360.h"

static DWORD gThreadJogo, gThreadPrincipal;
static DWORD WINAPI VoltarAoDashboard(LPVOID arg);

/* O endereço zero não pode ser reserva de jogo. O acesso volatile vira uma AV real, sem escrever fora da RAM. */
extern "C" void Port_QuedaTeste360(int desenho, int luta, unsigned quadro) {
    if (QuedaTeste_DeveCair(desenho, luta, quadro)) {
        Diario_Escrever("queda de teste: acesso inválido na thread de %s, quadro de luta %u", desenho ? "desenho" : "jogo", quadro);
        volatile unsigned valor = *(volatile unsigned *)0;
        (void)valor;
    }
}

extern "C" void *Port_X360Reserve(unsigned addr, unsigned size) {
    return VirtualAlloc((void *)addr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

/* (F5, etapa 8, degrau 1) O primeiro que a thread de gravação do gs_core.c faz: a identidade (a saída e a queda tratam a
   thread como a do jogo) e o processador. A thread de hardware 0: o jogo está na 2 e o áudio na 4 e na 5; a 3 nunca. */
extern "C" void Port_GsThreadPartida(void) {
    _controlfp(_RC_CHOP, _MCW_RC); /* (a CreateThread do posix360.c já faz; o gravador também trunca) */
    XSetThreadProcessor(GetCurrentThread(), 0);
    gThreadGravacao = GetCurrentThreadId();
    Diario_Escrever("thread de gravação do GS (BT3_GS_THREAD) na thread de hardware 0");
}

/* (BT3_AMOSTRA_ALVO) o ThreadId da thread de gravação, 0 enquanto ela não nasceu: o amostrador a abre pelo KTHREAD */
extern "C" DWORD Port_IdGravacao360(void) {
    return gThreadGravacao;
}

/* (F5, etapa 8, degrau 2, etapa 4) O primeiro que a thread de desenho do gs_draw.c faz (BT3_GS_DESENHO=1): a identidade (a
   queda dela tem ramo próprio no AoMorrer) e o processador, pelo BT3_GS_DESENHO_HW: 5 (o padrão desde 31/10, a irmã do
   misturador do áudio, no núcleo 2: tira o desenho do núcleo do jogo; na tela dividida o trabalho p50 caiu de 33,3 para
   30,2 ms sem falta no som, e o duelo de um jogador ficou igual; plano/F8/13-tela-dividida.md, ponto A), 4 (a irmã do
   XAudio2), 3 (o padrão até 31/10, a irmã do jogo, no núcleo 1) ou 1 (a irmã da gravação, no núcleo 0), para comparar;
   conferir o som pelas linhas "som (vigia)". Nunca a 0 e a 2 (gravação e jogo). */
extern "C" void Port_GsDesenhoPartida(void) {
#pragma warning(suppress : 4996) /* (o getenv é o de posix360.c, que lê o environment.txt) */
    const char *e = getenv("BT3_GS_DESENHO_HW");
    int hw = e != NULL ? atoi(e) : 5;
    _controlfp(_RC_CHOP, _MCW_RC); /* (o mesmo arredondamento do frame_end na thread de gravação) */
    if (hw != 1 && hw != 3 && hw != 4 && hw != 5) {
        Diario_Escrever("BT3_GS_DESENHO_HW=%s recusado (só 1, 3, 4 ou 5): fica a 5", e);
        hw = 5;
    }
    XSetThreadProcessor(GetCurrentThread(), (DWORD)hw);
    gThreadDesenho = GetCurrentThreadId();
    Diario_Escrever("thread de desenho do GS (BT3_GS_DESENHO) na thread de hardware %d", hw);
}

/* exit() e abort() do jogo e do port (c89.py os renomeia): grava o que falta e encerra só a thread do jogo. */
extern "C" void Port_Sair(int codigo) {
    Diario_Escrever("saída do jogo com código %d (%s)", codigo, gPortStage);
    if (codigo != 0) Falha_Registrar(codigo, gPortStage);
    Amostra_Parar();
    Estado_Resumo();
    GsD3d_EntregaResumo(1); /* (a janela do roteiro emudece os trechos) */
    GsDraw_GifEstadoResumo(1); /* (a janela do roteiro emudece os trechos: a luta só aparece aqui) */
    Gs_EnvioPixelResumo(1);
    Gs_PaletaResumo(1);
    Gs_BrilhoResumo(1);
    Gs_TexAdiadaResumo(1);
    Gs_CopiaAntesResumo(1);
    Gs_SomaMemoResumo(1);
    Gs_ClutDiretoResumo(1);
    Gs_GifVertResumo(1);
    GsDraw_GifSegueResumo(1);
    GsVu1_CenarioEnxutoResumo(1);
    gPortStage = "game shutdown";
    /* A main usa a mesma desmontagem com teto para a saída normal e para a queda. */
    GsD3d_Soltar();
    InterlockedExchange(&gCodigo, codigo);
    InterlockedExchange((volatile LONG *)&gCor, codigo == 0 ? 0xFF20A040 : 0xFFC02020);
    InterlockedExchange(&gTerminou, 1);
    ExitThread((DWORD)codigo);
}

/* O backend já registrou o motivo preciso. A main desmonta tudo e sai sem esperar botão. */
extern "C" void Port_FalhaVideo360(void) {
    Diario_Escrever("vídeo: inicialização recusada; encerrando o jogo e voltando ao dashboard");
    Diario_Descarregar();
    Port_Sair(7);
}

/* O complemento de equipamentos do BT4 (native-bt4-custom.bin) está corrompido (plat_game.c, no lugar do exit(2) do
   upstream). Quem chama é a thread do jogo, no meio do menu: ela só marca o motivo e sai por Port_Sair, como a queda.
   A main desmonta as threads e o áudio como em toda saída e, com o D3D de volta, mostra a caixa do sistema
   (MostrarRecusa, a mesma da recusa dos mods) e vai ao dashboard por XLaunchNewImage numa thread nova. */
static volatile LONG sRecusaJogo;
extern "C" void Port_X360ComplementoBT4Corrompido(void) {
    Diario_Escrever("complemento do BT4 (native-bt4-custom.bin) corrompido: caixa do sistema e volta ao dashboard");
    Diario_Descarregar();
    InterlockedExchange(&sRecusaJogo, ISO_COMPLEMENTO_BT4);
    Port_Sair(2);
}

/* Checkpoint sem trava: uma queda do desenho não deixa o jogo alimentando um GS já parado. */
extern "C" void Port_GsInterromperJogo360(void) {
    if (gTerminou && GetCurrentThreadId() == gThreadJogo) Port_Sair(5);
}

extern "C" void Port_Abortar(void) {
    Port_Sair(3);
}

/* Nunca desreferenciar a pilha danificada fora deste SEH. Não chama o filtro global de novo. */
static int LerPilha(unsigned endereco, unsigned *valor) {
    __try {
        *valor = *(volatile unsigned *)endereco;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static LONG WINAPI AoMorrer(LPEXCEPTION_POINTERS p) {
    /* Só a primeira queda publica o contexto. Nada de disco, diário síncrono ou CRT no filtro,
       inclusive quando a origem for uma callback do áudio nas threads de hardware 4 e 5. */
    if (InterlockedCompareExchange(&sQuedaTomada, 1, 0) == 0) {
        sQueda.thread = GetCurrentThreadId();
        sQueda.vb = gPortVBlanks;
        sQueda.quadro = gGsFrame;
        strncpy(sQueda.fase, gPortStage, sizeof(sQueda.fase) - 1);
        if (p != NULL && p->ExceptionRecord != NULL && p->ContextRecord != NULL) {
            const CONTEXT *c = p->ContextRecord;
            sQueda.contexto = 1;
            sQueda.codigo = (unsigned)p->ExceptionRecord->ExceptionCode;
            sQueda.iar = (unsigned)c->Iar;
            sQueda.lr = (unsigned)c->Lr;
            if (p->ExceptionRecord->NumberParameters >= 2) {
                sQueda.acesso = (unsigned)p->ExceptionRecord->ExceptionInformation[0];
                sQueda.endereco = (unsigned)p->ExceptionRecord->ExceptionInformation[1];
            }
            sQueda.r[0] = (unsigned __int64)c->Gpr0;
            sQueda.r[1] = (unsigned __int64)c->Gpr1;
            sQueda.r[2] = (unsigned __int64)c->Gpr2;
            sQueda.r[3] = (unsigned __int64)c->Gpr3;
            sQueda.r[4] = (unsigned __int64)c->Gpr4;
            sQueda.r[5] = (unsigned __int64)c->Gpr5;
            sQueda.r[6] = (unsigned __int64)c->Gpr6;
            sQueda.r[7] = (unsigned __int64)c->Gpr7;
            sQueda.r[8] = (unsigned __int64)c->Gpr8;
            sQueda.r[9] = (unsigned __int64)c->Gpr9;
            sQueda.r[10] = (unsigned __int64)c->Gpr10;
            sQueda.r[11] = (unsigned __int64)c->Gpr11;
            sQueda.r[12] = (unsigned __int64)c->Gpr12;
            sQueda.r[13] = (unsigned __int64)c->Gpr13;
            sQueda.r[14] = (unsigned __int64)c->Gpr14;
            sQueda.r[15] = (unsigned __int64)c->Gpr15;
            sQueda.r[16] = (unsigned __int64)c->Gpr16;
            sQueda.r[17] = (unsigned __int64)c->Gpr17;
            sQueda.r[18] = (unsigned __int64)c->Gpr18;
            sQueda.r[19] = (unsigned __int64)c->Gpr19;
            sQueda.r[20] = (unsigned __int64)c->Gpr20;
            sQueda.r[21] = (unsigned __int64)c->Gpr21;
            sQueda.r[22] = (unsigned __int64)c->Gpr22;
            sQueda.r[23] = (unsigned __int64)c->Gpr23;
            sQueda.r[24] = (unsigned __int64)c->Gpr24;
            sQueda.r[25] = (unsigned __int64)c->Gpr25;
            sQueda.r[26] = (unsigned __int64)c->Gpr26;
            sQueda.r[27] = (unsigned __int64)c->Gpr27;
            sQueda.r[28] = (unsigned __int64)c->Gpr28;
            sQueda.r[29] = (unsigned __int64)c->Gpr29;
            sQueda.r[30] = (unsigned __int64)c->Gpr30;
            sQueda.r[31] = (unsigned __int64)c->Gpr31;
            Queda_CapturarPilha(LerPilha);
        }
        sRelatorioThread = CreateThread(NULL, 64 * 1024, Queda_Relatar,
            GetCurrentThreadId() == gThreadPrincipal ? (LPVOID)1 : NULL, CREATE_SUSPENDED, NULL);
        if (sRelatorioThread != NULL) {
            XSetThreadProcessor(sRelatorioThread, 1);
            ResumeThread(sRelatorioThread);
        }
    }
    Som360_MarcarQueda();
    gCor = 0xFFC02020;
    __lwsync();
    InterlockedExchange(&gTerminou, 1);
    if (gThreadDesenho != 0 && GetCurrentThreadId() == gThreadDesenho) {
        GsDraw_DesenhoCaiu();
        GsD3d_Soltar();
        ExitThread(7);
    }
    if (gThreadGravacao != 0 && GetCurrentThreadId() == gThreadGravacao) {
        if (gThreadDesenho != 0) GsDraw_DesenhoPararJa();
        GsD3d_Soltar();
        ExitThread(6);
    }
    if (GetCurrentThreadId() == gThreadJogo) {
        if (gThreadGravacao != 0) Port_GsPararJa();
        if (gThreadDesenho != 0) GsDraw_DesenhoPararJa();
        GsD3d_Soltar();
        ExitThread(5);
    }
    if (GetCurrentThreadId() == gThreadPrincipal && sRelatorioThread == NULL) XLaunchNewImage(NULL, 0);
    ExitThread(8);
    return EXCEPTION_EXECUTE_HANDLER;
}

static DWORD WINAPI Jogo(LPVOID arg) {
    static char nome[] = "default.xex";
    static char *argv[] = {nome, NULL};
    int r;
    (void)arg;
    _controlfp(_RC_CHOP, _MCW_RC); /* soma e multiplicação truncadas, como no PS2 (decisões 4 e 5) */
    sPreparando = false;
    gPortStage = "game initialization";
    Diario_Escrever("jogo começando (%s)", gPortStage);
    gCor = 0xFF2040C0; /* azul */
    if (MpegMede_Rodar()) { /* (F6, etapa 6) BT3_MPEG_MEDE=1: só a medição do decodificador dos filmes, e sai */
        Port_Sair(0);
    }
    r = __real_main(1, argv);
    Port_Sair(r);
    return 0;
}

/* A memória do jogo (endereços fixos) e as tabelas do disco, antes do D3D e da pilha grande do jogo: no 360 os
   endereços baixos saem de baixo para cima, e o que for alocado antes pode ocupar a faixa do heap do jogo. Numa
   thread própria porque uma falha aqui sai por Port_Sair (ExitThread), e a main tem de seguir para o aviso da falha. */
static DWORD WINAPI Preparar(LPVOID arg) {
    (void)arg;
    Diario_Escrever("preparando a memória e as tabelas do disco");
    Port_MapMemory();
    return 0;
}

/* A ISO foi recusada: a caixa de mensagem do sistema por cima da tela preta.
   A caixa só aparece com a tela sendo apresentada, então a main apresenta enquanto ela está aberta (sem bloquear:
   a Guide congela o console se ninguém apresentar). O texto, os botões, o resultado e o XOVERLAPPED ficam fora da
   pilha: o sistema os usa depois da chamada voltar. Se outra tela do sistema estiver aberta (ERROR_ACCESS_DENIED),
   tenta de novo por 10 s; se mesmo assim não abrir, fica só a tela preta, e o log diz por quê. Devolve true se a caixa
   abriu e fechou: o OK leva direto ao dashboard (o jogo nunca começou). Se não abriu, a tela parada e um botão voltam
   ao dashboard. */
static bool MostrarRecusa(D3DDevice *dev, int motivo) {
    const wchar_t *kTitulo, *kTexto;
    static LPCWSTR kBotoes[1] = {L"OK"};
    static MESSAGEBOX_RESULT sResultado;
    static XOVERLAPPED sOv;
    DWORD r, inicio = GetTickCount(), fim = 0;
    Iso_Aviso(motivo, &kTitulo, &kTexto);
    for (;;) {
        dev->Clear(0, NULL, D3DCLEAR_TARGET, Falha_Cor(gCor), 1.0f, 0);
        dev->Present(NULL, NULL, NULL, NULL);
        ZeroMemory(&sOv, sizeof(sOv));
        r = XShowMessageBoxUI(XUSER_INDEX_ANY, kTitulo, kTexto, 1, kBotoes, 0, XMB_ERRORICON, &sResultado, &sOv);
        if (r != ERROR_ACCESS_DENIED || GetTickCount() - inicio >= 10000) {
            break;
        }
    }
    if (r != ERROR_IO_PENDING && r != ERROR_SUCCESS) {
        Diario_Escrever("recusa: a caixa do sistema não abriu (XShowMessageBoxUI devolveu %u): fica a tela preta",
                        (unsigned)r);
        return false;
    }
    Diario_Escrever("recusa: caixa do sistema aberta (motivo %d)", motivo);
    while (!XHasOverlappedIoCompleted(&sOv)) {
        dev->Clear(0, NULL, D3DCLEAR_TARGET, Falha_Cor(gCor), 1.0f, 0);
        dev->Present(NULL, NULL, NULL, NULL);
    }
    r = XGetOverlappedResult(&sOv, &fim, FALSE);
    Diario_Escrever("recusa: caixa fechada (resultado %u, botão %d); o jogo não começa, volta ao dashboard", (unsigned)r, (int)sResultado.dwButtonPressed);
    return true;
}

#include "saida360.h"

static D3DDevice *sTelaSaida;
static void Saida_Apresentar(void) {
    if (sGraficosParados && sTelaSaida->QueryThreadOwnership() != GetCurrentThreadId()) {
        if (sTelaSaida->QueryThreadOwnership() == 0) sTelaSaida->AcquireThreadOwnership();
        else sTelaSaida->SetThreadOwnership(GetCurrentThreadId());
        sTelaSaida->SetVerticalBlankCallback(NULL);
    }
    if (sTelaSaida->QueryThreadOwnership() == GetCurrentThreadId()) {
        sTelaSaida->Clear(0, NULL, D3DCLEAR_TARGET, Falha_Cor(gCor), 1.0f, 0);
        sTelaSaida->Present(NULL, NULL, NULL, NULL);
    }
}

/* XLaunchNewImage não volta: de uma thread nova, com a main parada esperando (pesquisa/01, CLAUDE.md) */
static bool sReiniciarTitulo;
static DWORD WINAPI VoltarAoDashboard(LPVOID arg) {
    (void)arg;
    XLaunchNewImage(sReiniciarTitulo ? "game:\\default.xex" : NULL, 0);
    return 0;
}

void __cdecl main() {
    IDirect3D9 *d3d;
    D3DPRESENT_PARAMETERS pp;
    D3DDevice *dev = NULL;
    HANDLE t, auxiliar;
    bool desmontado = false, liberarVideo = true, quedaMostrada = false, recusaJogoMostrada = false;
    static SaidaVideo video;
    int local;
    int motivo;
    bool gpu, recusada, saidaDireta = false, solto = false;

    gThreadPrincipal = GetCurrentThreadId();
    SetUnhandledExceptionFilter(AoMorrer);
    Ambiente_Carregar("game:\\environment.txt");
    Diario_Escrever("bt3xbx F2, jogo sem janela (" __DATE__ " " __TIME__ "), pilha da main perto de %08X",
                    (unsigned)(size_t)&local);
    QuedaTeste_Configurar(getenv("BT3_QUEDA_TESTE"), getenv("BT3_QUEDA_TESTE_THREAD"));
    Blocos_Iniciar360();
    Iso_Iniciar(); /* antes de qualquer thread: a ISO e a trava dela */
    motivo = Iso_Recusada();
    recusada = motivo != 0;

    if (!recusada) { /* recusada a ISO, nem as tabelas do disco: o jogo não começa */
        t = CreateThread(NULL, 256 * 1024, Preparar, NULL, CREATE_SUSPENDED, &gThreadJogo);
        ResumeThread(t);
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t);
    }
    t = NULL;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (d3d == NULL) {
        Diario_Descarregar();
        Saida_Finalizar(&video, 0);
        for (;;) Sleep(1000);
    }
    ZeroMemory(&pp, sizeof(pp));
    pp.BackBufferWidth = 1280;
    pp.BackBufferHeight = 720;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, NULL, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev))) {
        Diario_Escrever("ERRO: CreateDevice");
        Saida_Finalizar(&video, 0);
        for (;;) Sleep(1000);
    }

    /* BT3_GS=gpu: quem desenha é o jogo (gs_d3d.cpp pega o dispositivo no começo do desenho) */
#pragma warning(suppress : 4996) /* (o getenv é o de posix360.c, que lê o environment.txt, não o da CRT) */
    gpu = !recusada && getenv("BT3_GS") != NULL && strcmp(getenv("BT3_GS"), "gpu") == 0;
    gX360Dev = dev;
    sTelaSaida = dev;
    if (recusada) {
        gCor = 0xFF010101; /* preto (o exato não limpa no console, guia 1.3) */
        InterlockedExchange(&gTerminou, 1);
        if (motivo == ISO_ORIGINAL) {
            sReiniciarTitulo = IsoTela_Converter(dev, Iso_Pedida()) != 0;
            saidaDireta = true;
        } else {
            saidaDireta = MostrarRecusa(dev, motivo);
        }
    }
    /* Saves do PS2 em game:\import: a tela SAVE IMPORT, depois das conferências da ISO e antes de o jogo ler o cartão.
       Sem nenhum .psu solto não aparece nada (uma procura de arquivo). */
    if (!recusada && !gTerminou)
        ImportaTela_Executar(dev);
    if (gpu) {
        dev->Clear(0, NULL, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0);
        dev->Present(NULL, NULL, NULL, NULL);
        dev->ReleaseThreadOwnership();
        Diario_Escrever("BT3_GS=gpu: o jogo desenha");
    }

    /* o jogo no núcleo 1 (thread de hardware 2), sozinho; pilha de 16 MB como a build de PC de 64 bits */
    if (!gTerminou) {
        Som360_Iniciar(); /* (F6, etapa 3) com BT3_SOM=1 ou BT3_SOM_TESTE=1: o XAudio2 nas threads 4 e 5 e o vigia na 1 */
        Vn_Configurar(getenv("BT3_VU0_NATIVO"));
        Diario_Escrever("vu0: nativo %s", getenv("BT3_VU0_NATIVO") && strcmp(getenv("BT3_VU0_NATIVO"), "0") == 0 ? "desligado" : "ligado");
        /* (BT3_VU0_BLOCOS) as rotinas de matriz da VU0 numa chamada, sem as flags que ninguém lê; o _CONFERE calcula
           pelos dois caminhos e conta as divergências (vu0_nativo.h) */
        /* (14/11/2026) padrão 1 no 360: ausente = ligado, "0" desliga */
        Vn_ConfigurarBlocos(getenv("BT3_VU0_BLOCOS") ? getenv("BT3_VU0_BLOCOS") : "1", getenv("BT3_VU0_BLOCOS_CONFERE"));
        Diario_Escrever("vu0: blocos %s (%s)", gVnBlocos == 2 ? "em conferência (BT3_VU0_BLOCOS_CONFERE)" : gVnBlocos ? "ligados (BT3_VU0_BLOCOS)" : "desligados",
                        getenv("BT3_VU0_BLOCOS") ? "pelo environment.txt" : "por padrão");
        /* (BT3_VU0_DIRETO; padrão 1 no 360 desde 14/11/2026, "0" desliga) as distâncias das chamas da aura e o Mtx_MulVec4 sem as cópias entre as funções da
           VU0; o _CONFERE calcula pelos dois caminhos e conta as divergências (vu0_nativo.h) */
        Vn_ConfigurarDireto(getenv("BT3_VU0_DIRETO") ? getenv("BT3_VU0_DIRETO") : "1", getenv("BT3_VU0_DIRETO_CONFERE"));
        Diario_Escrever("vu0: direto %s (%s)", gVnDireto == 2 ? "em conferência (BT3_VU0_DIRETO_CONFERE)" : gVnDireto ? "ligado (BT3_VU0_DIRETO)" : "desligado",
                        getenv("BT3_VU0_DIRETO") ? "pelo environment.txt" : "por padrão");
        /* (BT3_VU0_DIRETO2; padrão 1 no 360 desde 14/11/2026, consolidado 7, "0" desliga) o que restava emulado nas chamas da aura (Vec3_Normalize, Vu0Cur_ProjectPoint, Vec3_Dot,
           Vec3_Cross, Vec3_Scale, Vec4_Scale, Vec4_Sub e as raízes do GetNodeFade) direto pela FPU; o _CONFERE calcula pelos dois
           caminhos e conta as divergências (vu0_nativo.h) */
        Vn_ConfigurarDireto2(getenv("BT3_VU0_DIRETO2") ? getenv("BT3_VU0_DIRETO2") : "1", getenv("BT3_VU0_DIRETO2_CONFERE"));
        gVnDireto2Estraga = gVnDireto2 == 2 && getenv("BT3_VU0_DIRETO2_ESTRAGA") && getenv("BT3_VU0_DIRETO2_ESTRAGA")[0] == '1';
        if (gVnDireto2Estraga) Diario_Escrever("vu0: direto2 com a conferência estragada de propósito (BT3_VU0_DIRETO2_ESTRAGA)");
        Diario_Escrever("vu0: direto2 %s (%s)", gVnDireto2 == 2 ? "em conferência (BT3_VU0_DIRETO2_CONFERE)" : gVnDireto2 ? "ligado (BT3_VU0_DIRETO2)" : "desligado",
                        getenv("BT3_VU0_DIRETO2") ? "pelo environment.txt" : "por padrão");
        /* (BT3_VU0_LUZ; padrão 1 no 360 desde 14/11/2026, consolidado 8, "0" desliga) o Mtx_MakeNormalLight lembrado pelas
           entradas, com o estado da VU0 que as instruções deixam; o _CONFERE aplica o registro numa cópia, roda as instruções e
           conta as divergências (vu0_nativo.h) */
        Vn_ConfigurarLuz(getenv("BT3_VU0_LUZ") ? getenv("BT3_VU0_LUZ") : "1", getenv("BT3_VU0_LUZ_CONFERE"));
        gVnLuzEstraga = gVnLuz == 2 && getenv("BT3_VU0_LUZ_ESTRAGA") && getenv("BT3_VU0_LUZ_ESTRAGA")[0] == '1';
        if (gVnLuzEstraga) Diario_Escrever("vu0: luz com a conferência estragada de propósito (BT3_VU0_LUZ_ESTRAGA)");
        Diario_Escrever("vu0: luz %s (%s)", gVnLuz == 2 ? "em conferência (BT3_VU0_LUZ_CONFERE)" : gVnLuz ? "ligada (BT3_VU0_LUZ)" : "desligada",
                        getenv("BT3_VU0_LUZ") ? "pelo environment.txt" : "por padrão");
        Amostra_Preparar();
        t = CreateThread(NULL, 16 * 1024 * 1024, Jogo, NULL, CREATE_SUSPENDED, &gThreadJogo);
        XSetThreadProcessor(t, 2);
        ResumeThread(t);
        Amostra_Comecar(t, gThreadJogo);
    }

    for (;;) {
        if (gTerminou && !desmontado) {
            Amostra_Parar();
            gPortStage = "shutdown threads";
            auxiliar = CreateThread(NULL, 256 * 1024, sQuedaTomada ? Saida_Graficos : Saida_Threads, t, 0, NULL);
            bool acabou = Saida_Aguardar(auxiliar, 15000, Saida_Apresentar) != 0;
            if (auxiliar != NULL) CloseHandle(auxiliar);
            desmontado = true;
            liberarVideo = acabou && sThreadsSeguras != 0;
            if (!liberarVideo) {
                /* Uma thread viva pode usar o D3D. Não tomar a posse nem liberar debaixo dela. */
                Diario_Escrever("saída: threads pendentes; segue direto ao dashboard sem retomar o D3D");
                break;
            }
        }
        if (saidaDireta) { /* a caixa da recusa fechou: direto ao dashboard */
            break;
        }
        if (gpu) {
            if (!gTerminou) {
                Sleep(50);
                if (gX360Log) Vigiar();
                continue;
            }
            /* Só depois dos handles sinalizados: nenhum produtor ainda pode usar o dispositivo. */
            if (dev->QueryThreadOwnership() == 0) {
                dev->AcquireThreadOwnership();
            } else if (dev->QueryThreadOwnership() != GetCurrentThreadId()) {
                Diario_Escrever("saída: dono %u terminou sem soltar D3D; posse recuperada após as esperas",
                                (unsigned)dev->QueryThreadOwnership());
                dev->SetThreadOwnership(GetCurrentThreadId());
            }
            /* (F5, etapa 8) a callback de vblank do gs_d3d.cpp sai com o GsD3d_Soltar; de uma thread que caiu sem soltar,
               sai aqui (ela só guarda o relógio e sinaliza um evento que nunca se fecha, mas não fica para o Release) */
            dev->SetVerticalBlankCallback(NULL);
            gpu = false;
        }
        if (sRecusaJogo != 0 && !recusaJogoMostrada) { /* o jogo pediu a caixa (complemento do BT4): threads já desmontadas */
            recusaJogoMostrada = true;
            if (MostrarRecusa(dev, (int)sRecusaJogo)) {
                saidaDireta = true;
                break;
            }
        }
        if (sQuedaTomada && !quedaMostrada) {
            quedaMostrada = true;
            if (sRelatorioThread != NULL) {
                Saida_Aguardar(sRelatorioThread, 3000, Saida_Apresentar);
                CloseHandle(sRelatorioThread);
                sRelatorioThread = NULL;
            }
            saidaDireta = Queda_Mostrar(Saida_Apresentar);
            if (saidaDireta) break;
        }
        if (gTerminou && !BT3_TESTE_FALHAS) {
            if (sQuedaTomada) {
                Falha_Registrar(5, sQueda.fase);
            }
            if (gCodigo != 0 || sQuedaTomada) Falha_Mostrar(Saida_Apresentar);
            break; /* mesmo se a UI do sistema recusar: nunca prende o público numa tela muda */
        }
        dev->Clear(0, NULL, D3DCLEAR_TARGET, Falha_Cor(gCor), 1.0f, 0);
        dev->Present(NULL, NULL, NULL, NULL);
        if (gTerminou) {
            bool apertou = false;
            for (DWORD porta = 0; porta < XUSER_MAX_COUNT; porta++) {
                XINPUT_STATE e;
                if (XInputGetState(porta, &e) == ERROR_SUCCESS && e.Gamepad.wButtons != 0) {
                    apertou = true;
                }
            }
            if (apertou && solto) { /* um botão apertado de novo: o A que fechou a caixa não conta (caixa que não abriu) */
                break;
            }
            solto = solto || !apertou;
        }
    }

    if (sRelatorioThread != NULL) {
        Saida_Aguardar(sRelatorioThread, 3000, liberarVideo ? Saida_Apresentar : NULL);
        CloseHandle(sRelatorioThread);
        sRelatorioThread = NULL;
    }
    if (sQuedaTomada) {
        auxiliar = CreateThread(NULL, 256 * 1024, Saida_Threads, t, 0, NULL);
        bool acabou = Saida_Aguardar(auxiliar, 15000, Saida_Apresentar) != 0;
        if (auxiliar != NULL) CloseHandle(auxiliar);
        liberarVideo = liberarVideo && acabou && sThreadsSeguras != 0;
    }
    gPortStage = "return to dashboard";
    Diario_Escrever("voltando ao dashboard");
    if (t != NULL && liberarVideo) CloseHandle(t);
    video.dev = dev;
    video.d3d = d3d;
    Saida_Finalizar(&video, liberarVideo);
    for (;;) {
        Sleep(1000);
    }
}
