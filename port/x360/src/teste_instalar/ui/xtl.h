/* Simula a fila de apresentação e a UI assíncrona para testar o fluxo real. */
#ifndef TESTE_ISO_UI_XTL_H
#define TESTE_ISO_UI_XTL_H
#include <cstddef>
#include <cstring>
#include <cwchar>
#define WINAPI
#define FALSE 0
typedef unsigned DWORD;
typedef int LONG;
typedef void *LPVOID;
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID);
typedef const wchar_t *LPCWSTR;
struct TesteThread {
    LPTHREAD_START_ROUTINE fn;
    unsigned hw, espera, codigo;
};
typedef TesteThread *HANDLE;
struct D3DRECT {
    LONG x1, y1, x2, y2;
};
#define D3DCLEAR_TARGET 1
#define XUSER_INDEX_ANY 255
#define ERROR_SUCCESS 0
#define ERROR_ACCESS_DENIED 5
#define ERROR_IO_PENDING 997
#define CREATE_SUSPENDED 4
#define WAIT_TIMEOUT 258
struct MESSAGEBOX_RESULT {
    DWORD dwButtonPressed;
};
struct XOVERLAPPED {
    unsigned espera;
};
extern unsigned gApresentados, gCriadas, gConvertidas, gLimpas;
extern int gLimpar, gConverter, gThreadFalha;
void TesteExigir(bool ok, const char *msg);
/* As cores por linha de texto (linha = (y-90)/32, a grade da tela própria) no quadro em desenho e no último apresentado.
   Bit 0: TELA_TEXTO (0xffc0c0c0); bit 1: TELA_FALHA, o vermelho (0xffd04040); bit 2: qualquer outra cor. */
#define TESTE_LINHAS 32
struct TesteQuadro {
    unsigned char cor[TESTE_LINHAS];
};
inline TesteQuadro &TesteDesenhando() {static TesteQuadro q;return q;}
inline TesteQuadro &TesteApresentado() {static TesteQuadro q;return q;}
inline unsigned &TesteVermelhasAcumulado() {static unsigned m;return m;} /* linhas já desenhadas em vermelho, em qualquer quadro */
inline unsigned &TesteQuadrosApresentados() {static unsigned n;return n;}
struct D3DDevice {
    unsigned desenho;
    D3DDevice() : desenho(0) {}
    void Clear(unsigned n, const D3DRECT *r, unsigned, unsigned cor, float, unsigned) {
        TesteExigir(n == 0 || (n == 1 && r && r->x1 >= 0 && r->x2 <= 1280 && r->y1 >= 0 && r->y2 <= 720 &&
                               r->x1 <= r->x2 && r->y1 <= r->y2),
                    "retângulo inválido");
        if (!n)
            std::memset(&TesteDesenhando(), 0, sizeof(TesteQuadro));
        else {
            int linha = (r->y1 - 90) / 32;
            if (linha >= 0 && linha < TESTE_LINHAS && cor == 0xffd04040u)
                TesteVermelhasAcumulado() |= 1u << linha;
            if (linha >= 0 && linha < TESTE_LINHAS)
                TesteDesenhando().cor[linha] |= cor == 0xffc0c0c0u ? 1 : cor == 0xffd04040u ? 2 : 4;
        }
        if (!n)
            desenho = 0;
        else {
            desenho = desenho * 33U + (unsigned)r->x1;
            desenho = desenho * 33U + (unsigned)r->x2;
            desenho = desenho * 33U + (unsigned)r->y1;
            desenho = desenho * 33U + (unsigned)r->y2;
        }
    }
    void Present(void *, void *, void *, void *) {
        gApresentados++;
        TesteApresentado() = TesteDesenhando();
        TesteQuadrosApresentados()++;
    }
};
inline DWORD GetTickCount() {
    static DWORD t;
    return t += 100;
}
inline HANDLE CreateThread(void *, unsigned, LPTHREAD_START_ROUTINE fn, void *, unsigned flags, void *) {
    TesteExigir(flags == CREATE_SUSPENDED, "thread iniciou antes da afinidade");
    if (gThreadFalha)
        return NULL;
    TesteThread *t = new TesteThread;
    t->fn = fn;
    t->hw = 99;
    t->espera = 0;
    t->codigo = 0;
    gCriadas++;
    return t;
}
inline void XSetThreadProcessor(HANDLE t, DWORD hw) {
    t->hw = hw;
}
inline void ResumeThread(HANDLE t) {
    TesteExigir(t->hw == 2, "conversão fora da thread de hardware 2");
}
inline DWORD WaitForSingleObject(HANDLE t, unsigned ms) {
    TesteExigir(ms == 0, "thread que apresenta fez espera bloqueante");
    if (t->espera++ < 3)
        return WAIT_TIMEOUT;
    t->codigo = t->fn(NULL);
    return 0;
}
inline void GetExitCodeThread(HANDLE t, DWORD *codigo) {
    *codigo = t->codigo;
}
inline void CloseHandle(HANDLE t) {
    delete t;
}
inline void ZeroMemory(void *p, std::size_t n) {
    std::memset(p, 0, n);
}
/* A tela própria não usa a caixa do sistema: qualquer chamada reprova o teste, salvo quando o caso a permite
   (as recusas de mods, que usam a janela nativa). Com a permissão, a chamada é registrada e a caixa "fecha" depois de
   alguns quadros. Ponteiros de botões, resultado e XOVERLAPPED têm de estar fora da pilha de quem chama. */
