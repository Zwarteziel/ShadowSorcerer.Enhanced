/* Shadow Sorcerer Enhanced - game profile for ZWZ.DOS.Enhanced.Core (see
 * core/game.h). GPL-3.0-or-later.
 *
 * Shadow Sorcerer (SSI / U.S. Gold, 1991). Command line: SHADOW V R (VGA,
 * Roland MT-32 on an MPU-401), V A (AdLib) or V (PC speaker). SHADOW.COM
 * starts INTRO.EXE and GAME.EXE; the profile's modules hook GAME.EXE (the
 * journal, the panels, movement speed, pathfinding, spells, keys, sound). */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "ss.h"
#include "ss_menu.h"
#include "hle.h"
#include "game.h"
#include "roms.h"
#include "host.h"
#include "version.h"

SSState S;

#define LOG_NAME "shadow-sorcerer-enhanced.log"

/* SDL values the profile uses (SDL_Scancode, SDL_GamepadButton, SDL_Keymod),
 * so that it does not need the SDL headers (the test runner has no SDL) */
enum { SC_LSHIFT = 225, SC_RSHIFT = 229 };
#define KMOD_SHIFT 0x0003

/* ------------------------------------------------------------------ settings */
/* the music: the sound card the game is started with (SHADOW V R / V A / V) */
enum { MUSIC_MT32 = 0, MUSIC_ADLIB, MUSIC_PCSPEAKER, MUSIC_AMIGA, MUSIC_CM32L, MUSIC_AUTO, MUSIC_OPL3, MUSIC_COUNT };
static const char *music_names[] = {"mt32", "adlib", "pcspeaker", "ng", "cm32l", "auto", "opl3"};   /* "amiga" (before 0.3.9) is read as "ng" */
static const char *music_args[] = {"V R", "V A", "V", "V R", "V R", "V R", "V A"};   /* ng: the MT-32 driver, whose MIDI goes nowhere */
/* the sound effects with the MT-32 music */
enum { MT32FX_AUTO = 0, MT32FX_CM32L, MT32FX_MT32, MT32FX_AMIGA };
static const char *mt32fx_names[] = {"auto", "cm32l", "mt32", "ng"};

static struct {
    int move_speed, map_speed, pathfinding, keep_facing, keyboard_modern, fireball_target, spell_aim;
    int music, new_music;
    char mt32_device[128], mt32_roms[1024];
    int mt32_rev0, mt32_model, music_volume, mt32_effects;
    char mt32_effect_keys[256], amiga_dir[1024];
    int effects_volume, amiga_volume;
    int journal_auto; char journal_seen[128];
    int item_info, spell_info, monster_info, hero_info, time_info, terrain_top, terrain_info, panels_parchment, council_info;
} SC;

static int on_off(const char *v) { return !(!strcasecmp(v, "off") || !strcmp(v, "0")); }

static void defaults(Config *c) {
    memset(&SC, 0, sizeof SC);
    SC.move_speed = 100; SC.map_speed = 100; SC.pathfinding = 3; SC.keep_facing = 1;
    SC.keyboard_modern = 1; SC.spell_aim = 1;
    SC.music = MUSIC_AUTO;
    SC.new_music = 0;   /* Vincent: off in a new installation */
    strcpy(SC.mt32_device, "emulated");
    SC.mt32_rev0 = 1;
    SC.music_volume = 100;
    SC.journal_auto = 1;
    SC.item_info = SC.spell_info = SC.monster_info = SC.hero_info = 1;
    SC.council_info = 1;
    SC.panels_parchment = 1;
    SC.terrain_info = 1;   /* Vincent: hex info (hover) and time info off in a new installation */
    strcpy(SC.mt32_effect_keys, "78:41 80:37 86:73 96:49 98:75 99:36");
    SC.effects_volume = 25;
    SC.amiga_volume = 50;
    /* the gamepad: A and B are the mouse buttons, the right stick the pointer */
    strcpy(c->pad[0], "click");    /* A */
    strcpy(c->pad[1], "rclick");   /* B */
    strcpy(c->pad[2], "J");        /* X: the journal */
    strcpy(c->pad[3], "SPACE");    /* Y */
    strcpy(c->pad[4], "ESC");      /* Back */
    strcpy(c->pad[6], "ENTER");    /* Start */
    strcpy(c->pad[9], "F1");       /* LB */
    strcpy(c->pad[10], "F2");      /* RB */
    strcpy(c->pad[11], "F1");      /* d-pad: the heroes */
    strcpy(c->pad[12], "F3");
    strcpy(c->pad[13], "F4");
    strcpy(c->pad[14], "F2");
    strcpy(c->pad_lt, "MINUS"); strcpy(c->pad_rt, "PLUS");
}

