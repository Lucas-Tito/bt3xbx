/* Textos públicos, compartilhados com a conferência local das caixas. */
#ifndef X360_ISO_AVISOS_H
#define X360_ISO_AVISOS_H
#include <wchar.h>
#include "iso360.h"
static const wchar_t *const ISO_CONV_HIBRIDO = L"Unsupported ISO detected. This ISO contains modified files that are not part of a verified profile. They will be loaded through the experimental compatibility path.";
#define ISO_LARGO_(s) L##s
#define ISO_LARGO(s) ISO_LARGO_(s)
/* Textos aprovados em 29/10/2026. Toda frase da instalação fica aqui. */
static const wchar_t *const ISO_CONV_TITULO = L"Convert ISO";
static const wchar_t *const ISO_CONV_PERGUNTA = L"Convert this BT3 USA based ISO for Xbox 360? Free space must exceed the ISO size, and your original will be kept.";
static const wchar_t *const ISO_CONV_SIM = L"Convert";
static const wchar_t *const ISO_CONV_NAO = L"Cancel";
static const wchar_t *const ISO_CONV_OK = L"OK";
static const wchar_t *const ISO_CONV_SUCESSO = L"ISO ready";
static const wchar_t *const ISO_CONV_PRONTA = L"Conversion complete. The game will restart.";
static const wchar_t *const ISO_CONV_ESPACO_TITULO = L"Not enough space";
static const wchar_t *const ISO_CONV_ESPACO = L"Free more space than the ISO size in the game drive and try again.";
static const wchar_t *const ISO_CONV_FALHA_TITULO = L"Conversion failed";
/* Telas dos mods. Os dois títulos são propostas pendentes de aprovação do Lucas; os dois textos são os já aprovados,
   sem a frase final "Press A to exit." (a recusa agora usa a janela do sistema, que tem o próprio botão OK). */
static const wchar_t *const MODS_T_TITULO = L"Load mods";
static const wchar_t *const MODS_RECUSA_TITULO = L"Cannot load mods";
static const wchar_t *const MODS_RECUSA_BASE = L"Mod package was made for a different base ISO.";
static const wchar_t *const MODS_RECUSA_VERIFICACAO = L"Mod files could not be verified. Check the package and storage.";
/* O aviso dos arquivos de mods soltos (OK e Cancel; só o destaque sai em vermelho). PROPOSTA, pendente da auditoria do
   mantenedor: troca a MOD_SOLTO_AVISO anterior, sem o "Press A to continue." que não vale com OK e Cancel. */
static const wchar_t *const MODS_SOLTOS_DESTAQUE = L"WARNING: unconverted mod files detected.";
static const wchar_t *const MODS_SOLTOS_MENSAGEM = L"This game is loading files that were not converted or verified for Xbox 360. Crashes, freezes and broken saves are likely. Do not report problems from this setup on the official bt3xbx repo.";
/* Propostas em uso para mods e partes, pendentes da revisão do Lucas. */
static const wchar_t *const ISO_CONV_ARQUIVO = L"Unsupported file: ";
static const wchar_t *const ISO_CONV_FALHA = L"This ISO contains unsupported or damaged data. Check your source ISO and storage, then try again.";
static const wchar_t *const ISO_CONV_DESTINO = L"Converted files already exist or temporary files could not be created. Keep your original and free the reserved output names.";
/* Proposta para revisão: a Latino excede o limite do arquivo de origem no console. */
static const wchar_t *const ISO_CONV_TAMANHO = L"This source ISO exceeds the console file size limit. Convert it with the PC converter (pc-converter folder), then copy all converted parts and bt3-x360.idx next to default.xex.";
static const char *const ISO_CONV_PROGRESSO[] = { "Checking ISO...", "Copying ISO...", "Converting ISO...", "Verifying ISO...", "Finishing..." };
static const char *const ISO_CONV_AGUARDE = "Please wait. Do not turn off the console.";
/* Tela de progresso em estilo de terminal (só maiúsculas: a fonte 5x7 do port não tem minúsculas).
   Aprovadas no console em 1/11/2026. A versão entra no %s do título. */
static const char *const ISO_CONV_T_TITULO = "BT3 X360 %s  ISO CONVERSION";
/* A conversão inteira levou 9 min 21 s no HD interno do console (1/11/2026); 15 dá folga para mídia lenta. */
static const char *const ISO_CONV_T_PRAZO = "THIS CAN TAKE UP TO 15 MINUTES.";
static const char *const ISO_CONV_T_AVISO = "DO NOT TURN OFF THE CONSOLE.";
static const char *const ISO_CONV_T_CONFERINDO = "CHECKING SOURCE ISO";
static const char *const ISO_CONV_T_COPIANDO = "COPYING GAME DATA";
/* Na ordem de IC_CAT_* (personagens, cenários, menus, batalha, sons). */
static const char *const ISO_CONV_T_CATEGORIAS[5] = {"CONVERTING CHARACTERS", "CONVERTING STAGES", "CONVERTING MENUS",
                                                     "CONVERTING BATTLE DATA", "CONVERTING SOUNDS"};
static const char *const ISO_CONV_T_VERIFICANDO = "VERIFYING CONVERTED ISO";
static const char *const ISO_CONV_T_DECORRIDO = "ELAPSED";
static const char *const ISO_CONV_T_OK = "OK";
static const char *const ISO_CONV_T_FALHOU = "FAILED";
/* Linha de ajuda da pergunta própria (substitui as caixas do sistema), aprovada no console em 1/11/2026. */
static const char *const ISO_CONV_T_AJUDA_DOIS = "A: SELECT    LEFT/RIGHT: CHOOSE    B: CANCEL";
static const char *const ISO_CONV_T_AJUDA_UM = "A: OK";
/* Tela SAVE IMPORT (importação de saves do PS2 pela pasta import): TODOS os textos abaixo estão pendentes de aprovação
   do mantenedor. Só maiúsculas (a fonte 5x7 não tem minúsculas). O %s do título é a versão. */