#define XMB_ERRORICON 2
typedef int BOOL;
struct TesteCaixaReg {
    unsigned chamadas, botoes, icone;
    wchar_t titulo[96], texto[256], botao0[16];
};
inline TesteCaixaReg &TesteCaixa() {static TesteCaixaReg r;return r;}
inline int &TestePermiteCaixa() {static int n;return n;}
inline DWORD XShowMessageBoxUI(unsigned usuario, const wchar_t *titulo, const wchar_t *msg, unsigned n, LPCWSTR *botoes,
                               unsigned padrao, unsigned icone, MESSAGEBOX_RESULT *res, XOVERLAPPED *ov) {
    char aqui;
    TesteExigir(TestePermiteCaixa(), "XShowMessageBoxUI chamada: a pergunta tem de ser própria");
    TesteExigir(usuario == XUSER_INDEX_ANY && padrao == 0, "caixa do sistema com usuário ou padrão errado");
    TesteExigir(n == 1 && botoes && botoes[0], "caixa do sistema sem um botão OK");
    const void *ps[6] = {titulo, msg, botoes, ov, res, botoes[0]};
    for (int i = 0; i < 6; i++) {
        unsigned long d = (unsigned long)ps[i] - (unsigned long)&aqui;
        TesteExigir(d + 65536UL > 131072UL, "dado da caixa do sistema na pilha");
    }
    TesteCaixaReg &r = TesteCaixa();
    r.chamadas++;
    r.botoes = n;
    r.icone = icone;
    std::wcsncpy(r.titulo, titulo, 95);
    std::wcsncpy(r.texto, msg, 255);
    std::wcsncpy(r.botao0, botoes[0], 15);
    res->dwButtonPressed = 0;
    ov->espera = 0;
    return ERROR_IO_PENDING;
}
inline BOOL XHasOverlappedIoCompleted(XOVERLAPPED *ov) {return ov->espera++ >= 3;}
inline DWORD XGetOverlappedResult(XOVERLAPPED *, DWORD *fim, BOOL) {*fim = 0;return ERROR_SUCCESS;}
/* O controle simulado: o roteiro tem um caractere por quadro (uma leitura da porta gPorta por quadro).
   '.' solto, 'A', 'B', 'L', 'R', 'U' e 'D' do d-pad, 'l', 'r', 'u' e 'd' analógico esquerdo forte, 'w' analógico fraco.
   Depois do fim do roteiro tudo fica solto. As outras portas estão desconectadas. */
typedef unsigned short WORD;
#define XUSER_MAX_COUNT 4
#define ERROR_DEVICE_NOT_CONNECTED 1167
#define XINPUT_GAMEPAD_DPAD_UP 1
#define XINPUT_GAMEPAD_DPAD_DOWN 2
#define XINPUT_GAMEPAD_DPAD_LEFT 4
#define XINPUT_GAMEPAD_DPAD_RIGHT 8
#define XINPUT_GAMEPAD_A 0x1000
#define XINPUT_GAMEPAD_B 0x2000
struct XINPUT_GAMEPAD {
    WORD wButtons;
    short sThumbLX;
    short sThumbLY;
};
struct XINPUT_STATE {
    XINPUT_GAMEPAD Gamepad;
};
extern const char *gRoteiro;
extern unsigned gLidos, gPorta;
inline DWORD XInputGetState(DWORD porta, XINPUT_STATE *e) {
    char c;
    if (porta != gPorta)
        return ERROR_DEVICE_NOT_CONNECTED;
    TesteExigir(gLidos < 100000, "pergunta não fechou");
    c = gLidos < std::strlen(gRoteiro) ? gRoteiro[gLidos] : '.';
    gLidos++;
    e->Gamepad.wButtons = c == 'A' ? XINPUT_GAMEPAD_A : c == 'B' ? XINPUT_GAMEPAD_B
                        : c == 'U' ? XINPUT_GAMEPAD_DPAD_UP : c == 'D' ? XINPUT_GAMEPAD_DPAD_DOWN
                        : c == 'L' ? XINPUT_GAMEPAD_DPAD_LEFT : c == 'R' ? XINPUT_GAMEPAD_DPAD_RIGHT : 0;
    e->Gamepad.sThumbLX = c == 'l' ? -20000 : c == 'r' ? 20000 : c == 'w' ? -10000 : 0;
    e->Gamepad.sThumbLY = c == 'u' ? 20000 : c == 'd' ? -20000 : 0;
    return ERROR_SUCCESS;
}
#endif