static void ini_write(FILE *f, const Config *c) {
    (void)c;
    fprintf(f,
        "; Movement speed in percent (100 = as the original game, 25-400). Higher makes\n"
        "; heroes, monsters, missiles and spells move faster in the dungeons, towns and\n"
        "; battlefields. The game's turns there go faster as a whole, so fights and spell\n"
        "; durations speed up with it; music, sound effects, text windows and the overland\n"
        "; map do not. The original game's F9 (faster) and F10 (slower) work on top of it.\n"
        "move_speed=%d\n"
        "; Pace of the overland map in percent (100 = as now, 25-100). Lower makes the\n"
        "; game clock, day and night and the other parties on the map go slower in real\n"
        "; time, as on a slower PC of the time; the game's own timing (travel time, the\n"
        "; days the refugees have) stays the same.\n"
        "map_speed=%d\n"
        "; Pathfinding in the dungeons, towns and battlefields. smart: heroes find a\n"
        "; way around walls and pillars to the cell you click (and when they follow the\n"
        "; leader), and monsters' route search is repaired. heroes: only the heroes.\n"
        "; original: as the original game (heroes walk straight and stop at a wall).\n"
        "pathfinding=%s\n"
        "; 1: when no enemy is left, heroes that stand still keep facing the way they\n"
        "; last faced; they turn again when they walk or a new fight starts. 0: as the\n"
        "; original game, where they sometimes turn round after a fight.\n"
        "keep_facing=%d\n"
        "; Where a Fire Ball bursts. original: on the first monster in its path, as the\n"
        "; original game and the AD&D 2nd edition rules have it (and on a wall in the way).\n"
        "; target: it flies past monsters and bursts on the point you chose (a wall in\n"
        "; the way still stops it). Mind the blast: it burns heroes near that point too.\n"
        "fireball=%s\n"
        "; Charm Person, Hold Person, Sleep and Web. target: they pass the monsters in\n"
        "; the way and take the monster you click (or the first one at or behind the\n"
        "; floor you click), as AD&D lets the caster choose the target. original: they\n"
        "; take the first monster in their path, as the original game.\n"
        "spell_aim=%s\n",
        SC.move_speed, SC.map_speed, SC.pathfinding == 3 ? "smart" : SC.pathfinding == 1 ? "heroes" : "original",
        SC.keep_facing, SC.fireball_target ? "target" : "original", SC.spell_aim ? "target" : "original");
    fprintf(f,
        "; Playing with the keyboard. modern: the arrow keys and the keypad move the\n"
        "; pointer, slowly at first and faster while held; Enter and keypad 5 are the\n"
        "; left mouse button, Backspace the right one (hold them to drag). While you type\n"
        "; a savegame name, Enter and Backspace stay keys. Keypad minus and plus click as\n"
        "; before. The letter keys stay as in the manual (h melee, r ranged, s cast,\n"
        "; i look, t take, c talk, w walk, p party move, a auto combat, g give, m memorize;\n"
        "; F1-F4 pick the hero they act on); g no longer also orders a melee attack.\n"
        "; original: as the original game (the pointer moves 4 pixels a step, only keypad\n"
        "; minus and plus click, g is followed by a melee order).\n"
        "keyboard=%s\n"
        "; Colour of the journal and of the item, spell and monster panels: parchment or grey.\n"
        "panels=%s\n",
        SC.keyboard_modern ? "modern" : "original", SC.panels_parchment ? "parchment" : "grey");
    fprintf(f,
        "; The journal entries of the manual. When the game says \"Read Journal Entry 2\",\n"
        "; the entry follows on screen (1) or only on J (0). J opens the journal any time;\n"
        "; Left/Right go through the entries the game has referred to so far. The entries\n"
        "; the game has referred to are kept with each savegame, in SAVEGAME._A_.journal\n"
        "; and so on. A new game starts with an empty journal.\n"
        "journal=%d\n", SC.journal_auto);
    if (SC.journal_seen[0])
        fprintf(f, "; From before 0.2.7: the entries for savegames that have no journal file yet.\n"
                   "journal_seen=%s\n", SC.journal_seen);
    fprintf(f,
        "; 1 = while the item window is open (Take, a hero's items, a chest), a panel\n"
        "; beneath it gives the item's name, what it does and its weight.\n"
        "item_info=%d\n"
        "; 1 = a right click on a spell in the Cast or Memorize menu shows the spell's\n"
        "; description from the manual. The game waits; a click or key goes on.\n"
        "spell_info=%d\n"
        "; 1 = a right click on a monster shows its entry of the manual's bestiary\n"
        "; (instead of ordering the hero there). The game waits meanwhile.\n"
        "monster_info=%d\n"
        "; 1 = after you address the refugee council, a panel gives each leader's roll\n"
        "; and vote (Extras > Council explains how the council decides).\n"
        "council_info=%d\n"
        "; 1 = in the Party list (on the map at the refugees' camp: all heroes there)\n"
        "; the hero under the pointer's values are shown beside the list.\n"
        "hero_info=%d\n"
        "; What lies on a hex of the overland map and how long the party needs to get\n"
        "; there. hover: shown in a corner of the screen while the pointer is\n"
        "; on the hex; Shift + left click (or the middle mouse button) also shows it in a\n"
        "; window, while the game waits. click: only the window. off: neither. A plain\n"
        "; left click still sends the party, a right click still scouts.\n"
        "; Extras > Hex info in the game switches between hover and click.\n"
        "terrain_info=%s\n"
        "; Where the hover panel is: bottom (bottom right) or top (top right, under the\n"
        "; time bar). It moves to the left corner while the pointer is in its way.\n"
        "terrain_panel=%s\n"
        "; 1 = with the pointer on the time bar of the overland map, the same panel gives\n"
        "; the day and the hour. Extras > Time info in the game switches it.\n"
        "time_info=%d\n",
        SC.item_info, SC.spell_info, SC.monster_info, SC.council_info, SC.hero_info,
        SC.terrain_info >= 2 ? "hover" : SC.terrain_info ? "click" : "off", SC.terrain_top ? "top" : "bottom", SC.time_info);
    fprintf(f,
        "; The music (and with it the sound effects):\n"
        ";   auto      = the first that can play: ng (its files), cm32l, mt32 (their ROM\n"
        ";               files), otherwise adlib\n"
        ";   ng        = the music and sound effects of shadow-sorcerer-NG (music made by\n"
        ";               Nancy Sadkov with the AI music generator YuE, not the original's),\n"
        ";               from your own files (see ng_dir)\n"
        ";   cm32l     = Roland CM-32L / LAPC-I (needs its ROM files; plays the game's sound\n"
        ";               effects too, on its extra samples)\n"
        ";   mt32      = Roland MT-32 (needs its ROM files; sound effects: see mt32_effects)\n"
        ";   adlib     = AdLib FM music and effects (needs no files)\n"
        ";   pcspeaker = the PC speaker\n"
        "; cm32l and mt32 take the other set of ROM files when theirs are missing, then adlib.\n"
        "; With a MIDI port (mt32_device) they say which device is connected there.\n"
        "music=%s\n"
        "; 1 = new music of our own with adlib, cm32l and mt32 (emulated with Munt): on the\n"
        "; overland map after the game's own map tune, and inside the sites (where the\n"
        "; original is silent). 0 = only the music of the original. Extras > New music\n"
        "; in the game switches it.\n"
        "new_music=%d\n"
        "; Where the MT-32 music goes: emulated (Munt, needs the MT-32 ROM files) or the name\n"
        "; (or part of it) of a MIDI port, e.g. UM-ONE for a real MT-32. The MIDI ports of\n"
        "; this PC are listed in " LOG_NAME ".\n"
        "mt32_device=%s\n"
        "; Folder with the MT-32 and/or CM-32L ROM files. The ROMs are recognised by their\n"
        "; content, so the names of the files and folders do not matter. Empty = look next\n"
        "; to this program, in the game folder and the two folders above it, and in DOSBox\n"
        "; Staging's folder (%%LOCALAPPDATA%%\\DOSBox): in folders called mt32-roms, MT-32,\n"
        "; roms ... first, then two folders deep. Which ROMs were found is in the log.\n"
        "mt32_roms=%s\n"
        "; 1 = a pause after each SysEx message, which a real MT-32 of the first generation\n"
        "; needs (\"Exc. Buffer overflow\" otherwise). Only used for a MIDI port.\n"
        "mt32_rev0=%d\n"
        "; Volume of the emulated MT-32, in percent.\n"
        "music_volume=%d\n",
        music_names[SC.music], SC.new_music, SC.mt32_device, SC.mt32_roms, SC.mt32_rev0, SC.music_volume);
    fprintf(f,
        "; Sound effects with the MT-32 music. The game plays them on the extra sound effect\n"
        "; samples of a CM-32L / LAPC-I; an original MT-32 has none. Choices:\n"
        ";   auto  = as the synth used: cm32l for a CM-32L, mt32 for an MT-32 (also when\n"
        ";           music=cm32l but only the MT-32 ROM files are there)\n"
        ";   cm32l = what the synth plays itself (the CM-32L's samples; nothing on an MT-32)\n"
        ";   mt32  = sounds of the MT-32 drum kit instead (see mt32_effect_keys)\n"
        ";   ng    = the sound effects of shadow-sorcerer-NG (see ng_dir)\n"
        "mt32_effects=%s\n"
        "; For mt32: effect key:drum key. The game's effects are on keys 78 (hurt, death),\n"
        "; 80 (attack), 86 (spell), 96 (fireball), 98 (click) and 99 (explosion); drum keys\n"
        "; of the MT-32: 35/36 bass drum, 37 rim, 38/40 snare, 39 clap, 41-50 toms, 42/46\n"
        "; hi-hat, 49 crash, 51 ride, 54 tambourine, 56 cowbell, 60-66 bongos, congas and\n"
        "; timbales, 67/68 agogo, 69 cabasa, 70 maracas, 71/72 whistle, 73 vibraslap, 75 claves.\n"
        "mt32_effect_keys=%s\n"
        "; The music and sound effects of shadow-sorcerer-NG: title.ogg, overworld.ogg,\n"
        "; encounter.ogg, dungeon.ogg and arrow_hit.wav, menu.wav, hurt.wav, death.wav,\n"
        "; footstep.wav, attack_swing.wav, arrow_hit_plus2.wav, sling_stone.wav, fireball.wav,\n"
        "; spellcast.wav, explosion.wav (as in shadow-sorcerer-NG). They are not part of this\n"
        "; program. They are looked for in the game folder and its subfolders (up to 4 levels\n"
        "; down), e.g. the music in GAME\\ng\\music and the effects in GAME\\ng\\sfx, and in\n"
        "; a folder shadow-sorcerer-NG next to or above the game folder.\n"
        "; ng_dir = another folder to look in first (also with its subfolders).\n"
        "ng_dir=%s\n"
        "; Volume of the NG music and of the NG sound effects, in percent.\n"
        "ng_volume=%d\n"
        "effects_volume=%d\n",
        mt32fx_names[SC.mt32_effects], SC.mt32_effect_keys, SC.amiga_dir, SC.amiga_volume, SC.effects_volume);
}

