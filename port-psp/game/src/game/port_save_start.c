/* port: what the start of the game wants of the menu for saving (tk/tk_save.c), whose program is only in memory while it is open (src/parts.h). There they are as well. */
#include "common.h"
#include "ffx/menu_tk_ext.h"

char *strcpy(char *to, const char *from);
char *strcat(char *to, const char *from);
int TOGetFFXLang(void);
void TkMcSetLoadFilePos(int port, int at);

void TkMenuClearLoadFilePosAll(void)
{
    TkMcSetLoadFilePos(0, -1);
    TkMcSetLoadFilePos(1, -1);
}

/* the beginning of the saves' names, by the game's number of the language */
static void begin_name(int language)
{
#if defined(FFX_TARGET_JP_INTL) || defined(FFX_MSG_LEGACY)
    const char *const names[] = { 0, g_MenuSaveProductSlus20312, g_MenuSaveProductSces50492, g_MenuSaveProductSces50491, g_MenuSaveProductSces50493, g_MenuSaveProductSces50494,
                                  g_MenuSaveProductSces50490 };
#else
    const char *const names[] = { 0, g_MenuSaveProductSlus20312, g_MenuSaveProductSces50490, g_MenuSaveProductSces50492, g_MenuSaveProductSces50491, g_MenuSaveProductSces50493,
                                  g_MenuSaveProductSces50494 };
#endif
    const char *name = language > 0 && language < 7 ? names[language] : 0;

#if !defined(FFX_TARGET_JP_INTL) && !defined(FFX_MSG_LEGACY)
    name = language == 17 ? g_MenuSaveProductSlpm65115 : language == 18 ? g_MenuSaveProductTestKr : name;
    if (name || language == 0 || language == 16)
#endif
        strcpy(g_MenuSaveFilePath, name ? name : g_MenuSaveProductSlps25088);
    strcat(g_MenuSaveFilePath, g_MenuSaveFileSuffixFmt);
    g_TkMenuSaveLoadLangSwapPending = 0;
}

#if defined(FFX_TARGET_JP_INTL) || defined(FFX_MSG_US)
void TOMenuMakeSaveFileName(int language) { begin_name(language); }
#else
void TOMenuMakeSaveFileName(void) { begin_name(TOGetFFXLang()); }
#endif
