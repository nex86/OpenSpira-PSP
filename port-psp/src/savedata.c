/* See savedata.h. A save in PSP/SAVEDATA/ has two files with the same contents: the game's own, byte for byte the one on a PS2 memory card,
 * and the system's encrypted DATA.BIN with the checksums in PARAM.SFO, without which the PSP's lists call a save damaged. The game's file
 * is the one that counts, so that a save from elsewhere can be put there; DATA.BIN is only taken when it is missing. */
#include "savedata.h"
#include "dialog.h"
#include "host.h"
#include "mc.h"
#include "paths.h"
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIZE 0x64F8 /* the byte at 4 is the slot */

enum { START, REPAIR, REPAIRING, SEAL, SEALING, LIST, LISTED, NUMBERED };
static int s_step, s_at, s_count, s_slot, s_plain;
static int64_t s_since; /* the time of mark(), < 0 = nothing was cut */
static McFolder *s_folders;
static uint8_t *s_data;
static DialogSave s_dialog;
const void *savedata_given;
char savedata_folder[20], port_save_place[PLACE_SIZE];

/* While this file exists, a list for saving is open or its save was not completed: then one of the two files may be damaged or old. */
static const char *mark(void)
{
    static char path[320];

    snprintf(path, sizeof path, "%s%ssaving", host_dir(), path_dir(DIR_CONFIG));
    return path;
}

/* as in the folder's name; a save of another release may have a different row */
static int number_of(const McFolder *f) { return atoi(f->name + strlen("SCES50490")) - 1; }
static int slot_byte(const McFolder *f) { return number_of(f) < 0 ? 0 : number_of(f); } /* the autosave, see mc.c */

static int cut(const McFolder *f, const char *file) { return host_changed(mc_folder_file(f, file)) >= s_since; }

/* port_save_place = "Place: ..." of the PARAM.SFO, for a text that is made without the game's names */
static void place_of(const McFolder *f)
{
    enum { MOST = 0x2000 };
    int fd = host_open(mc_folder_file(f, "PARAM.SFO"), 0), size, i;
    char *sfo = fd < 0 ? NULL : calloc(1, MOST + 1);

    port_save_place[0] = 0;
    size = sfo ? host_pread(fd, 0, sfo, MOST) : 0;
    if (fd >= 0)
        host_close(fd);
    for (i = 0; size > 0x14 && i < size - 7; i++)
        if (!memcmp(sfo + i, "Place: ", 7)) {
            snprintf(port_save_place, sizeof port_save_place, "%.*s", (int)strcspn(sfo + i + 7, "\n"), sfo + i + 7);
            break;
        }
    free(sfo);
}

/* The game's file is good: the system's are made again from it. */
static void unseal(McFolder *f)
{
    host_log("savedata: the system's files of %s are made again\n", f->name);
    host_remove(mc_folder_file(f, DIALOG_FILE));
    f->sealed = 0;
}

static int end(int answer)
{
    if (answer == 2)
        port_autosave_later();
    mc_slots_done();
    free(s_folders);
    free(s_data);
    free(s_dialog.names);
    s_folders = NULL;
    s_data = NULL;
    s_dialog.names = NULL;
    s_step = START;
    return answer;
}

/* number: of the save, from 1; 0 = it is known only when the player has chosen; -1 = the autosave */
static int open_dialog(int kind, int number)
{
    s_dialog.kind = kind;
    s_dialog.data = s_data;
    s_dialog.fresh = savedata_given != NULL;
    s_dialog.size = SIZE;
    if (kind == DIALOG_SAVE || kind == DIALOG_MAKE)
        port_save_text(s_data, number, s_dialog.title, s_dialog.detail);
    return dialog_save(&s_dialog);
}

/* the system's file and PARAM.SFO for the save in s_data, without a list. The picture in the folder stays, unless it is not wanted */
static int seal(const McFolder *f, int plain)
{
    static char icon[320];

    place_of(f);
    host_remove(mc_folder_file(f, "PARAM.SFO"));
    snprintf(icon, sizeof icon, "%s", mc_folder_file(f, "ICON0.PNG"));
    s_dialog.icon = plain ? NULL : icon;
    strcpy(s_dialog.names[0], f->name);
    return open_dialog(DIALOG_MAKE, number_of(f) < 0 ? -1 : number_of(f) + 1);
}

static int found(const char *name)
{
    int i;

    for (i = 0; i < s_count && strncmp(s_folders[i].name, name, sizeof s_folders[i].name); i++) {}
    return i;
}

