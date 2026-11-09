/* A janela nativa para as recusas (ISO no boot e pacote de mods). Lógica comum, tirada da MostrarRecusa da main. */
#include <xtl.h>
#include "caixa_sistema.h"
#include "diario.h"
/* A caixa só aparece com a tela sendo apresentada, então quem chama apresenta enquanto ela está aberta (sem bloquear:
   a Guide congela o console se ninguém apresentar). O texto, os botões, o resultado e o XOVERLAPPED ficam fora da
   pilha: o sistema os usa depois da chamada voltar. Se outra tela do sistema estiver aberta (ERROR_ACCESS_DENIED),
   tenta de novo por 10 s; se mesmo assim não abrir, o log diz por quê. */
bool CaixaSistema_Recusa(D3DDevice *dev, const wchar_t *titulo, const wchar_t *texto, unsigned cor,
                         const char *rotulo, int detalhe) {
    static LPCWSTR kBotoes[1] = {L"OK"};
    static MESSAGEBOX_RESULT sResultado;
    static XOVERLAPPED sOv;
    DWORD r, inicio = GetTickCount(), fim = 0;
    for (;;) {
        dev->Clear(0, NULL, D3DCLEAR_TARGET, cor, 1.0f, 0);
        dev->Present(NULL, NULL, NULL, NULL);
        ZeroMemory(&sOv, sizeof(sOv));
        r = XShowMessageBoxUI(XUSER_INDEX_ANY, titulo, texto, 1, kBotoes, 0, XMB_ERRORICON, &sResultado, &sOv);
        if (r != ERROR_ACCESS_DENIED || GetTickCount() - inicio >= 10000) {
            break;
        }
    }
    if (r != ERROR_IO_PENDING && r != ERROR_SUCCESS) {
        Diario_Escrever("%s: a caixa do sistema não abriu (XShowMessageBoxUI devolveu %u): fica a tela preta", rotulo,
                        (unsigned)r);
        return false;
    }
    Diario_Escrever("%s: caixa do sistema aberta (motivo %d)", rotulo, detalhe);
    while (!XHasOverlappedIoCompleted(&sOv)) {
        dev->Clear(0, NULL, D3DCLEAR_TARGET, cor, 1.0f, 0);
        dev->Present(NULL, NULL, NULL, NULL);
    }
    r = XGetOverlappedResult(&sOv, &fim, FALSE);
    Diario_Escrever("%s: caixa fechada (resultado %u, botão %d); o jogo não começa, volta ao dashboard", rotulo,
                    (unsigned)r, (int)sResultado.dwButtonPressed);
    return true;
}
