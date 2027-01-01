/* The game's texts name the PlayStation 2 and its memory card: here they name the PSP and its Memory Stick (port). The discs stay as they are,
 * a text is changed when the game asks for it: messages of the save screen, of the first screen and of the spheres for Al Bhed dictionaries.
 * tests/words_test.py prints all of them. */
#include "common.h"
#include "ffx/port_keys.h"

extern u8 g_TOSjisConvTable[]; /* from the disc: the letter of each code in Shift-JIS */

/* The PSP has one stick: Lulu's overdrive takes it, or the button X (patches.py, to_218A78.c). */

/* '|' is the end of a line; letters beyond ASCII are in the game's own code: BD ae, CB oe, CF ue, DF the sign (R). The first that fits counts. */
static const char *const s_words[][2] = {
    /* English, on both discs */
    { "remove/insert memory cards (8MB)|(for PlayStation\xDF" "2) or controllers.|Do not open disc tray.", "remove the Memory Stick (for PSP)|or switch off the PSP." },
    { "remove/insert memory card (8MB)|(for PlayStation\xDF" "2) or controllers.|Do not open disc tray.", "remove the Memory Stick (for PSP)|or switch off the PSP." },
    { "memory cards (8MB)", "Memory Sticks" },
    { "memory card (8MB)", "Memory Stick" },
    { "Memory card (8MB)", "Memory Stick" },
    /* German: the card is a "she", the stick a "he" */
    { "Bitte Memory Card (8MB) (f\xCFr PlayStation\xDF" "2)|in den MEMORY CARD-Steckpl\xBDtzen, sowie|Controller, nicht entfernen bzw. hineinstecken|"
      "und die DVD/CD-Lade geschlossen halten", "Bitte den Memory Stick (f\xCFr PSP) nicht|entfernen und die PSP nicht ausschalten" },
    { "Formatierung der Memory Card (8MB)", "Formatierung des Memory Sticks" },
    { "Zustand der Memory Card (8MB)", "Zustand des Memory Sticks" },
    { "auf der|Memory Card (8MB)", "auf dem|Memory Stick" },
    { "auf|Memory Card (8MB)", "auf|den Memory Sticks" },
    { "keine|Memory Card (8MB)", "kein|Memory Stick" },
    { "keine Memory Card (8MB)", "kein Memory Stick" },
    { "Die Memory Card (8MB)", "Der Memory Stick" },
    { "die Memory Card (8MB)", "der Memory Stick" },
    { "Memory Card (8MB)", "Memory Stick" },
    /* both */
    { "MEMORY CARD", "Memory Stick" },
    { "PlayStation\xDF" "2", "PSP" },
    { "Rotate the right analog stick round and round!", "Rotate the analog stick or tap the X button!" },
    { "Rechten Analog-Stick schnell im Uhrzeigersinn drehen!", "Analog-Stick im Uhrzeigersinn drehen oder X dr\xCF" "cken!" },
};

/* Japanese; this file's strings are compiled as Shift-JIS (Makefile). The first is two lines longer than what it stands for. */
static char s_japanese[][2][128] = {
    { "スロット１・２ともにメモリーカード（ＰＳ２）や|コントローラのぬきさしは行わず|ディスクトレイをあけないでください", "メモリースティックを抜いたり|ＰＳＰの電源を切ったりしないでください" },
    { "メモリーカード（ＰＳ２）", "メモリースティック" },
    { "右スティックをグルグルまわせ！", "スティックをまわせ！　または×ボタンを連打！" },
    { "左スティック", "スティック" },
};

/* The disc's table of its Japanese letters. The game has only that of the language that it uses, and the English one lacks most of them: it is kept once at the start. */
enum { LETTERS = 1040 };
static u8 s_letters[LETTERS * 2];

void port_letters_keep(void) { __builtin_memcpy(s_letters, g_TOSjisConvTable, sizeof s_letters); }

/* From the letters of our sources into the game's code, in place. Japanese: from Shift-JIS, two bytes a letter, by the disc's own table; its codes have one or two. */
void port_text(char *text, int language)
{
    enum { LINE = 0xD0 };
    u8 *from = (u8 *)text, *to = from;
    int i;

    if (language != LANGUAGE_JAPANESE) {
        for (; *text != 0; text++) {
            *text = port_code_of(*text);
        }
        return;
    }
    while (*from != 0) {
        if (*from < 0x80) {
            *to++ = 3; /* | */
            from++;
            continue;
        }
        for (i = 0; i < LETTERS - 1 && (s_letters[i * 2] != from[0] || s_letters[i * 2 + 1] != from[1]); i++) {
        }
        if (i >= LINE) {
            *to++ = 0x2B + i / LINE;
        }
        *to++ = 0x30 + i % LINE;
        from += 2;
    }
    *to = 0;
}

int port_code_of(int c) /* the code of an ASCII character in the game's texts */
{
    static const char signs[] = " !\"#$%&'()*+,-./:;<=>?"; /* from 3A on */
    int i;

    c &= 0xFF;
    if (c >= 0x80 || (c >= '0' && c <= '9')) {
        return c;
    }
    if (c >= 'A' && c <= 'Z') {
        return c - 'A' + 0x50;
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 0x70;
    }
    for (i = 0; signs[i] != 0; i++) {
        if (signs[i] == c) {
            return 0x3A + i;
        }
    }
    return 3; /* | */
}

