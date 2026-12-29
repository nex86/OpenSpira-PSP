/* The name window and the save screen with the PSP's own dialogs (port, see src/dialog.h and src/savedata.h). */
#include "common.h"
#include "ffx/globals.h"
#include "ffx/menu_aeon.h"
#include "ffx/port_keys.h"
#include "ffx/menu_caption.h"
#include "ffx/menu_tk_ui_ext.h"
#include "ffx/particle_entry.h"
#include "ffx/menu_tk_ext.h"
#include "ffx/particle_tables.h"
#include "ffx/tk_sprite.h"

extern int dialog_names;
int dialog_name(const u8 *allowed, const u8 *text, int most, int empty, const u8 *title);
int dialog_name_done(u8 *text);
int dialog_letters(char *out, const u8 *text, int room);
extern char port_save_place[]; /* src/savedata.h */

extern s32 g_TkMenuNameEntryChrId;
extern u8 *g_TkMenuNameEntryHelp;
extern u16 g_TkMenuNameEntryKeysIntl[];
extern Flag4 g_TkMenuNameEntryChars[];
U4Id4 *MenuNameEntry_GetCharInfo(void);
int MenuSave_PackSave(SaveFile *file, SaveData *src, int slot);

static int s_open;

int port_name_dialog(void) { return dialog_names && port_language() != LANGUAGE_JAPANESE; } /* not for the Japanese characters */

int port_name_open(void) { return s_open; }

/* The window waits for a name: 0 = the player types it into the window, 1 = the keyboard is open, 2 = confirmed, 3 = left as it was */
int port_name(void)
{
    u8 name[32];
    int i, r;

    if (!port_name_dialog()) {
        return 0;
    }
    if (!s_open) {
        u8 allowed[256] = { 0 };
        u16 *keys = g_TkMenuNameEntryKeysIntl;

        while (*keys != 0) { /* the window's keys: a text for each five */
            u8 *text = TOMenuGetNameMes(*keys++);

            while (*text != 0) {
                if (*text >= 6 && *text < 0x30) {
                    text++;
                } else {
                    allowed[*text] = 1;
                }
                text++;
            }
        }
        for (i = 0; i < 31 && g_TkMenuNameEntryChars[i].on != 0; i++) {
            name[i] = g_TkMenuNameEntryChars[i].on;
        }
        name[i] = 0;
        s_open = dialog_name(allowed, name, MenuNameEntry_GetCharInfo()->maxLength, g_TkMenuNameEntryChrId < 0, g_TkMenuNameEntryHelp);
        return s_open;
    }
    r = dialog_name_done(name);
    if (r == 0) {
        return 1;
    }
    s_open = 0;
    if (r < 0) {
        return 3;
    }
    MenuNameEntry_ParseName(name);
    return 2;
}

/* A save of another release: the layout is the same. The International version's English is a language of its own that a PAL disc has no texts
 * for, and the Japanese and Korean ones have names in other letters. */
void port_save_adapt(SaveData *save)
{
    extern int mc_regions;
    void *file;
    u8 *texts;
    int i;

    save->menu.options.flags &= ~(1 << SAVE_OPTION_ENGLISH | 1 << SAVE_OPTION_HIRAGANA);
    if (TOGetFFXLang() == 0) {
        save->menu.options.flags |= port_english << SAVE_OPTION_ENGLISH;
    }
    if (!mc_regions || TOGetFFXLang() == 0 || strcmp((char *)save->names[1], (char *)TOMenuGetNameMes(g_TkMenuNameEntryCharInfoIntl[1].id)) == 0) {
        return; /* no player can change Yuna's */
    }
    /* those of a new game (MsSaveInit). The table of the name window has Tidus for each of the party, for nobody else gets a name there. */
    file = user_malloc(GetCD()->f14(1), 5, "names", -1);
    if (file == 0) {
        return;
    }
    GetCD()->readFile(1, file, 0, 0);
    GetCD()->f8(0);
    for (i = 0; i < 18; i++) {
        PartySlot *slot = MsGetExcelData(i, file, &texts);

        memset(save->names[i], 0, sizeof save->names[i]);
        strncpy((char *)save->names[i], (char *)texts + slot->nameOffset, sizeof save->names[i] - 1);
    }
    user_free(file, 5);
}

void port_save_pack(void *file)
{
    TOPlayerListInit(0); /* the party for the summary: as each menu does it when it opens, but the autosave comes without one */
    MenuSave_PackSave(file, TkGetSaveEventAddress(), 0);
}

/* What the game writes to a memory card for its browser (number, time and place, MenuSave_DicText) and shows in its own list (gil and party) */
void port_save_text(const void *file, int number, char *title, char *detail)
{
    const SaveSummary *s = file;
    int language = TOGetFFXLang() == 0, i, n; /* the English names of the places from the International disc: the PSP's own menu knows no Japanese ones */
    u32 minutes = (u32)s->seconds / 60;
    char place[60] = "";

    if (g_TOMacroDic[language] != 0) { /* not yet while the program starts */
        u16 *places = MacroDic_SaveDicSection(language); /* two offsets for each name */

        dialog_letters(place, (u8 *)places + places[s->area * 2 + 1], sizeof place - 1);
    } else {
        strncpy(place, port_save_place, sizeof place - 1);
    }
    n = number < 0 ? sprintf(title, "[Autosave] ") : number ? sprintf(title, "[%02d] ", number) : 0;
    sprintf(title + n, "%s%s%u:%02u", place, place[0] != 0 ? "  " : "", minutes / 60, minutes % 60);
    n = place[0] != 0 ? sprintf(detail, "Place: %s\n", place) : 0;
    n += sprintf(detail + n, "Time: %u:%02u\nGil: %d\nParty: ", minutes / 60, minutes % 60, s->gil);
    for (i = 0; i < 7 && s->party[i] < 18; i++) {
        /* where the running game has the name, in this save */
        u32 at = (u32)((u8 *)MsGetSaveChrName(s->party[i]) - (u8 *)TkGetSaveEventAddress());
        u8 *name = at < sizeof(SaveData) - 32 ? (u8 *)&((SaveFile *)file)->body + at : TOGetSaveChrName(s->party[i]);

        n += sprintf(detail + n, i ? ", " : "");
        n += dialog_letters(detail + n, name, 24);
    }
}
