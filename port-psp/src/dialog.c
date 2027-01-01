/* See dialog.h. No PS2 counterpart. The system loads its dialogs to the 4 MB that it keeps for itself, not to the program's memory. */
#include "dialog.h"
#include "gfx.h"
#include "host.h"
#include "launcher.h"
#include "lent.h"
#include "picture.h"
#include "savedata.h"
#include "snd.h"
#include <malloc.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspkernel.h>
#include <psputility.h>
#include <psputility_osk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NOTHING, KEYBOARD, SAVEDATA };
volatile int dialog_open;
static int s_kind, s_closing, s_over; /* s_over: closed, the answer was not fetched yet */
static uint32_t s_blank;
static SceUtilityOskParams s_osk;
static SceUtilitySavedataParam s_save __attribute__((aligned(64)));

static void base(pspUtilityDialogCommon *b, int size)
{
    memset(b, 0, size);
    b->size = size;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &b->language);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_UNKNOWN, &b->buttonSwap); /* which button confirms */
    b->soundThread = 0x13; /* after the port's sound and clock (0x12), before all threads of the game (0x18) */
    b->graphicsThread = 0x14;
    b->fontThread = 0x15;
    b->accessThread = 0x16;
}

/* the system's dialogs find the Media Engine as they know it, with the firmware's program */
static int s_sound;

static void engine(int free)
{
    if (free) {
        s_sound = snd_on_second_cpu();
        snd_second_cpu(0);
    } else if (s_sound) {
        snd_second_cpu(1);
    }
}

static int start(int kind) { return kind == KEYBOARD ? sceUtilityOskInitStart(&s_osk) : sceUtilitySavedataInitStart(&s_save); }

/* A PSP-1000: the dialog needs the memory that the renderer works in (lent.h). It opens when the game's picture is complete, and the game stands still
 * behind it. If it cannot be opened, the game's own window and list are used from then on. */
static int s_refused;

static int opened(int kind)
{
    const int later = host_small(), r = later ? -s_refused : start(kind);

    if (r < 0) {
        engine(0);
        host_log("dialog %d: %08x\n", kind, r);
        return 0;
    }
    s_kind = kind;
    s_closing = s_over = 0;
    s_blank = sceDisplayGetVcount();
    dialog_open = 1;
    return 1;
}

static void update(void)
{
    uint32_t now = sceDisplayGetVcount(), passed = now - s_blank;

    s_blank = now;
    passed = passed < 1 ? 1 : passed > 4 ? 4 : passed;
    if (s_kind == KEYBOARD) {
        sceUtilityOskUpdate(passed);
    } else {
        sceUtilitySavedataUpdate(passed);
    }
}

static void step(void (*over)(void (*draw)(void)))
{
    int status = s_kind == KEYBOARD ? sceUtilityOskGetStatus() : sceUtilitySavedataGetStatus();

    if (status == PSP_UTILITY_DIALOG_VISIBLE) {
        over(update);
    } else if (status == PSP_UTILITY_DIALOG_QUIT && !s_closing) {
        s_closing = 1;
        if (s_kind == KEYBOARD) {
            sceUtilityOskShutdownStart();
        } else {
            sceUtilitySavedataShutdownStart();
        }
    } else if (status == PSP_UTILITY_DIALOG_NONE || status < 0) {
        s_over = 1;
        dialog_open = 0;
        engine(0);
        pad_flush();
    }
}

static int s_drawn;

static void nothing(void) {}

static void gfx_alone_draw(void (*draw)(void))
{
    s_drawn = 1;
    gfx_alone_step(draw);
}

static void alone(void)
{
    int r;

    launcher_page(1);
    lent_rest(1);
    lent_back(1);
    gfx_alone_begin();
    r = start(s_kind);
    if (r < 0) {
        host_log("dialog %d: %08x\n", s_kind, r);
        s_refused = 1;
        *(s_kind == KEYBOARD ? &s_osk.base.result : &s_save.base.result) = r;
        s_over = 1;
        dialog_open = 0;
        engine(0);
    }
    s_blank = sceDisplayGetVcount();
    while (dialog_open) {
        s_drawn = 0;
        step(gfx_alone_draw);
        if (!s_drawn) {
            gfx_alone_step(nothing);
        }
    }
    gfx_alone_end();
    lent_back(0);
    lent_rest(0);
    launcher_page(0);
}

void dialog_draw(void)
{
    if (!dialog_open) {
        return;
    }
    if (host_small()) {
        alone();
    } else {
        step(gfx_over);
    }
}

/* ---------------------------------------------------------------- the game's characters */