/* English words in the game's code, for the Japanese font, too: it has the letters on its second page, a byte for the page and one for the letter */
u8 *port_ascii(u8 *to, int room, const char *from)
{
    static const char signs[] = " !\"#$%&'()*+,-./:;<=>?";
    enum { SIGNS = 0x3A, PAGE_2 = 0x2C /* A to Z from 30 on, then a to z */, PAGE_5 = 0x2F, APOSTROPHE = 0x98 /* there */, QUOTE = 0x59, NEW_LINE = 3 };
    int japanese = port_language() == LANGUAGE_JAPANESE, i;
    u8 *at = to, *end = to + room - 1;

    for (; *from != 0; from++) {
        int c = *from == '\\' ? '/' : *from, page = 0, code;    /* no font has a backslash */

        if (c == '\n') {
            code = NEW_LINE;
        } else if (c >= '0' && c <= '9') {
            code = c;
        } else if (c >= 'A' && c <= 'Z') {
            code = c - 'A' + (japanese ? 0x30 : 0x50), page = japanese ? PAGE_2 : 0;
        } else if (c >= 'a' && c <= 'z') {
            code = c - 'a' + (japanese ? 0x4A : 0x70), page = japanese ? PAGE_2 : 0;
        } else {
            for (i = 0; signs[i] != 0 && signs[i] != c; i++) {
            }
            code = SIGNS + (signs[i] != 0 ? i : 0);
            if (japanese && c == '\'') {
                page = PAGE_5, code = APOSTROPHE;
            } else if (japanese && (c == '"' || c == '#' || c == '$')) {        /* long vowel, wave and dots at these codes; # and $ are nowhere */
                code = c == '"' ? QUOTE : SIGNS;
            }
        }
        if (at + (page != 0) >= end) {
            break;
        }
        if (page != 0) {
            *at++ = page;
        }
        *at++ = code;
    }
    *at = 0;
    return to;
}

static int fits(const u8 *text, const char *words, int japanese)
{
    int n;

    for (n = 0; words[n] != 0; n++) {
        if (text[n] != (japanese ? (u8)words[n] : port_code_of(words[n]))) {
            return 0;
        }
    }
    return n;
}

/* The text itself, or a changed copy that stays until eight others have come: a window keeps the pointer, a menu asks again for each picture. */
u8 *port_words(u8 *text)
{
    enum { TEXTS = 8, LONGEST = 400, WORDS = sizeof s_words / sizeof *s_words, JAPANESE = sizeof s_japanese / sizeof *s_japanese };
    const int japanese = port_language() == LANGUAGE_JAPANESE;
    static u8 s_copy[TEXTS][LONGEST];
    static const u8 *s_from[TEXTS];
    static int s_next, s_ready;
    int i, at, n, found = 0, slot;
    u8 *to;

    if (text == 0) {
        return text;
    }
    if (japanese && !s_ready) {
        if (s_letters[0] == 0) {
            return text; /* not loaded yet */
        }
        s_ready = 1;
        for (i = 0; i < JAPANESE; i++) {
            port_text(s_japanese[i][0], LANGUAGE_JAPANESE);
            port_text(s_japanese[i][1], LANGUAGE_JAPANESE);
        }
    }
    for (i = 0; japanese && text[i] != 0 && !found; i++) {
        for (n = 1; n < JAPANESE && !found; n++) {
            found = fits(text + i, s_japanese[n][0], 1);
        }
    }
    for (i = 0; !japanese && text[i] != 0 && !found; i++) { /* "emory C", "EMORY C" or "emory c" are in all of them */
        found = (text[i] == 0x74 && text[i + 1] == 0x7C && text[i + 2] == 0x7E && text[i + 3] == 0x81 && text[i + 4] == 0x88 && text[i + 5] == 0x3A
                 && (text[i + 6] == 0x52 || text[i + 6] == 0x72))
             || (text[i] == 0x7D && text[i + 1] == 0x70 && text[i + 2] == 0x7B && text[i + 3] == 0x7E && text[i + 4] == 0x76) /* "nalog" */
             || (text[i] == 0x54 && text[i + 1] == 0x5C && text[i + 2] == 0x5E && text[i + 3] == 0x61 && text[i + 4] == 0x68);
    }
    if (!found) {
        return text;
    }
    for (slot = 0; slot < TEXTS && s_from[slot] != text; slot++) {
    }
    if (slot == TEXTS) {
        slot = s_next;
        s_next = (s_next + 1) % TEXTS;
        s_from[slot] = text;
    }
    to = s_copy[slot];
    for (i = at = 0; text[i] != 0; ) {
        const char *with = 0;
        int k;

        for (k = n = 0; k < (japanese ? JAPANESE : WORDS) && n == 0; k++) {
            n = fits(text + i, japanese ? s_japanese[k][0] : s_words[k][0], japanese);
            with = japanese ? s_japanese[k][1] : s_words[k][1];
        }
        if (at + 100 > LONGEST) {
            return text;
        }
        if (n != 0) {
            while (*with != 0) {
                to[at++] = japanese ? (u8)*with : port_code_of(*with);
                with++;
            }
            i += n;
        } else {
            to[at++] = text[i++];
        }
    }
    to[at] = 0;
    return to;
}

/* The help's page about the overdrive, in place in the game's buffer: the new words are as long as the old ones. */
void port_words_inside(u8 *text)
{
    static const char *const words[][2] = {
        { "rotate the right", "rotate the      " },
        { "den rechten Analog-Stick rotiert,", "den Analog-Stick rotiert,        " },
    };
    int k, i, n;

    for (; *text != 0; text++) {
        for (k = 0; k < 2; k++) {
            n = *text == port_code_of(words[k][0][0]) ? fits(text, words[k][0], 0) : 0;
            for (i = 0; i < n; i++) {
                text[i] = port_code_of(words[k][1][i]);
            }
        }
    }
}
