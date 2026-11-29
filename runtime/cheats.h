// Cheats of the mods' Atmosphere cheat files (cheats.c): mods\<mod>\cheats\<build id>.txt of each enabled mod,
// switched from the menu's Cheats tab. A cheat that writes the game's instructions is a code patch set that tools/cheats.py built into the game
// (switched with rt_patch_switch); one that writes data runs in the cheat VM every presented frame.
// The built-in cheats come first, grouped under CHEATS_BUILTIN_GROUP: patch sets of recomp/patches-v*.txt that need no
// mod, saved in cheats/enabled-v<version>.txt next to the executable.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CHEAT_HEADING,       // no opcodes: a title or a group label
    CHEAT_CODE,          // a patch set
    CHEAT_KEY,           // a patch set on while the buttons are held
    CHEAT_DATA,          // the cheat VM
    CHEAT_MASTER,        // {master}: always on
    CHEAT_RESTORE,       // writes the original instructions back: nothing to do
    CHEAT_REBUILD,       // writes instructions, but the game was built without this version of it
    CHEAT_UNSUPPORTED,   // note says why
} CheatKind;

typedef struct {
    const char *name;     // UTF-8, as in the file
    const char *mod;      // the mod's folder name; cheats come grouped by mod, in the Mods tab's order
    const char *note;     // why it is unsupported ("" otherwise)
    CheatKind kind;
    uint32_t buttons;     // CHEAT_KEY: HidNpadButton mask
    char key[24];         // its setting, TOTK_CHEAT_<hash of "<mod>/<name>">; a built-in's patch set variable
    int label, desc;      // a built-in's UiTextId name and description (menu language); 0 for a mod's cheat
} CheatInfo;

#define CHEATS_BUILTIN_GROUP "Kingdom Recomp"

// The Cheats tab's search of GitHub's cheat collections for this game version (tools/cheats_fetch.py, started through
// build-cache/rebuild.txt). Menu thread only. A search lists files; an install writes one into mods/, which the next
// start reads.
typedef struct {
    int busy, install;          // a search or an install runs; install: the last one started was an install
    int failed, rate_limited;   // the last one failed (error: why); rate_limited: GitHub's hourly limit
    int searched_all;           // the search covered every public repository (GITHUB_TOKEN set)
    int found;                  // files the last search listed (cheats_find_result)
    char error[160];
    char installed_mod[96];     // the last install's mod folder ("" none) and its cheats
    int installed_count;
} CheatsFind;
typedef struct {
    char source[400];           // "<owner>/<repo>/<path>"
    int count;
    char names[400];            // "; "-separated
} CheatsFound;
int cheats_find_available(void);   // build-cache/rebuild.txt names the setup's command
int cheats_find_search(void);      // 0 when it could not start or one runs
int cheats_find_install(int index);
const CheatsFind *cheats_find_poll(void);   // every frame the tab shows: reads the tool's answer once it is there
const CheatsFound *cheats_find_result(int i);

void cheats_init(void);                    // after rt_patches_init: reads the mods' files and their build status
int cheats_count(void);
// 1 when a cheat of an enabled mod waits for a rebuild (CHEAT_REBUILD) and the setup left its rebuild command.
int cheats_rebuild_pending(void);
// The next start rebuilds again for cheats whose last rebuild failed or was cancelled (the menu restarts after it).
void cheats_rebuild_allow(void);
const CheatInfo *cheats_info(int i);
int cheats_on(int i);                      // the player's switch (1 for a master cheat)
void cheats_set(int i, int on);            // switches at once and sets the cheat's setting (the menu saves totk.ini)
const char *cheats_file(void);             // "<build id>.txt", the name the files have for this game version
// Every presented frame (the present path): the data cheats' VM and the button state of CHEAT_KEY cheats.
void cheats_frame(uint64_t frame);
// The button names of a mask ("ZL + Right stick left"), into buf.
const char *cheats_buttons(uint32_t mask, char *buf, int n);

#ifdef __cplusplus
}
#endif