/* 0x30 ... of the western discs; the last ones, which no text has, are left out */
static const uint16_t s_letters[] = u"0123456789 !\u201d#$%&\u2019()*+,-./:;<=>?ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_\u2018abcdefghijklmnopqrstuvwxyz{|}~"
    u"\u00b7\u3010\u3011\u266a\u2665 \u201c\u201d\u2014 \u00a1\u2191\u2193\u2190\u2192\u00a8\u00ab\u00ba \u00bb\u00bf\u00c0\u00c1\u00c2\u00c4\u00c7"
    u"\u00c8\u00c9\u00ca\u00cb\u00cc\u00cd\u00ce\u00cf\u00d1\u00d2\u00d3\u00d4\u00d6\u00d9\u00da\u00db\u00dc\u00df"
    u"\u00e0\u00e1\u00e2\u00e4\u00e7\u00e8\u00e9\u00ea\u00eb\u00ec\u00ed\u00ee\u00ef\u00f1\u00f2\u00f3\u00f4\u00f6\u00f9\u00fa\u00fb\u00fc";

/* as a keyboard has it: the font's quotation marks are the plain ones */
static int plain(int c) { return c == 0x2019 ? '\'' : c == 0x2018 ? '`' : c == 0x201D || c == 0x201C ? '"' : c; }

static int letter(int code)
{
    code -= 0x30;
    return code >= 0 && code < (int)(sizeof s_letters / 2) - 1 ? plain(s_letters[code]) : 0;
}

/* control codes and characters of the second font are left out */
static int to_letters(uint16_t *out, const uint8_t *text, int room)
{
    int n = 0, c;

    while ((c = *text++) != 0 && n < room - 1) {
        if (c >= 6 && c < 0x30) {
            if (!*text++) {
                break;
            }
        } else if (letter(c)) {
            out[n++] = letter(c);
        } else if (c == 3) {
            out[n++] = ' '; /* a new line */
        }
    }
    out[n] = 0;
    return n;
}

int dialog_letters(char *out, const uint8_t *text, int room)
{
    uint16_t wide[128];
    int i, n = 0;

    to_letters(wide, text, 128);
    for (i = 0; wide[i] && n + 4 <= room; i++) {
        int c = wide[i];

        if (c < 0x80) {
            out[n++] = c;
        } else if (c < 0x800) {
            out[n++] = 0xC0 | c >> 6;
            out[n++] = 0x80 | (c & 63);
        } else {
            out[n++] = 0xE0 | c >> 12;
            out[n++] = 0x80 | (c >> 6 & 63);
            out[n++] = 0x80 | (c & 63);
        }
    }
    out[n] = 0;
    return n;
}

/* ---------------------------------------------------------------- the keyboard */

#define LONGEST 31
int dialog_names = 1;
static SceUtilityOskData s_field;
static uint16_t s_title[128], s_before[LONGEST + 1], s_in[LONGEST + 1], s_out[LONGEST + 2];
static uint8_t s_allowed[256];
static int s_most, s_empty;

static int keyboard(const uint16_t *title)
{
    int i, kinds = 0;

    for (i = 0; i < 256; i++) {
        int c = s_allowed[i] ? letter(i) : 0;

        kinds |= !c || c == ' ' ? 0 : c >= '0' && c <= '9' ? PSP_UTILITY_OSK_INPUTTYPE_LATIN_DIGIT
               : (c >= 'a' && c <= 'z') || c >= 0xDF ? PSP_UTILITY_OSK_INPUTTYPE_LATIN_LOWERCASE
               : (c >= 'A' && c <= 'Z') || c >= 0xC0 ? PSP_UTILITY_OSK_INPUTTYPE_LATIN_UPPERCASE : PSP_UTILITY_OSK_INPUTTYPE_LATIN_SYMBOL;
    }
    memset(&s_field, 0, sizeof s_field);
    memset(s_out, 0, sizeof s_out);
    s_field.inputtype = kinds;
    s_field.lines = 1;
    s_field.desc = (unsigned short *)title;
    s_field.intext = s_in;
    s_field.outtext = s_out;
    s_field.outtextlength = s_most + 1;
    s_field.outtextlimit = s_most;
    base(&s_osk.base, sizeof s_osk);
    s_osk.datacount = 1;
    s_osk.data = &s_field;
    engine(1);
    gfx_lod_drop();
    return opened(KEYBOARD);
}

int dialog_name(const uint8_t *allowed, const uint8_t *text, int most, int empty, const uint8_t *title)
{
    if (dialog_open || s_over) {
        return 0;
    }
    memcpy(s_allowed, allowed, sizeof s_allowed);
    s_most = most < LONGEST ? most : LONGEST;
    s_empty = empty;
    to_letters(s_in, text, s_most + 1);
    memcpy(s_before, s_in, sizeof s_before);
    to_letters(s_title, title, 128);
    return keyboard(s_title);
}