static int ini_read(Config *c, const char *k, const char *v) {
    if (!strcasecmp(k, "cycles")) { double cy = atof(v); if (cy >= 1000) c->mips = cy / 1000.0; }   /* before 1.2.0 */
    else if (!strcasecmp(k, "move_speed")) SC.move_speed = atoi(v);
    else if (!strcasecmp(k, "map_speed")) SC.map_speed = atoi(v);
    else if (!strcasecmp(k, "spell_aim")) SC.spell_aim = !(!strcasecmp(v, "original") || !strcmp(v, "0"));
    else if (!strcasecmp(k, "fireball")) SC.fireball_target = !strcasecmp(v, "target") || !strcmp(v, "1");
    else if (!strcasecmp(k, "keep_facing")) SC.keep_facing = atoi(v) != 0;
    else if (!strcasecmp(k, "pathfinding"))
        SC.pathfinding = !strcasecmp(v, "original") || !strcmp(v, "0") ? 0 : !strcasecmp(v, "heroes") ? 1 : 3;
    else if (!strcasecmp(k, "panels")) SC.panels_parchment = strcasecmp(v, "grey") && strcasecmp(v, "gray");
    else if (!strcasecmp(k, "keyboard")) SC.keyboard_modern = strcasecmp(v, "original") && strcmp(v, "0");
    else if (!strcasecmp(k, "mouse")) { /* before 1.2.0: the mouse is always on */ }
    else if (!strcasecmp(k, "music")) {
        for (int i = 0; i < MUSIC_COUNT; i++) if (!strcasecmp(v, music_names[i])) SC.music = i;
        if (!strcasecmp(v, "amiga")) SC.music = MUSIC_AMIGA;
        if (SC.music == MUSIC_OPL3) { SC.music = MUSIC_ADLIB; SC.new_music = 1; }   /* opl3 (1.1.0 drafts) = adlib + new music */
    }
    else if (!strcasecmp(k, "new_music")) SC.new_music = atoi(v) != 0;
    else if (!strcasecmp(k, "mt32_device")) snprintf(SC.mt32_device, sizeof SC.mt32_device, "%s", v);
    else if (!strcasecmp(k, "mt32_roms")) snprintf(SC.mt32_roms, sizeof SC.mt32_roms, "%s", v);
    else if (!strcasecmp(k, "mt32_rev0")) SC.mt32_rev0 = atoi(v);
    else if (!strcasecmp(k, "mt32_model")) SC.mt32_model = !strcasecmp(v, "mt32") || !strcasecmp(v, "mt-32");
    else if (!strcasecmp(k, "music_volume")) SC.music_volume = atoi(v);
    else if (!strcasecmp(k, "mt32_effects")) {
        for (int i = 0; i < 4; i++) if (!strcasecmp(v, mt32fx_names[i])) SC.mt32_effects = i;
        if (!strcasecmp(v, "synth")) SC.mt32_effects = MT32FX_CM32L;   /* the names of 0.2.3 */
        if (!strcasecmp(v, "drums")) SC.mt32_effects = MT32FX_MT32;
        if (!strcasecmp(v, "amiga")) SC.mt32_effects = MT32FX_AMIGA;
    }
    else if (!strcasecmp(k, "mt32_effect_keys")) snprintf(SC.mt32_effect_keys, sizeof SC.mt32_effect_keys, "%s", v);
    else if (!strcasecmp(k, "amiga_dir") || !strcasecmp(k, "ng_dir")) snprintf(SC.amiga_dir, sizeof SC.amiga_dir, "%s", v);
    else if (!strcasecmp(k, "amiga_volume") || !strcasecmp(k, "ng_volume")) SC.amiga_volume = atoi(v);
    else if (!strcasecmp(k, "effects_volume")) SC.effects_volume = atoi(v);
    else if (!strcasecmp(k, "journal")) SC.journal_auto = atoi(v) != 0 && strcasecmp(v, "off");
    else if (!strcasecmp(k, "item_info")) SC.item_info = atoi(v) != 0 && strcasecmp(v, "off");
    else if (!strcasecmp(k, "spell_info")) SC.spell_info = atoi(v) != 0 && strcasecmp(v, "off");
    else if (!strcasecmp(k, "monster_info")) SC.monster_info = atoi(v) != 0 && strcasecmp(v, "off");
    else if (!strcasecmp(k, "hero_info")) SC.hero_info = atoi(v) != 0 && strcasecmp(v, "off");
    else if (!strcasecmp(k, "council_info")) SC.council_info = atoi(v) != 0 && strcasecmp(v, "off");
    else if (!strcasecmp(k, "time_info")) SC.time_info = atoi(v) != 0;
    else if (!strcasecmp(k, "terrain_panel")) SC.terrain_top = !strcasecmp(v, "top");
    else if (!strcasecmp(k, "terrain_info"))
        SC.terrain_info = !strcasecmp(v, "off") || !strcmp(v, "0") ? 0 : !strcasecmp(v, "click") ? 1 : 2;
    else if (!strcasecmp(k, "journal_seen")) snprintf(SC.journal_seen, sizeof SC.journal_seen, "%s", v);
    else return 0;
    if (SC.move_speed < 25) SC.move_speed = 25;
    if (SC.move_speed > 400) SC.move_speed = 400;
    if (SC.map_speed < 25) SC.map_speed = 25;
    if (SC.map_speed > 100) SC.map_speed = 100;
    return 1;
}