static const char *const ISO_IMP_T_TITULO = "BT3 X360 %s  SAVE IMPORT";
static const char *const ISO_IMP_T_ACHADOS = "FOUND IN IMPORT FOLDER:";
static const char *const ISO_IMP_T_AVISO = "IF YOU IMPORT, YOUR CURRENT SAVE GOES TO SAVES\\BACKUP.";
static const char *const ISO_IMP_T_IMPORTAR = "IMPORT";
static const char *const ISO_IMP_T_PULAR = "SKIP";
static const char *const ISO_IMP_T_AJUDA = "A: SELECT    UP/DOWN: FILE    LEFT/RIGHT: ACTION    B: SKIP";
static const char *const ISO_IMP_T_RECUSADO = "THIS FILE CANNOT BE IMPORTED. CHOOSE AN OK FILE OR SKIP.";
static const char *const ISO_IMP_T_OK = "OK";
static const char *const ISO_IMP_T_TRABALHANDO = "IMPORTING THE SAVE. DO NOT TURN OFF THE CONSOLE.";
static const char *const ISO_IMP_T_TRABALHANDO_TITULO = "IMPORTING";
static const char *const ISO_IMP_T_AJUDA_OK = "A: OK";
static const char *const ISO_IMP_T_FEITO_TITULO = "SAVE IMPORTED";
static const char *const ISO_IMP_T_FEITO = "THE SAVE WAS IMPORTED.";
static const char *const ISO_IMP_T_FEITO_BACKUP = "YOUR PREVIOUS SAVE IS IN SAVES\\BACKUP\\%03d.";
static const char *const ISO_IMP_T_FEITO_ARQUIVOS = "THE IMPORTED FILE WENT TO SAVES\\IMPORT\\DONE.";
static const char *const ISO_IMP_T_FALHA_TITULO = "IMPORT FAILED";
static const char *const ISO_IMP_T_PASSO = "STEP: %s";
static const char *const ISO_IMP_T_MOTIVO = "REASON: %s";
static const char *const ISO_IMP_T_SISTEMA = "SYSTEM CODE: %d";
static const char *const ISO_IMP_T_INTACTO = "YOUR CURRENT SAVE WAS NOT CHANGED.";
static const char *const ISO_IMP_T_RECOLOCADO = "YOUR PREVIOUS SAVE WAS PUT BACK.";
static const char *const ISO_IMP_T_NAO_RECOLOCADO = "YOUR PREVIOUS SAVE COULD NOT BE PUT BACK.";
static const char *const ISO_IMP_T_COPIA = "A COPY OF IT IS IN SAVES\\BACKUP\\%03d.";
static const char *const ISO_IMP_T_MOVER = "THE SAVE WAS IMPORTED, BUT %d FILE(S) COULD NOT BE MOVED.";
static const char *const ISO_IMP_T_MOVER_DE_NOVO = "THIS SCREEN MAY APPEAR AGAIN NEXT TIME.";
static const char *const ISO_IMP_T_PULAR_TITULO = "SKIPPED";
static const char *const ISO_IMP_T_PULAR_MOVER = "%d FILE(S) COULD NOT BE MOVED OUT OF SAVES\\IMPORT,";
static const char *const ISO_IMP_T_PULAR_DE_NOVO = "SO THIS SCREEN WILL APPEAR AGAIN NEXT TIME.";
static const char *const ISO_IMP_T_REMOVER = "TO STOP IT, REMOVE THEM FROM SAVES\\IMPORT.";
static const char *const ISO_IMP_T_FEITO_PULADOS = "%d FILE(S) NOT IMPORTED WENT TO SAVES\\IMPORT\\SKIPPED.";
static const char *const ISO_IMP_T_FEITO_RECUSADOS = "%d REFUSED FILE(S) WENT TO SAVES\\IMPORT\\FAILED.";
static void Iso_Aviso(int motivo, const wchar_t **titulo, const wchar_t **texto) {
    *titulo = L"Cannot read ISO";
    /* Textos da ausente e da ilegível revistos em 1/11/2026: sem citar o nome reservado da convertida,
       que levava quem tem só a original a dar a ela o nome bt3-x360.iso. */
    *texto = L"The ISO in the game folder is unreadable, incomplete or damaged.";
    if (motivo == ISO_ORIGINAL) {
        *titulo = L"ISO conversion required";
        *texto = L"Convert this BT3 USA based ISO with the PC converter (pc-converter folder). "
                 L"Copy all converted files to the root of the game folder, next to default.xex.";
    } else if (motivo == ISO_NAO_SUPORTADA) {
        *titulo = L"Unsupported game version";
        *texto = L"This ISO must use the BT3 USA SLUS-21678 executable and supported data formats. "
                 L"Use the PC converter (pc-converter folder). Copy all converted files to the root of the game folder, next to default.xex.";
    } else if (motivo == ISO_AUSENTE) {
        *titulo = L"ISO not found";
        *texto = L"No ISO in the game folder. Copy your source ISO or all converted files next to default.xex.";
    } else if (motivo == ISO_COMPLEMENTO_BT4) {
        /* Mesmo estilo das duas caixas acima: o que está errado, onde, e o que fazer. Proposta, a revisar pelo Lucas. */
        *titulo = L"Equipment save damaged";
        *texto = L"The file native-bt4-custom.bin in your saves folder is damaged. Restore a good copy or delete it, "
                 L"then start the game again.";
    }
}
#endif