int savedata_step(int save, void *file, int *slot)
{
    char name[20];
    McFolder *f;
    int i, r;

    switch (s_step) {
    case START:
        if (mc_autosaving())
            return 1;
        s_count = mc_folders(&s_folders, save);
        if (s_count < 0)
            return 0;
        s_data = memalign(64, SIZE + 64);
        s_dialog.names = calloc(s_count + 2, sizeof *s_dialog.names);
        if (!s_folders || !s_data || !s_dialog.names) {
            host_log("savedata: no memory\n");
            return end(0);
        }
        s_since = host_changed(mark());
        s_at = s_plain = 0;
        s_step = REPAIR;
        /* fallthrough */
    case REPAIR:
        for (; s_since >= 0 && s_at < s_count; s_at++) {
            f = &s_folders[s_at];
            if (!f->own || !f->sealed || (!cut(f, DIALOG_FILE) && !cut(f, "PARAM.SFO")))
                continue;
            if (!cut(f, NULL)) { /* the system's file is the newer one, if it is whole */
                strcpy(s_dialog.names[0], f->name);
                s_dialog.names[1][0] = 0;
                if (!open_dialog(DIALOG_READ, 0))
                    return end(0);
                s_step = REPAIRING;
                return 1;
            }
            unseal(f);
        }
        host_sync();
        host_remove(mark());
        s_at = 0;
        s_step = SEAL;
        /* fallthrough */
    case SEAL: /* saves from elsewhere get what the system wants to see */
        for (; s_at < s_count; s_at++) {
            if (s_folders[s_at].sealed || mc_folder_read(&s_folders[s_at], s_data, SIZE))
                continue;
            if (!seal(&s_folders[s_at], s_plain))
                return end(0);
            s_step = SEALING;
            return 1;
        }
        s_step = LIST;
        /* fallthrough */
    case LIST:
        i = 0;
        if ((save || !s_count) && mc_folder_new(&s_folders[s_count])) /* for loading: an empty place, the system says that there is nothing */
            strcpy(s_dialog.names[i++], s_folders[s_count++].name);
        for (r = 0; r < s_count - i; r++)
            strcpy(s_dialog.names[i + r], s_folders[r].name);
        s_dialog.names[i + r][0] = 0;
        if (save) {
            if (savedata_given)
                memcpy(s_data, savedata_given, SIZE);
            else
                port_save_pack(s_data);
            r = host_open(mark(), 1);
            if (r >= 0)
                host_close(r);
        }
        if (!open_dialog(save ? DIALOG_SAVE : DIALOG_LOAD, 0)) {
            host_remove(mark());
            return end(0);
        }
        s_step = LISTED;
        return 1;
    case REPAIRING:
        r = dialog_save_done(name);
        if (!r)
            return 1;
        f = &s_folders[s_at++];
        s_step = REPAIR;
        s_data[4] = slot_byte(f);
        if (r == 1 && mc_folder_write(f, s_data, SIZE)) { /* then the system's file stays the one that counts */
            host_remove(mc_folder_file(f, NULL));
            f->own = 0;
        } else {
            unseal(f);
        }
        return 1;
    case SEALING:
        r = dialog_save_done(name);
        if (!r)
            return 1;
        s_step = SEAL;
        if (r == 1) {
            s_folders[s_at++].sealed = 1;
            s_plain = 0;
        } else if (s_plain++) { /* the save is good, but the PSP's list would not know it: the game's own list does */
            host_log("savedata: the system does not take %s\n", s_folders[s_at].name);
            return end(s_plain = 0);
        }
        return 1;
    case LISTED:
        r = dialog_save_done(name);
        if (!r)
            return 1;
        i = r == -1 ? s_count : found(name);
        if (r == -2 && !save && i < s_count && s_folders[i].own && !mc_folder_read(&s_folders[i], s_data, SIZE)) {
            unseal(&s_folders[i]); /* the player has seen that it is damaged: the list comes again, with a good one */
            s_at = 0;
            s_step = SEAL;
            return 1;
        }
        if (r != 1 || i == s_count) {
            if (save && r != -2) /* after an error it stays, for the next time */
                host_remove(mark());
            return end(3);
        }
        *slot = s_slot = s_folders[i].slot;
        strcpy(savedata_folder, s_folders[i].name);
        place_of(&s_folders[i]);
        if (!save && !mc_folder_read(&s_folders[i], file, SIZE))
            return end(2);
        s_data[4] = slot_byte(&s_folders[i]);
        r = mc_folder_write(&s_folders[i], s_data, SIZE);
        if (r) { /* then the system's file counts */
            host_log("savedata: %s cannot be written\n", mc_folder_file(&s_folders[i], NULL));
            host_remove(mc_folder_file(&s_folders[i], NULL));
        }
        memcpy(file, s_data, SIZE);
        if (save) {
            if (!r && seal(&s_folders[i], 0)) { /* once more, with its number */
                s_step = NUMBERED;
                return 1;
            }
            host_remove(mark());
        }
        return end(2);
    case NUMBERED:
        *slot = s_slot;
        r = dialog_save_done(name);
        if (!r)
            return 1;
        if (r == 1) {
            host_sync(); /* what the system has written, too */
            host_remove(mark());
        }
        return end(2);
    }
    return 0;
}
