// The Cheats tab of the in-game menu: the built-in cheats, then the cheats of the mods' cheat files (cheats.c), a
// heading per group (the built-ins, then each mod in the Mods tab's order), then a row per cheat in file order and a line per group label of the file; a cheat that cannot be
// switched here is greyed out with the reason. While code cheats wait for a rebuild, a row on top restarts the game
// into it. Under them, the search of GitHub's cheat collections for this game version installs community files.
#include <stdio.h>
#include <string.h>

#include "imgui.h"
#include "ui/option_rows.h"

extern "C" {
#include "cheats.h"
#include "ui_text.h"
}

// The search of GitHub's cheat collections under the cheats (cheats.h cheats_find_*): a button, the answer, then a row
// per file found; A on a file asks once more, the second A installs it into mods/ for the next start.
static void find_section(void) {
    static char line[640], value[48], desc[UI_DESC_BYTES - 256];
    static int confirm = -1;
    static bool searched;   // a search was started in this run
    const CheatsFind *f = cheats_find_poll();
    opt_group(UI_MENU_CHEATS_FIND_GROUP);
    if (!cheats_find_available()) {
        opt_text(UI_MENU_CHEATS_FIND_UNAVAILABLE);
        return;
    }
    if (f->busy) opt_disable_next(UI_MENU_CHEATS_FIND_BUSY);
    if (opt_button("##find", UI_MENU_CHEATS_FIND, UI_MENU_CHEATS_FIND_DESC) && !f->busy && cheats_find_search())
        confirm = -1, searched = true;
    if (searched && !f->busy) {   // the answer of the last search or install
        if (f->failed && f->rate_limited) {
            opt_text(UI_MENU_CHEATS_FIND_LIMIT, true);
        } else if (f->failed) {
            snprintf(line, sizeof line, menu_text(UI_MENU_CHEATS_FIND_FAILED), f->error);
            opt_text_str(line, true);
        } else if (f->install) {
            snprintf(line, sizeof line, menu_text(UI_MENU_CHEATS_FIND_INSTALLED), f->installed_mod, f->installed_count);
            opt_text_str(line);
        } else if (!f->found) {
            opt_text(UI_MENU_CHEATS_FIND_NONE);
        }
    }
    for (int i = 0; i < f->found; i++) {
        const CheatsFound *r = cheats_find_result(i);
        char id[24];
        snprintf(id, sizeof id, "##found%d", i);
        snprintf(value, sizeof value, menu_text(UI_MENU_CHEATS_FIND_COUNT), r->count);
        snprintf(desc, sizeof desc, menu_text(UI_MENU_CHEATS_FIND_ITEM_DESC), r->source, r->names);
        if (f->busy) opt_disable_next(UI_MENU_CHEATS_FIND_BUSY);
        const char *note = confirm == i ? menu_text(UI_MENU_CHEATS_FIND_CONFIRM) : nullptr;
        if (opt_text_row(id, r->source, value, note, desc, false) != 2 || f->busy) continue;
        if (confirm != i) confirm = i;
        else if (cheats_find_install(i)) confirm = -1;
    }
}

// Returns true when "Rebuild the game now" was chosen: the menu then asks to restart (ui/menu.cpp restart_confirm).
extern "C" bool tab_cheats(float scale) {
    opt_begin("##cheats", scale);
    static char line[512], desc[768], buttons[192];
    int n = cheats_count();
    if (!n) {
        snprintf(line, sizeof line, menu_text(UI_MENU_CHEATS_NONE), cheats_file()[0] ? cheats_file() : "<build id>.txt");
        opt_text_str(line);
        find_section();
        opt_end();
        return false;
    }
    bool rebuild =
        cheats_rebuild_pending() && opt_button("##restart", UI_MENU_CHEATS_REBUILD, UI_MENU_CHEATS_REBUILD_DESC);
    for (int i = 0; i < n; i++) {
        const CheatInfo *c = cheats_info(i);
        if (!i || strcmp(c->mod, cheats_info(i - 1)->mod)) {
            int listed = 0;
            for (int j = i; j < n && !strcmp(cheats_info(j)->mod, c->mod); j++)
                listed += cheats_info(j)->kind != CHEAT_HEADING;
            snprintf(line, sizeof line, menu_text(UI_MENU_CHEATS_MOD), c->mod, listed);
            opt_group_text(line);
        }
        UiTextId text = UI_MENU_CHEAT_CODE_DESC;
        switch (c->kind) {
        case CHEAT_HEADING:
            if (!strstr(c->name, "TID=")) opt_text_str(c->name);   // the file's title line only names the game
            continue;
        case CHEAT_CODE: break;
        case CHEAT_KEY: text = UI_MENU_CHEAT_KEY_DESC; break;
        case CHEAT_DATA: text = UI_MENU_CHEAT_DATA_DESC; break;
        case CHEAT_MASTER: text = UI_MENU_CHEAT_MASTER_DESC, opt_disable_next(UI_MENU_CHEAT_MASTER); break;
        case CHEAT_RESTORE: text = UI_MENU_CHEAT_RESTORE_DESC, opt_disable_next(UI_MENU_CHEAT_RESTORE); break;
        case CHEAT_REBUILD: text = UI_MENU_CHEAT_REBUILD_DESC, opt_disable_next(UI_MENU_CHEAT_REBUILD); break;
        case CHEAT_UNSUPPORTED:
            text = UI_MENU_CHEAT_UNSUPPORTED_DESC, opt_disable_next(UI_MENU_CHEAT_UNSUPPORTED);
            break;
        }
        if (c->desc)   // a built-in cheat: its own text in the menu language
            snprintf(desc, sizeof desc, "%s", menu_text((UiTextId)c->desc));
        else if (c->kind == CHEAT_KEY)
            snprintf(desc, sizeof desc, menu_text(text), cheats_buttons(c->buttons, buttons, sizeof buttons));
        else if (c->kind == CHEAT_UNSUPPORTED)
            snprintf(desc, sizeof desc, "%s %s", menu_text(text), c->note);
        else
            snprintf(desc, sizeof desc, "%s", menu_text(text));
        if (opt_toggle_text(c->key, c->label ? menu_text((UiTextId)c->label) : c->name, desc, cheats_on(i) != 0)) {
            cheats_set(i, !cheats_on(i));
            opt_save_soon();
        }
    }
    find_section();
    opt_end();
    return rebuild;
}