/* The system's keyboard cannot be limited to single characters. What the game does not have is taken out, and the keyboard comes again. */
int dialog_name_done(uint8_t *text)
{
    static const uint16_t no[] = u"Not possible here: ";
    static uint16_t message[64];
    const uint16_t *from = s_field.result == PSP_UTILITY_OSK_RESULT_UNCHANGED ? s_in : s_out;
    int i, code, n = 0, bad = sizeof no / 2 - 1;

    if (dialog_open) {
        return 0;
    }
    s_over = 0;
    if (s_osk.base.result || s_field.result == PSP_UTILITY_OSK_RESULT_CANCELLED) {
        return -1;
    }
    memcpy(message, no, sizeof no);
    for (i = 0; i < LONGEST && from[i]; i++) {
        for (code = 0x30; code < 256 && !(s_allowed[code] && letter(code) == plain(from[i])); code++) {
        }
        if (code == 256) {
            message[bad++] = from[i];
        } else if (n < s_most) {
            text[n] = code;
            s_in[n++] = plain(from[i]);
        }
    }
    text[n] = s_in[n] = message[bad] = 0;
    if (bad == sizeof no / 2 - 1 && (n || s_empty)) {
        return 1;
    }
    if (!n) {
        memcpy(s_in, s_before, sizeof s_in);
    }
    return keyboard(bad > (int)(sizeof no / 2) - 1 ? message : s_title) ? 0 : -1;
}

/* ---------------------------------------------------------------- saves */

static PspUtilitySavedataListSaveNewData s_new;
static void *s_loaded;

/* ICON0.PNG, or the program's own from its EBOOT.PBP. The file has to live as long as the dialog */
static const void *icon_file(const char *icon, int *size)
{
    char path[320];
    uint32_t header[5] = { 0 };
    int fd = icon ? host_open(icon, 0) : -1;

    if (fd >= 0) {
        *size = (int)host_size(fd);
    } else {
        snprintf(path, sizeof path, "%sEBOOT.PBP", host_dir());
        fd = host_open(path, 0);
        if (fd < 0) {
            return NULL;
        }
        *size = host_pread(fd, 0, header, sizeof header) == sizeof header && header[0] == 0x50425000 ? (int)(header[4] - header[3]) : 0;
    }
    s_loaded = *size > 0 ? memalign(64, *size) : NULL;
    if (s_loaded && host_pread(fd, header[3], s_loaded, *size) != *size) {
        free(s_loaded);
        s_loaded = NULL;
    }
    host_close(fd);
    return s_loaded;
}

int dialog_save(DialogSave *d)
{
    const void *icon;
    int r, size;

    if (dialog_open || s_over) {
        return 0;
    }
    base(&s_save.base, sizeof s_save);
    s_save.mode = d->kind == DIALOG_LOAD ? PSP_UTILITY_SAVEDATA_LISTLOAD : d->kind == DIALOG_SAVE ? PSP_UTILITY_SAVEDATA_LISTSAVE
                : d->kind == DIALOG_READ ? SCE_UTILITY_SAVEDATA_READDATASECURE : SCE_UTILITY_SAVEDATA_MAKEDATASECURE;
    s_save.overwrite = 1;
    s_save.focus = d->kind == DIALOG_SAVE && (d->fresh || !d->names[1][0]) ? PSP_UTILITY_SAVEDATA_FOCUS_FIRSTEMPTY : PSP_UTILITY_SAVEDATA_FOCUS_LATEST;
    strcpy(s_save.gameName, "OPSP00001");
    strcpy(s_save.saveName, d->names[0]);
    s_save.saveNameList = d->names;
    strcpy(s_save.fileName, DIALOG_FILE);
    memcpy(s_save.key, "OpenSpiraPSPSave", 16);
    s_save.dataBuf = d->data;
    s_save.dataBufSize = (d->size + 15) & ~15; /* encrypted it is a multiple of 16, and so it comes back */
    s_save.dataSize = d->size;
    if (d->kind == DIALOG_SAVE || d->kind == DIALOG_MAKE) {
        strcpy(s_save.sfoParam.title, SAVE_TITLE);
        strcpy(s_save.sfoParam.savedataTitle, d->title);
        strcpy(s_save.sfoParam.detail, d->detail);
        s_save.sfoParam.parentalLevel = 1;
        icon = d->kind == DIALOG_SAVE ? picture_icon(&size) : NULL;
        icon = icon ? icon : icon_file(d->kind == DIALOG_MAKE ? d->icon : NULL, &size);
        if (icon) {
            s_save.icon0FileData.buf = s_new.icon0.buf = (void *)icon;
            s_save.icon0FileData.bufSize = s_save.icon0FileData.size = s_new.icon0.bufSize = s_new.icon0.size = size;
        }
        s_new.title = "New save";
        s_save.newData = &s_new;
    }
    sceKernelDcacheWritebackInvalidateAll();
    engine(1);
    gfx_lod_drop();
    r = opened(SAVEDATA);
    if (!r) {
        free(s_loaded);
        s_loaded = NULL;
    }
    return r;
}

int dialog_save_done(char *name)
{
    if (dialog_open) {
        return 0;
    }
    s_over = 0;
    free(s_loaded);
    s_loaded = NULL;
    host_log("dialog: savedata %.20s, result %08x\n", s_save.saveName, s_save.base.result);
    memcpy(name, s_save.saveName, 20);
    return s_save.base.result == 0 ? 1 : s_save.base.result == 1 ? -1 : -2;
}
