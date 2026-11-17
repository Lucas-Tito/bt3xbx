#ifndef BT3_CAIXA_SISTEMA_H
#define BT3_CAIXA_SISTEMA_H
/* Recusa na janela nativa do sistema (um botão OK, ícone de erro), por cima de uma tela de cor fixa. Devolve true se
   a caixa abriu e fechou; false se não abriu (o chamador decide o recuo). O rótulo e o detalhe só entram no diário. */
bool CaixaSistema_Recusa(D3DDevice *dev, const wchar_t *titulo, const wchar_t *texto, unsigned cor,
                         const char *rotulo, int detalhe);
#endif