/* ------------------------------------------------------------------ files */
static int file_exists_ci(const char *dir, const char *name, char *out, size_t outsz) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e; int found = 0;
    while ((e = readdir(d)))
        if (!strcasecmp(e->d_name, name)) { if (out) snprintf(out, outsz, "%s/%s", dir, e->d_name); found = 1; break; }
    closedir(d);
    return found;
}
static int is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
/* the folder at or below root (at most "depth" levels down) that holds
 * "name"; shallow folders first */
static int find_below(const char *root, const char *name, int depth, char *out, size_t outsz) {
    if (file_exists_ci(root, name, NULL, 0)) { snprintf(out, outsz, "%s", root); return 1; }
    if (depth <= 0) return 0;
    for (int pass = 1; pass <= depth; pass++) {
        DIR *d = opendir(root);
        if (!d) return 0;
        struct dirent *e; int found = 0;
        while (!found && (e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            char sub[1400]; snprintf(sub, sizeof sub, "%s/%s", root, e->d_name);
            if (!is_dir(sub)) continue;
            found = find_below(sub, name, pass - 1, out, outsz);
        }
        closedir(d);
        if (found) return 1;
    }
    return 0;
}
/* The MT-32 / CM-32L ROMs, recognised by their content (core sound/roms.c),
 * so the names of the files and folders do not matter: in the folder in the
 * ini file, else next to the program, in the game folder and the two folders
 * above it, and in DOSBox Staging's folder; folders called mt32-roms, MT-32,
 * roms ... first, then any folder two levels deep (BloodNet Enhanced's
 * mt32-roms next to the game too). model: "cm32l" or "mt32" (the other is
 * taken when the wanted one is missing). */
static int find_roms(const char *gamedir, const char *model, RomSet *set) {
    char base[1100], cand[6][1300]; const char *roots[6]; int n = 0;
    host_path("", base, sizeof base);
    if (SC.mt32_roms[0]) snprintf(cand[n++], sizeof cand[0], "%s", SC.mt32_roms);
    else {
        snprintf(cand[n++], sizeof cand[0], "%s.", base);
        snprintf(cand[n++], sizeof cand[0], "%s", gamedir);
        snprintf(cand[n++], sizeof cand[0], "%s/..", gamedir);
        snprintf(cand[n++], sizeof cand[0], "%s/../..", gamedir);
        const char *la = getenv("LOCALAPPDATA");
        if (la) snprintf(cand[n++], sizeof cand[0], "%s/DOSBox", la);
    }
    for (int i = 0; i < n; i++) roots[i] = cand[i];
    return roms_find(ROMS_MT32, roots, n, model, set);
}
static int find_rom_dir(const char *gamedir, const char *model, char *out, size_t outsz) {
    static RomSet set;
    if (!find_roms(gamedir, model, &set)) return 0;
    snprintf(out, outsz, "%s", set.dir);
    return 1;
}

/* ------------------------------------------------------------------ the music */
/* What plays is decided once, before the game starts (build_args needs the
 * sound card): the NG files, the ROM files, then AdLib. */
static struct {
    int done, music, model, fx;
    char amiga_sfx[1400], amiga_mus[1400], rom_dir[1400], missing[64];
} MU;
static int device_emulated(void) { return !strcasecmp(SC.mt32_device, "emulated") || !SC.mt32_device[0]; }
static int device_none(void) { return !strcasecmp(SC.mt32_device, "none"); }   /* tests: the MIDI goes nowhere */
static void resolve_music(const char *gamedir) {
    if (MU.done) return;
    MU.done = 1;
    {   /* the NG files: in ng_dir, the game folder or a folder below either, or a
         * shadow-sorcerer-NG folder next to the game */
        char cand[3][1400]; int n = 0;
        if (SC.amiga_dir[0]) snprintf(cand[n++], sizeof cand[0], "%s", SC.amiga_dir);
        snprintf(cand[n++], sizeof cand[0], "%s", gamedir);
        snprintf(cand[n++], sizeof cand[0], "%s/../shadow-sorcerer-NG", gamedir);
        for (int i = 0; i < n; i++) {
            if (!MU.amiga_sfx[0]) find_below(cand[i], "hurt.wav", 4, MU.amiga_sfx, sizeof MU.amiga_sfx);
            if (!MU.amiga_mus[0]) find_below(cand[i], "overworld.ogg", 4, MU.amiga_mus, sizeof MU.amiga_mus);
        }
    }
    int mus = SC.music == MUSIC_OPL3 ? MUSIC_ADLIB : SC.music;
    MU.fx = SC.mt32_effects;
    MU.model = SC.mt32_model;
    if (mus == MUSIC_AMIGA && !MU.amiga_mus[0]) snprintf(MU.missing, sizeof MU.missing, "NG: files not found. ");
    if (mus == MUSIC_AUTO) mus = MU.amiga_mus[0] ? MUSIC_AMIGA : MUSIC_CM32L;
    if (mus == MUSIC_AMIGA && !MU.amiga_mus[0]) {
        mus = MUSIC_CM32L;
        if (MU.amiga_sfx[0]) MU.fx = MT32FX_AMIGA;   /* the effects that were found */
    }
    if (mus == MUSIC_CM32L) { mus = MUSIC_MT32; MU.model = 0; }
    else if (mus == MUSIC_MT32 && SC.music == MUSIC_MT32) MU.model = 1;
    if (mus == MUSIC_MT32 && device_emulated() && !find_rom_dir(gamedir, MU.model ? "mt32" : "cm32l", MU.rom_dir, sizeof MU.rom_dir)) {
        if (SC.music == MUSIC_MT32 || SC.music == MUSIC_CM32L)
            snprintf(MU.missing, sizeof MU.missing, "%s: ROMs not found. ", SC.music == MUSIC_CM32L ? "CM-32L" : "MT-32");
        mus = MUSIC_ADLIB;
    }
    MU.music = mus;
}

static void build_args(const Config *c, int joy, char *out, size_t n) {
    (void)joy;
    if (c->args[0]) { snprintf(out, n, "%s", c->args); return; }
    resolve_music(c->gamedir[0] ? c->gamedir : ".");
    snprintf(out, n, "%s", music_args[MU.music]);
}

/* the settings that work at once: at the start, and after a change in the
 * settings menu (the game waits while it is open) */
static void settings_apply(Machine *m) {
    m->music_volume = SC.music_volume;
    S.jr_auto = SC.journal_auto;
    S.new_music = SC.new_music;
    S.ii_enabled = SC.item_info;
    S.lore_spells = SC.spell_info;
    machine_panel_parchment = SC.panels_parchment;
    S.lore_monsters = SC.monster_info;
    S.hi_enabled = SC.hero_info;
    S.cv_info = SC.council_info;
    S.hx_on = SC.terrain_info;
    S.hx_top = SC.terrain_top;
    S.hx_clock = SC.time_info;
    S.move_speed = SC.move_speed;
    S.map_speed = SC.map_speed;
    S.pathfinding = SC.pathfinding;
    S.keep_facing = SC.keep_facing;
    machine_keys_modern(m, SC.keyboard_modern);
    S.fireball_target = SC.fireball_target;
    S.spell_aim = SC.spell_aim;
    S.sfx_volume = SC.effects_volume;
    S.am_volume = SC.amiga_volume;
}
static void menu_changed(Machine *m, const char *section, const char *key) {
    (void)key;
    if (!strcmp(section, "game")) settings_apply(m);
}
/* beside Music: whether its files are there, and what auto plays */
static const char *menu_note(const char *section, const char *key, const char *value) {
    if (strcmp(section, "game") || strcmp(key, "music")) return NULL;
    int autom = !strcmp(value, "auto"), cm = !strcmp(value, "cm32l");
    if (!strcmp(value, "ng") || (autom && MU.amiga_mus[0])) return autom ? "plays NG" : MU.amiga_mus[0] ? "files found" : "files not found";
    if (!autom && !cm && strcmp(value, "mt32")) return NULL;
    if (!device_emulated()) return "MIDI port";
    static RomSet set;
    const char *dir = host_config() && host_config()->gamedir[0] ? host_config()->gamedir : ".";
    int there = find_roms(dir, autom || cm ? "cm32l" : "mt32", &set);
    if (autom) return !there ? "plays AdLib" : set.cm32l ? "plays CM-32L" : "plays MT-32";
    return there && set.cm32l == cm ? "ROMs found" : "ROMs not found";
}

static void start(Machine *m, const Config *c) {
    resolve_music(m->gamedir);
    char smsg[1600] = "", sshort[200] = "", theme_dir[1400] = "";
    Synth *synth = NULL;
    if (MU.music == MUSIC_MT32 && !device_none()) {
        char err[512] = "";
        if (device_emulated()) {
            synth_set_mt32_model(MU.model);
            synth = synth_open(SYNTH_MT32EMU, MU.rom_dir, 44100, 0, err, sizeof err);
            if (synth) snprintf(theme_dir, sizeof theme_dir, "%s", MU.rom_dir);
        } else synth = synth_open(SYNTH_PORT, SC.mt32_device, 44100, SC.mt32_rev0, err, sizeof err);
        if (synth) snprintf(smsg, sizeof smsg, "Music: %s%s%s", synth_name(synth), theme_dir[0] ? ", ROM files from " : "", theme_dir);
        else {
            /* the game already runs with the MT-32 driver: its music is not heard */
            snprintf(smsg, sizeof smsg, "Music: %s", err);
            snprintf(MU.missing, sizeof MU.missing, "MT-32: MIDI port not found. ");
        }
        machine_set_synth(m, synth);
    } else if (MU.music == MUSIC_AMIGA) snprintf(smsg, sizeof smsg, "Music: NG, from %s", MU.amiga_mus);
    else if (MU.music == MUSIC_ADLIB) snprintf(smsg, sizeof smsg, "Music: AdLib (FM)");
    else if (MU.music == MUSIC_PCSPEAKER) snprintf(smsg, sizeof smsg, "Music: PC speaker");
    int nm = MU.music == MUSIC_ADLIB || (MU.music == MUSIC_MT32 && theme_dir[0]);
    snprintf(sshort, sizeof sshort, "%sMusic: %s%s", MU.missing, MU.music == MUSIC_AMIGA ? "NG"
             : MU.music == MUSIC_ADLIB ? "AdLib" : MU.music == MUSIC_PCSPEAKER ? "PC speaker"
             : synth && synth_kind(synth) == SYNTH_PORT ? "MIDI port" : synth && strstr(synth_name(synth), "CM-32L") ? "CM-32L" : "MT-32",
             !nm ? "" : SC.new_music ? ", New music: on" : ", New music: off");
    {   /* a log next to the program, for problem reports */
        char ports[1024]; synth_list_ports(ports, sizeof ports);
        machine_logf(m, 0, "Shadow Sorcerer Enhanced v" APP_VERSION " in %s: SHADOW %s\n", m->gamedir, c->args[0] ? c->args : music_args[MU.music]);
        machine_logf(m, 0, "MIDI ports: %s\n", ports[0] ? ports : "(none)");
        machine_logf(m, 0, "%s\n", smsg);
    }
    settings_apply(m);
    S.am_last_phase = S.am_last_map = -1;
    machine_sfx_set_map(m, SC.mt32_effect_keys);
    if (MU.music == MUSIC_AMIGA) {
        int ns = MU.amiga_sfx[0] ? machine_sfx_load(m, MU.amiga_sfx) : 0;
        int nt = machine_amiga_load_music(m, MU.amiga_mus);
        S.amiga_music = 1;
        S.sfx_mode = ns >= 5 ? SFX_AMIGA : SFX_SYNTH;   /* no effects found: the MT-32 driver's (unheard) */
        machine_logf(m, 0, "Amiga: %d music tracks, %d sound effects\n", nt, ns);
    } else if (MU.music == MUSIC_ADLIB) {   /* the game's AdLib music and effects, our pieces on OPL3 */
        machine_opl3_init(m);
    } else if (MU.music == MUSIC_MT32) {   /* the sound effects with the MT-32 music */
        if (theme_dir[0]) {   /* Munt: our own pieces on a second one, as with AdLib */
            char err[256];
            Synth *ts = synth_open(SYNTH_MT32EMU, theme_dir, 44100, 0, err, sizeof err);
            if (ts) machine_mt32_theme_init(m, ts);
        }
        int cm32l = device_emulated() ? synth && strstr(synth_name(synth), "CM-32L") != NULL : MU.model == 0;
        int mode = MU.fx;
        if (mode == MT32FX_AMIGA) {
            if (MU.amiga_sfx[0] && machine_sfx_load(m, MU.amiga_sfx) >= 5) S.sfx_mode = SFX_AMIGA;
            else mode = MT32FX_AUTO;
        }
        if (mode == MT32FX_CM32L) S.sfx_mode = SFX_SYNTH;
        else if (mode == MT32FX_MT32) S.sfx_mode = SFX_MT32_KEYS;
        else if (mode == MT32FX_AUTO) S.sfx_mode = cm32l ? SFX_SYNTH : SFX_MT32_KEYS;
        machine_logf(m, 0, "Effects: %s%s\n", S.sfx_mode == SFX_AMIGA ? "Amiga samples from " : S.sfx_mode == SFX_MT32_KEYS ? "MT-32 drum sounds" : "the synth's own",
                     S.sfx_mode == SFX_AMIGA ? MU.amiga_sfx : "");
    }
    for (const char *p = SC.journal_seen; *p; ) {
        int e = atoi(p);
        if (e >= 1 && e <= 21) S.jr_legacy |= 1u << e;
        while (*p && *p != ',') p++;
        if (*p) p++;
    }
    host_status(sshort);
}

/* ------------------------------------------------------------------ DOS */
static void dos_setup(Machine *m) {
    machine_enable_opl3(m);
    machine_enable_mpu(m);
    machine_enable_sb(m, 0x220, 7, 1);
    m->cpu.hook_n = 36;   /* the modules use address hooks 0-35 */
}

static void program_loaded(Machine *m, const char *name, uint16_t load_seg) {
    if (!strcasecmp(name, "GAME.EXE")) machine_journal_game_loaded(m, load_seg);
    machine_amiga_program(m, name);
}

static void addr_hook(Machine *m, int k) { (void)k; ss_hook(m, &m->cpu); }

/* the journal of each savegame, in "<savegame>.journal" beside it: written
 * after the game saves, read after the game loads */
static void file_event(Machine *m, int kind, const char *path, unsigned requested, unsigned done) {
    if (kind != FILE_CLOSED) return;
    const char *b = path;
    for (const char *p = path; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') b = p + 1;
    if (strncasecmp(b, "SAVEGAME.", 9)) return;
    char host[1400]; int exists = 0;
    if (host_resolve(m, path, host, sizeof host, &exists) < 0 || !exists) return;
    if (done >= 1024) machine_journal_savegame_written(m, host);
    else if (requested >= 1024) machine_journal_savegame_read(m, host);
}

static int midi_filter(Machine *m, uint8_t *msg, int len) { return machine_sfx_midi(m, msg, len); }
static void audio_mix(Machine *m, int32_t *mix, int n) { machine_opl3_render(m, mix, n); }
static void audio_frame(Machine *m, int *l, int *r) {
    int fx = machine_sfx_frame(m);
    *l += fx; *r += fx;
    machine_amiga_frame(m, l, r);
}

/* ------------------------------------------------------------------ input */
static int key_filter(Machine *m, int sc, int ext, int down) {
    if (machine_journal_input_key(m, sc, ext, down)) return 1;
    return machine_keys_key(m, sc, ext, down);
}
static int buttons_filter(Machine *m, int buttons) {
    S.host_buttons = buttons;
    buttons |= S.kbm_buttons;   /* Enter / keypad 5 / Backspace held (keyboard=modern) */
    buttons = machine_keys_buttons(m, buttons);   /* Shift+right / middle: the terrain panel */
    return machine_journal_filter_buttons(m, buttons);
}
static int shift_l, shift_r;
static int key(Machine *m, int sc, int down, int repeat, int mods) {
    (void)m; (void)repeat;
    if (sc == SC_LSHIFT) shift_l = down;
    else if (sc == SC_RSHIFT) shift_r = down;
    else { shift_l = shift_r = 0; if (mods & KMOD_SHIFT) shift_l = 1; }
    S.host_shift = shift_l || shift_r;
    return 0;
}
/* the game waits while the journal or the terrain panel is open */
static int paused(Machine *m) { (void)m; return S.journal || S.hx_open; }
static int tick(Machine *m) {
    machine_journal_tick(m);
    if (S.journal) return 1;
    machine_amiga_tick(m);
    machine_opl3_tick(m);
    return 0;
}

static void frame(Machine *m) {
    static double last_us = -1;
    double dt = last_us < 0 ? 0 : (m->time_us - last_us) / 1e6;
    if (S.journal || S.hx_open || dt < 0 || dt > 0.1) dt = S.journal || S.hx_open ? 0.016 : dt < 0 ? 0 : 0.1;
    last_us = m->time_us;
    machine_keys_tick(m, dt);
    if (S.hx_changed) {   /* Hex info, Time info or New music switched in the Extras menu: keep it */
        S.hx_changed = 0;
        SC.terrain_info = S.hx_on; SC.time_info = S.hx_clock; SC.new_music = S.new_music;
        host_ini_set("game", "terrain_info", S.hx_on >= 2 ? "hover" : S.hx_on ? "click" : "off");
        host_ini_set("game", "time_info", S.hx_clock ? "1" : "0");
        host_ini_set("game", "new_music", S.new_music ? "1" : "0");
    }
    if (S.kbm_moved) {   /* the Windows pointer follows, so the mouse goes on from there */
        S.kbm_moved = 0;
        host_warp_pointer(m->mouse_gfx / 320.0, m->mouse_gfy / 200.0);
    }
}

/* ------------------------------------------------------------------ picture */
/* SHADOW.COM (CS = INT F8h's segment) draws the pointer at 1D17h: it saves
 * 5 bytes x [377h] rows of the page in segment [336h] from offset [374h]
 * (40 bytes a line) to offset 1F40h of that segment, all four planes, sets
 * [376h] = 1 and draws the sprite ([380h]:[37Eh], x [382h], y [384h]);
 * 1DC6h puts the bytes back. The sprite's own mask says which pixels of the
 * page are the pointer. The monitor model (scan_display) shows the page as
 * the beam passed it, with the pointer the game had drawn there; the
 * pointer is kept as the monitor showed it and painted again over the
 * profile's panels. */
static uint8_t ega_pixel(Machine *m, uint32_t off, int x) {
    int bit = 7 - (x & 7), ci = 0;
    for (int p = 0; p < 4; p++) ci |= ((m->vram[p * 65536 + (off & 0xFFFF)] >> bit) & 1) << p;
    return (uint8_t)ci;
}
static void display_band(Machine *m, int y0, int y1, int band, int bands) {
    if (band == 1) S.ptr_h[0] = 0;
    do {
        if (m->vmode != 0x0D) break;
        uint32_t vec = m->mem[0xF8 * 4 + 2] | (m->mem[0xF8 * 4 + 3] << 8);
        const uint8_t *cs = m->mem + (vec << 4);
        static const uint8_t sig[] = {0x2E, 0x83, 0x3E, 0x86, 0x03, 0x00};
        if (vec < 0x50 || (vec << 4) + 0x2000 > 0xA0000 || memcmp(cs + 0x1D17, sig, sizeof sig) || !cs[0x376]) break;
        uint16_t seg = (uint16_t)(cs[0x336] | (cs[0x337] << 8));
        if (seg < 0xA000) break;
        uint32_t page = (uint32_t)(seg - 0xA000) << 4;
        if (page != m->disp_start) break;   /* not in the page on the screen */
        uint32_t at = cs[0x374] | (cs[0x375] << 8);
        int rows = cs[0x377], py = (int)(at / 40), px = (int)(at % 40) * 8;
        if (rows > 48) rows = 48;
        /* the sprite (1D97h -> 0E28h): 16 pixels a row, 8 bytes = 4 planes x 2;
         * a pixel is drawn where any plane has a bit (colour 0 = see-through) */
        int sx = (int16_t)(cs[0x382] | (cs[0x383] << 8));
        uint32_t spr = ((uint32_t)(cs[0x380] | (cs[0x381] << 8)) << 4) + (uint32_t)(cs[0x37E] | (cs[0x37F] << 8));
        if (spr + rows * 8 >= 0xA0000) break;
        uint16_t mask[48];
        for (int r = 0; r < rows; r++) {
            const uint8_t *q = m->mem + spr + r * 8;
            mask[r] = (uint16_t)(((q[0] | q[2] | q[4] | q[6]) << 8) | (q[1] | q[3] | q[5] | q[7]));
        }
        if (!S.ptr_h[0]) {
            memset(S.ptr_px[0], 0, sizeof S.ptr_px[0]);
            S.ptr_x[0] = px; S.ptr_y[0] = py;
        } else if (S.ptr_x[0] != px || S.ptr_y[0] != py) break;
        for (int r = 0; r < rows; r++) {
            int y = py + r;
            if (y < y0 || y >= y1 || y >= 200) continue;
            for (int x = 0; x < 40 && px + x < 320; x++) {
                int i = px + x - sx;   /* column in the 16-pixel sprite */
                if (i < 0 || i > 15 || !((mask[r] << i) & 0x8000)) continue;
                uint8_t now = ega_pixel(m, page + at + r * 40 + (x >> 3), x);
                S.ptr_px[0][r * 40 + x] = m->palette_rgba[m->attr[now] & 0x3F] | 0xFF000000u;
            }
            if (r + 1 > S.ptr_h[0]) S.ptr_h[0] = r + 1;
        }
    } while (0);
    if (band == bands) {   /* the last line is out: the retrace starts, with the next page */
        memcpy(S.ptr_px[1], S.ptr_px[0], sizeof S.ptr_px[0]);
        S.ptr_x[1] = S.ptr_x[0]; S.ptr_y[1] = S.ptr_y[0]; S.ptr_h[1] = S.ptr_h[0];
    }
}
static void pointer_paint(Machine *m, uint32_t *rgba, int w, int h) {
    (void)m;
    if (w != 320 || h != 200 || S.journal) return;
    for (int r = 0; r < S.ptr_h[1]; r++)
        for (int x = 0; x < 40; x++) {
            uint32_t c = S.ptr_px[1][r * 40 + x];
            int X = S.ptr_x[1] + x, Y = S.ptr_y[1] + r;
            if (c && X < w && Y < h) rgba[Y * w + X] = c;
        }
}
static void render_over(Machine *m, uint32_t *rgba, int w, int h) {
    machine_iteminfo_render(m, rgba, w, h);
    machine_heroinfo_render(m, rgba, w, h);
    machine_lore_render(m, rgba, w, h);
    machine_keys_render(m, rgba, w, h);
    machine_journal_render(m, rgba, w, h);
    if (m->disp_ok && !machine_raw_render) pointer_paint(m, rgba, w, h);
}

static void title(Machine *m, char *buf, size_t n) {
    (void)m;
    snprintf(buf, n, "%s", S.journal == 1 ? "Journal" : S.journal == 2 ? "Spell list" : S.journal == 3 ? "Bestiary" : S.journal == 4 ? S.tp_head : "");
}

/* ------------------------------------------------------------------ profile */
const GameInfo GAME = {
    .name = "Shadow Sorcerer Enhanced",
    .short_name = "shadow-sorcerer",
    .original = "Shadow Sorcerer (1991)",
    .exe = {"SHADOW.COM", NULL},
    .files_hint = "SHADOW.COM, GAME.EXE, INTRO.EXE and the .DAT files",
    .args_example = "V R",
    .sound_help = "; Sound: 1 = on (the music and effects: see music= above), 0 = off\n",
    .mips_help = "; Emulated CPU speed in million instructions per second (25 = a fast 486;\n"
                 "; Ctrl+F11 / Ctrl+F12 change it while playing and save it here).\n",
    .default_mips = 25,
    .cpu_model = 0,
    .pad_style = PAD_ACTION,
    .mouse_absolute = 1,
    .mouse_screen = 1,
    .io_read_us = 1.0, .io_write_us = 0.5,
    .scan_display = 1,
    .menu = ss_menu,
    .menu_theme = "amber",
    .menu_opacity = 90,
    .menu_custom = ss_menu_custom,
    .menu_actions = ss_menu_actions,
    .menu_changed = menu_changed,
    .menu_note = menu_note,
    .defaults = defaults,
    .start = start,
    .ini_write = ini_write,
    .ini_read = ini_read,
    .build_args = build_args,
    .key = key,
    .paused = paused,
    .frame = frame,
    .title = title,
    .addr_hook = addr_hook,
    .file_event = file_event,
    .dos_setup = dos_setup,
    .mcb_first = 0x00C0,
    .env_paras = -1,
    .blaster = "A220 I7 D1 T4",
    .audio_mix = audio_mix,
    .audio_frame = audio_frame,
    .program_loaded = program_loaded,
    .midi_filter = midi_filter,
    .display_band = display_band,
    .render_over = render_over,
    .key_filter = key_filter,
    .buttons_filter = buttons_filter,
    .tick = tick,
};
