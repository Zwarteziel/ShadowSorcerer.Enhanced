/* Shadow Sorcerer Enhanced - SDL3 frontend.
 * Runs the original Shadow Sorcerer (SSI / U.S. Gold, 1991) for MS-DOS in a
 * purpose-built PC emulation layer (from BloodNet Enhanced), with modern
 * display scaling, the CRT shaders of DOSBox Staging and MT-32 music.
 * GPL-3.0-or-later. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include "machine.h"
#include "hle.h"
#include "crt_gl.h"
#include "version.h"

#define APP_NAME "Shadow Sorcerer Enhanced"
#define INI_NAME "shadow-sorcerer-enhanced.ini"
#define LOG_NAME "shadow-sorcerer-enhanced.log"
#define GL_LOG_NAME "shadow-sorcerer-enhanced-gl.log"
#define GAME_PROGRAM "SHADOW.COM"

/* ------------------------------------------------------------------ config */
typedef struct {
    char gamedir[1024];   /* the game folder (SHADOW.COM, GAME.EXE, the .DAT files) */
    double cycles;        /* emulated instructions per millisecond */
    int move_speed;       /* movement speed in a site (dungeon, town, battlefield), percent */
    int map_speed;        /* pace of the overland map, percent */
    int pathfinding;      /* 3 smart, 1 heroes only, 0 original */
    int keep_facing;      /* heroes keep their direction after a fight */
    int keyboard_modern;  /* arrows/keypad move the pointer, Enter/keypad 5/Backspace click, the g fix */
    int fireball_target;  /* 1: a fireball bursts on the chosen point, not on a monster in its path */
    int spell_aim;        /* 1: charm/hold person, sleep and web take the clicked target */
    int fullscreen;
    int width, height;
    int scale_mode;       /* 0 nearest, 1 linear, 2 sharp */
    int aspect;           /* 1 = 4:3 */
    int integer_only;
    int shader;           /* SHADER_* */
    int white_point;
    int renderer_sdl;
    int sound;
    int volume;
    int mouse;
    int music;            /* MUSIC_* */
    int new_music;        /* our own pieces on the map and in the sites (AdLib, Munt) */
    char mt32_device[128];
    char mt32_roms[1024];
    int mt32_rev0, mt32_model;   /* 0 cm32l, 1 mt32 */
    int music_volume;
    int mt32_effects;     /* MT32FX_* */
    char mt32_effect_keys[256];
    char amiga_dir[1024];
    int effects_volume, amiga_volume;
    int journal_auto;     /* show a journal entry by itself after the game refers to it */
    char journal_seen[128];   /* the entries the game has referred to: "1,2,5" */
    int item_info;        /* a panel with the item's name and use beneath the item window */
    int spell_info, monster_info, hero_info;   /* the manual's descriptions of spells and monsters */
    int time_info;        /* the day and the hour while the pointer is on the time bar */
    int terrain_top;      /* hover panel at the top right instead of the bottom right */
    int terrain_info;     /* Shift+right click / middle button on the overland map: what lies there */
    int panels_parchment;   /* the colour of the journal and info panels */
} Config;
/* the sound card the game is started with: SHADOW V R / V A / V */
enum { MUSIC_MT32 = 0, MUSIC_ADLIB, MUSIC_PCSPEAKER, MUSIC_AMIGA, MUSIC_CM32L, MUSIC_AUTO, MUSIC_OPL3, MUSIC_COUNT };
static const char *music_names[] = {"mt32", "adlib", "pcspeaker", "ng", "cm32l", "auto", "opl3"};   /* "amiga" (before 0.3.9) is read as "ng" */
static const char *music_args[] = {"V R", "V A", "V", "V R", "V R", "V R", "V A"};   /* amiga: the MT-32 driver, whose MIDI goes nowhere */
/* the sound effects with the MT-32 music */
enum { MT32FX_AUTO = 0, MT32FX_CM32L, MT32FX_MT32, MT32FX_AMIGA };
static const char *mt32fx_names[] = {"auto", "cm32l", "mt32", "ng"};   /* "amiga" likewise */

static void config_defaults(Config *c) {
    memset(c, 0, sizeof *c);
    c->cycles = 25000;
    c->move_speed = 100;
    c->map_speed = 100;
    c->pathfinding = 3;
    c->keep_facing = 1;
    c->keyboard_modern = 1;
    c->spell_aim = 1;
    c->width = 1280; c->height = 960;
    c->scale_mode = 2;
    c->aspect = 1;
    c->shader = SHADER_CRT_AUTO;
    c->sound = 1;
    c->volume = 80;
    c->mouse = 1;
    c->music = MUSIC_AUTO;
    c->new_music = 0;   /* Vincent: off in a new installation */
    strcpy(c->mt32_device, "emulated");
    c->mt32_rev0 = 1;
    c->mt32_model = 0;   /* CM-32L: the game's sound effects are its extra samples (rhythm keys 77 and up) */
    c->music_volume = 100;
    c->journal_auto = 1;
    c->item_info = 1;
    c->spell_info = 1;
    c->panels_parchment = 1;
    c->monster_info = 1;
    c->hero_info = 1;
    c->terrain_info = 1;   /* Vincent: hex info (hover) and time info off in a new installation */
    c->time_info = 0;
    strcpy(c->mt32_effect_keys, "78:41 80:37 86:73 96:49 98:75 99:36");
    c->effects_volume = 25;
    c->amiga_volume = 50;
}

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}
static int shader_from_str(const char *v) {
    if (!SDL_strcasecmp(v, "none") || !SDL_strcasecmp(v, "off")) return SHADER_NONE;
    if (!SDL_strcasecmp(v, "crt-1080p")) return SHADER_CRT_1080P;
    if (!SDL_strcasecmp(v, "crt-1440p")) return SHADER_CRT_1440P;
    if (!SDL_strcasecmp(v, "crt-4k")) return SHADER_CRT_4K;
    return SHADER_CRT_AUTO;
}
static const char *shader_to_str(int s) {
    switch (s) { case SHADER_NONE: return "none"; case SHADER_CRT_1080P: return "crt-1080p"; case SHADER_CRT_1440P: return "crt-1440p"; case SHADER_CRT_4K: return "crt-4k"; default: return "crt-auto"; }
}
static const char *scale_to_str(int s) { return s == 0 ? "nearest" : s == 1 ? "linear" : "sharp"; }

static void config_write(const char *path, const Config *c) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "; " APP_NAME " v" APP_VERSION " settings\n");
    fprintf(f, "; Lines starting with ; are comments. Delete this file to get the defaults back.\n\n");
    fprintf(f, "[game]\n");
    fprintf(f, "; Folder of the game (SHADOW.COM, GAME.EXE and the .DAT files). Empty = the folder\n");
    fprintf(f, "; of this program.\n");
    fprintf(f, "gamedir=%s\n", c->gamedir);
    fprintf(f, "; Speed of the emulated PC in instructions per millisecond (25000 = a fast 486).\n");
    fprintf(f, "; Ctrl+F11 / Ctrl+F12 change it while playing.\n");
    fprintf(f, "cycles=%.0f\n", c->cycles);
    fprintf(f, "; Movement speed in percent (100 = as the original game, 25-400). Higher makes\n");
    fprintf(f, "; heroes, monsters, missiles and spells move faster in the dungeons, towns and\n");
    fprintf(f, "; battlefields. The game's turns there go faster as a whole, so fights and spell\n");
    fprintf(f, "; durations speed up with it; music, sound effects, text windows and the overland\n");
    fprintf(f, "; map do not. The original game's F9 (faster) and F10 (slower) work on top of it.\n");
    fprintf(f, "move_speed=%d\n", c->move_speed);
    fprintf(f, "; Pace of the overland map in percent (100 = as now, 25-100). Lower makes the\n");
    fprintf(f, "; game clock, day and night and the other parties on the map go slower in real\n");
    fprintf(f, "; time, as on a slower PC of the time; the game's own timing (travel time, the\n");
    fprintf(f, "; days the refugees have) stays the same.\n");
    fprintf(f, "map_speed=%d\n", c->map_speed);
    fprintf(f, "; Pathfinding in the dungeons, towns and battlefields. smart: heroes find a\n");
    fprintf(f, "; way around walls and pillars to the cell you click (and when they follow the\n");
    fprintf(f, "; leader), and monsters' route search is repaired. heroes: only the heroes.\n");
    fprintf(f, "; original: as the original game (heroes walk straight and stop at a wall).\n");
    fprintf(f, "pathfinding=%s\n", c->pathfinding == 3 ? "smart" : c->pathfinding == 1 ? "heroes" : "original");
    fprintf(f, "; 1: when no enemy is left, heroes that stand still keep facing the way they\n");
    fprintf(f, "; last faced; they turn again when they walk or a new fight starts. 0: as the\n");
    fprintf(f, "; original game, where they sometimes turn round after a fight.\n");
    fprintf(f, "keep_facing=%d\n", c->keep_facing);
    fprintf(f, "; Where a Fire Ball bursts. original: on the first monster in its path, as the\n");
    fprintf(f, "; original game and the AD&D 2nd edition rules have it (and on a wall in the way).\n");
    fprintf(f, "; target: it flies past monsters and bursts on the point you chose (a wall in\n");
    fprintf(f, "; the way still stops it). Mind the blast: it burns heroes near that point too.\n");
    fprintf(f, "fireball=%s\n", c->fireball_target ? "target" : "original");
    fprintf(f, "; Charm Person, Hold Person, Sleep and Web. target: they pass the monsters in\n");
    fprintf(f, "; the way and take the monster you click (or the first one at or behind the\n");
    fprintf(f, "; floor you click), as AD&D lets the caster choose the target. original: they\n");
    fprintf(f, "; take the first monster in their path, as the original game.\n");
    fprintf(f, "spell_aim=%s\n\n", c->spell_aim ? "target" : "original");
    fprintf(f, "[display]\n");
    fprintf(f, "; Start in full screen (Alt+Enter or F11 switches).\n");
    fprintf(f, "fullscreen=%d\n", c->fullscreen);
    fprintf(f, "; Window size at start.\n");
    fprintf(f, "width=%d\nheight=%d\n", c->width, c->height);
    fprintf(f, "; CRT shader of DOSBox Staging: crt-auto (chooses by window size), crt-1080p,\n");
    fprintf(f, "; crt-1440p, crt-4k or none. Ctrl+F6 switches it on and off.\n");
    fprintf(f, "shader=%s\n", shader_to_str(c->shader));
    fprintf(f, "; Scaling without CRT shader: sharp (crisp pixels, smooth edges), nearest or linear.\n");
    fprintf(f, "scale=%s\n", scale_to_str(c->scale_mode));
    fprintf(f, "; 1 = 4:3 picture as on a monitor of 1991, 0 = square pixels.\n");
    fprintf(f, "aspect=%d\n", c->aspect);
    fprintf(f, "; 1 = only whole-number scaling.\n");
    fprintf(f, "integer_scaling=%d\n", c->integer_only);
    fprintf(f, "; White point of the CRT colours in kelvin (6500 = neutral), 0 = as a VGA monitor.\n");
    fprintf(f, "white_point=%d\n", c->white_point);
    fprintf(f, "; Colour of the journal and of the item, spell and monster panels: parchment or grey.\n");
    fprintf(f, "panels=%s\n", c->panels_parchment ? "parchment" : "grey");
    fprintf(f, "; renderer=opengl (CRT shaders) or sdl (no shaders, for PCs without OpenGL 3.3).\n");
    fprintf(f, "renderer=%s\n\n", c->renderer_sdl ? "sdl" : "opengl");
    fprintf(f, "[sound]\n");
    fprintf(f, "; 1 = sound on, 0 = off.\n");
    fprintf(f, "sound=%d\n", c->sound);
    fprintf(f, "; Volume 0-100.\n");
    fprintf(f, "volume=%d\n\n", c->volume);
    fprintf(f, "[music]\n");
    fprintf(f, "; The music (and with it the sound effects):\n");
    fprintf(f, ";   auto      = the first that can play: ng (its files), cm32l, mt32 (their ROM\n");
    fprintf(f, ";               files), otherwise adlib\n");
    fprintf(f, ";   ng        = the music and sound effects of shadow-sorcerer-NG (music made by\n");
    fprintf(f, ";               Nancy Sadkov with the AI music generator YuE, not the original's),\n");
    fprintf(f, ";               from your own files (see ng_dir)\n");
    fprintf(f, ";   cm32l     = Roland CM-32L / LAPC-I (needs its ROM files; plays the game's sound\n");
    fprintf(f, ";               effects too, on its extra samples)\n");
    fprintf(f, ";   mt32      = Roland MT-32 (needs its ROM files; sound effects: see mt32_effects)\n");
    fprintf(f, ";   adlib     = AdLib FM music and effects (needs no files)\n");
    fprintf(f, ";   pcspeaker = the PC speaker\n");
    fprintf(f, "; cm32l and mt32 take the other set of ROM files when theirs are missing, then adlib.\n");
    fprintf(f, "; With a MIDI port (mt32_device) they say which device is connected there.\n");
    fprintf(f, "music=%s\n", music_names[c->music]);
    fprintf(f, "; 1 = new music of our own with adlib, cm32l and mt32 (emulated with Munt): on the\n");
    fprintf(f, "; overland map after the game's own map tune, and inside the sites (where the\n");
    fprintf(f, "; original is silent). 0 = only the music of the original. Extras > New music\n");
    fprintf(f, "; in the game switches it.\n");
    fprintf(f, "new_music=%d\n", c->new_music);
    fprintf(f, "; Where the MT-32 music goes: emulated (Munt, needs the MT-32 ROM files) or the name\n");
    fprintf(f, "; (or part of it) of a MIDI port, e.g. UM-ONE for a real MT-32. The MIDI ports of\n");
    fprintf(f, "; this PC are listed in " LOG_NAME ".\n");
    fprintf(f, "mt32_device=%s\n", c->mt32_device);
    fprintf(f, "; Folder with the ROM files (MT32_CONTROL.ROM, MT32_PCM.ROM and/or the CM-32L ones).\n");
    fprintf(f, "; Empty = look for a folder mt32-roms next to this program, in the game folder and\n");
    fprintf(f, "; the two folders above it, and in DOSBox Staging's folder (%%LOCALAPPDATA%%\\DOSBox\\\n");
    fprintf(f, "; mt32-roms); then for the ROM files loose in the game folder or next to this program.\n");
    fprintf(f, "mt32_roms=%s\n", c->mt32_roms);
    fprintf(f, "; 1 = a pause after each SysEx message, which a real MT-32 of the first generation\n");
    fprintf(f, "; needs (\"Exc. Buffer overflow\" otherwise). Only used for a MIDI port.\n");
    fprintf(f, "mt32_rev0=%d\n", c->mt32_rev0);
    fprintf(f, "; Volume of the emulated MT-32, in percent.\n");
    fprintf(f, "music_volume=%d\n", c->music_volume);
    fprintf(f, "; Sound effects with the MT-32 music. The game plays them on the extra sound effect\n");
    fprintf(f, "; samples of a CM-32L / LAPC-I; an original MT-32 has none. Choices:\n");
    fprintf(f, ";   auto  = as the synth used: cm32l for a CM-32L, mt32 for an MT-32 (also when\n");
    fprintf(f, ";           music=cm32l but only the MT-32 ROM files are there)\n");
    fprintf(f, ";   cm32l = what the synth plays itself (the CM-32L's samples; nothing on an MT-32)\n");
    fprintf(f, ";   mt32  = sounds of the MT-32 drum kit instead (see mt32_effect_keys)\n");
    fprintf(f, ";   ng    = the sound effects of shadow-sorcerer-NG (see ng_dir)\n");
    fprintf(f, "mt32_effects=%s\n", mt32fx_names[c->mt32_effects]);
    fprintf(f, "; For mt32: effect key:drum key. The game's effects are on keys 78 (hurt, death),\n");
    fprintf(f, "; 80 (attack), 86 (spell), 96 (fireball), 98 (click) and 99 (explosion); drum keys\n");
    fprintf(f, "; of the MT-32: 35/36 bass drum, 37 rim, 38/40 snare, 39 clap, 41-50 toms, 42/46\n");
    fprintf(f, "; hi-hat, 49 crash, 51 ride, 54 tambourine, 56 cowbell, 60-66 bongos, congas and\n");
    fprintf(f, "; timbales, 67/68 agogo, 69 cabasa, 70 maracas, 71/72 whistle, 73 vibraslap, 75 claves.\n");
    fprintf(f, "mt32_effect_keys=%s\n", c->mt32_effect_keys);
    fprintf(f, "; The music and sound effects of shadow-sorcerer-NG: title.ogg, overworld.ogg,\n");
    fprintf(f, "; encounter.ogg, dungeon.ogg and arrow_hit.wav, menu.wav, hurt.wav, death.wav,\n");
    fprintf(f, "; footstep.wav, attack_swing.wav, arrow_hit_plus2.wav, sling_stone.wav, fireball.wav,\n");
    fprintf(f, "; spellcast.wav, explosion.wav (as in shadow-sorcerer-NG). They are not part of this\n");
    fprintf(f, "; program. They are looked for in the game folder and its subfolders (up to 4 levels\n");
    fprintf(f, "; down), e.g. the music in GAME\\ng\\music and the effects in GAME\\ng\\sfx, and in\n");
    fprintf(f, "; a folder shadow-sorcerer-NG next to or above the game folder.\n");
    fprintf(f, "; ng_dir = another folder to look in first (also with its subfolders).\n");
    fprintf(f, "ng_dir=%s\n", c->amiga_dir);
    fprintf(f, "; Volume of the NG music and of the NG sound effects, in percent.\n");
    fprintf(f, "ng_volume=%d\n", c->amiga_volume);
    fprintf(f, "effects_volume=%d\n\n", c->effects_volume);
    fprintf(f, "[input]\n");
    fprintf(f, "; 1 = the Windows mouse moves the game's pointer.\n");
    fprintf(f, "mouse=%d\n", c->mouse);
    fprintf(f, "; Playing with the keyboard. modern: the arrow keys and the keypad move the\n");
    fprintf(f, "; pointer, slowly at first and faster while held; Enter and keypad 5 are the\n");
    fprintf(f, "; left mouse button, Backspace the right one (hold them to drag). While you type\n");
    fprintf(f, "; a savegame name, Enter and Backspace stay keys. Keypad minus and plus click as\n");
    fprintf(f, "; before. The letter keys stay as in the manual (h melee, r ranged, s cast,\n");
    fprintf(f, "; i look, t take, c talk, w walk, p party move, a auto combat, g give, m memorize;\n");
    fprintf(f, "; F1-F4 pick the hero they act on); g no longer also orders a melee attack.\n");
    fprintf(f, "; original: as the original game (the pointer moves 4 pixels a step, only keypad\n");
    fprintf(f, "; minus and plus click, g is followed by a melee order).\n");
    fprintf(f, "keyboard=%s\n\n", c->keyboard_modern ? "modern" : "original");
    fprintf(f, "[journal]\n");
    fprintf(f, "; The journal entries of the manual. When the game says \"Read Journal Entry 2\",\n");
    fprintf(f, "; the entry follows on screen (1) or only on J (0). J opens the journal any time;\n");
    fprintf(f, "; Left/Right go through the entries the game has referred to so far.\n");
    fprintf(f, "journal=%d\n", c->journal_auto);
    fprintf(f, "; The entries the game has referred to are kept with each savegame, in\n");
    fprintf(f, "; SAVEGAME._A_.journal and so on. A new game starts with an empty journal.\n");
    if (c->journal_seen[0]) {
        fprintf(f, "; From before 0.2.7: the entries for savegames that have no journal file yet.\n");
        fprintf(f, "journal_seen=%s\n", c->journal_seen);
    }
    fprintf(f, "\n[items]\n");
    fprintf(f, "; 1 = while the item window is open (Take, a hero's items, a chest), a panel\n");
    fprintf(f, "; beneath it gives the item's name, what it does and its weight.\n");
    fprintf(f, "item_info=%d\n", c->item_info);
    fprintf(f, "; 1 = a right click on a spell in the Cast or Memorize menu shows the spell's\n");
    fprintf(f, "; description from the manual. The game waits; a click or key goes on.\n");
    fprintf(f, "spell_info=%d\n", c->spell_info);
    fprintf(f, "; 1 = a right click on a monster shows its entry of the manual's bestiary\n");
    fprintf(f, "; (instead of ordering the hero there). The game waits meanwhile.\n");
    fprintf(f, "monster_info=%d\n", c->monster_info);
    fprintf(f, "; 1 = in the Party list (on the map at the refugees' camp: all heroes there)\n");
    fprintf(f, "; the hero under the pointer's values are shown beside the list.\n");
    fprintf(f, "hero_info=%d\n", c->hero_info);
    fprintf(f, "; What lies on a hex of the overland map and how long the party needs to get\n");
    fprintf(f, "; there. hover: shown in a corner of the screen while the pointer is\n");
    fprintf(f, "; on the hex; Shift + left click (or the middle mouse button) also shows it in a\n");
    fprintf(f, "; window, while the game waits. click: only the window. off: neither. A plain\n");
    fprintf(f, "; left click still sends the party, a right click still scouts.\n");
    fprintf(f, "; Extras > Hex info in the game switches between hover and click.\n");
    fprintf(f, "terrain_info=%s\n", c->terrain_info >= 2 ? "hover" : c->terrain_info ? "click" : "off");
    fprintf(f, "; Where the hover panel is: bottom (bottom right) or top (top right, under the\n");
    fprintf(f, "; time bar). It moves to the left corner while the pointer is in its way.\n");
    fprintf(f, "terrain_panel=%s\n", c->terrain_top ? "top" : "bottom");
    fprintf(f, "; 1 = with the pointer on the time bar of the overland map, the same panel gives\n");
    fprintf(f, "; the day and the hour. Extras > Time info in the game switches it.\n");
    fprintf(f, "time_info=%d\n", c->time_info);
    fclose(f);
}

static Config ini_cfg;   /* the settings as read from the ini file, for writing it back */

static void config_load(Config *c, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[1200];
    while (fgets(line, sizeof line, f)) {
        char *t = trim(line);
        if (!*t || *t == ';' || *t == '[') continue;
        char *eq = strchr(t, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = trim(t), *v = trim(eq + 1);
        if (!SDL_strcasecmp(k, "gamedir")) snprintf(c->gamedir, sizeof c->gamedir, "%s", v);
        else if (!SDL_strcasecmp(k, "cycles")) c->cycles = atof(v);
        else if (!SDL_strcasecmp(k, "move_speed")) c->move_speed = atoi(v);
        else if (!SDL_strcasecmp(k, "map_speed")) c->map_speed = atoi(v);
        else if (!SDL_strcasecmp(k, "spell_aim"))
            c->spell_aim = !(!SDL_strcasecmp(v, "original") || !SDL_strcmp(v, "0"));
        else if (!SDL_strcasecmp(k, "fireball"))
            c->fireball_target = !SDL_strcasecmp(v, "target") || !SDL_strcmp(v, "1");
        else if (!SDL_strcasecmp(k, "keep_facing")) c->keep_facing = atoi(v) != 0;
        else if (!SDL_strcasecmp(k, "pathfinding"))
            c->pathfinding = !SDL_strcasecmp(v, "original") || !SDL_strcmp(v, "0") ? 0 : !SDL_strcasecmp(v, "heroes") ? 1 : 3;
        else if (!SDL_strcasecmp(k, "fullscreen")) c->fullscreen = atoi(v);
        else if (!SDL_strcasecmp(k, "width")) c->width = atoi(v);
        else if (!SDL_strcasecmp(k, "height")) c->height = atoi(v);
        else if (!SDL_strcasecmp(k, "shader")) c->shader = shader_from_str(v);
        else if (!SDL_strcasecmp(k, "scale")) c->scale_mode = !SDL_strcasecmp(v, "nearest") ? 0 : !SDL_strcasecmp(v, "linear") ? 1 : 2;
        else if (!SDL_strcasecmp(k, "aspect")) c->aspect = atoi(v);
        else if (!SDL_strcasecmp(k, "integer_scaling")) c->integer_only = atoi(v);
        else if (!SDL_strcasecmp(k, "white_point")) c->white_point = atoi(v);
        else if (!SDL_strcasecmp(k, "panels")) c->panels_parchment = SDL_strcasecmp(v, "grey") && SDL_strcasecmp(v, "gray");
        else if (!SDL_strcasecmp(k, "renderer")) c->renderer_sdl = !SDL_strcasecmp(v, "sdl");
        else if (!SDL_strcasecmp(k, "sound")) c->sound = atoi(v);
        else if (!SDL_strcasecmp(k, "volume")) c->volume = atoi(v);
        else if (!SDL_strcasecmp(k, "mouse")) c->mouse = atoi(v);
        else if (!SDL_strcasecmp(k, "keyboard")) c->keyboard_modern = SDL_strcasecmp(v, "original") && SDL_strcmp(v, "0");
        else if (!SDL_strcasecmp(k, "music")) {
            for (int i = 0; i < MUSIC_COUNT; i++) if (!SDL_strcasecmp(v, music_names[i])) c->music = i;
            if (!SDL_strcasecmp(v, "amiga")) c->music = MUSIC_AMIGA;
            if (c->music == MUSIC_OPL3) { c->music = MUSIC_ADLIB; c->new_music = 1; }   /* opl3 (1.1.0 drafts) = adlib + new music */
        }
        else if (!SDL_strcasecmp(k, "new_music")) c->new_music = atoi(v) != 0;
        else if (!SDL_strcasecmp(k, "mt32_device")) snprintf(c->mt32_device, sizeof c->mt32_device, "%s", v);
        else if (!SDL_strcasecmp(k, "mt32_roms")) snprintf(c->mt32_roms, sizeof c->mt32_roms, "%s", v);
        else if (!SDL_strcasecmp(k, "mt32_rev0")) c->mt32_rev0 = atoi(v);
        else if (!SDL_strcasecmp(k, "mt32_model")) c->mt32_model = !SDL_strcasecmp(v, "mt32") || !SDL_strcasecmp(v, "mt-32");
        else if (!SDL_strcasecmp(k, "music_volume")) c->music_volume = atoi(v);
        else if (!SDL_strcasecmp(k, "mt32_effects")) {
            for (int i = 0; i < 4; i++) if (!SDL_strcasecmp(v, mt32fx_names[i])) c->mt32_effects = i;
            if (!SDL_strcasecmp(v, "synth")) c->mt32_effects = MT32FX_CM32L;   /* the names of 0.2.3 */
            if (!SDL_strcasecmp(v, "drums")) c->mt32_effects = MT32FX_MT32;
            if (!SDL_strcasecmp(v, "amiga")) c->mt32_effects = MT32FX_AMIGA;   /* the name before 0.3.9 */
        }
        else if (!SDL_strcasecmp(k, "mt32_effect_keys")) snprintf(c->mt32_effect_keys, sizeof c->mt32_effect_keys, "%s", v);
        else if (!SDL_strcasecmp(k, "amiga_dir") || !SDL_strcasecmp(k, "ng_dir")) snprintf(c->amiga_dir, sizeof c->amiga_dir, "%s", v);
        else if (!SDL_strcasecmp(k, "amiga_volume") || !SDL_strcasecmp(k, "ng_volume")) c->amiga_volume = atoi(v);
        else if (!SDL_strcasecmp(k, "effects_volume")) c->effects_volume = atoi(v);
        else if (!SDL_strcasecmp(k, "journal")) c->journal_auto = atoi(v) != 0 && SDL_strcasecmp(v, "off");
        else if (!SDL_strcasecmp(k, "item_info")) c->item_info = atoi(v) != 0 && SDL_strcasecmp(v, "off");
        else if (!SDL_strcasecmp(k, "spell_info")) c->spell_info = atoi(v) != 0 && SDL_strcasecmp(v, "off");
        else if (!SDL_strcasecmp(k, "monster_info")) c->monster_info = atoi(v) != 0 && SDL_strcasecmp(v, "off");
        else if (!SDL_strcasecmp(k, "hero_info")) c->hero_info = atoi(v) != 0 && SDL_strcasecmp(v, "off");
        else if (!SDL_strcasecmp(k, "time_info")) c->time_info = atoi(v) != 0;
        else if (!SDL_strcasecmp(k, "terrain_panel")) c->terrain_top = !SDL_strcasecmp(v, "top");
        else if (!SDL_strcasecmp(k, "terrain_info"))
            c->terrain_info = !SDL_strcasecmp(v, "off") || !SDL_strcmp(v, "0") ? 0 : !SDL_strcasecmp(v, "click") ? 1 : 2;
        else if (!SDL_strcasecmp(k, "journal_seen")) snprintf(c->journal_seen, sizeof c->journal_seen, "%s", v);
    }
    fclose(f);
    if (c->cycles < 1000) c->cycles = 1000;
    if (c->cycles > 200000) c->cycles = 200000;
    if (c->move_speed < 25) c->move_speed = 25;
    if (c->move_speed > 400) c->move_speed = 400;
    if (c->map_speed < 25) c->map_speed = 25;
    if (c->map_speed > 100) c->map_speed = 100;
    if (c->width < 320) c->width = 320;
    if (c->height < 200) c->height = 200;
    if (c->volume < 0) c->volume = 0;
    if (c->volume > 100) c->volume = 100;
}

/* change one key in the ini file, keeping everything else */
static void ini_set(const char *path, const char *section, const char *key, const char *value) {
    FILE *f = fopen(path, "r");
    static char buf[65536]; size_t n = 0;
    if (f) { n = fread(buf, 1, sizeof buf - 1, f); fclose(f); }
    buf[n] = 0;
    static char out[70000]; size_t o = 0;
    char cur[64] = ""; int done = 0, in_sec = 0;
    char *line = buf;
    while (*line) {
        char *nl = strchr(line, '\n');
        size_t len = nl ? (size_t)(nl - line + 1) : strlen(line);
        char tmp[512]; size_t tl = len < sizeof tmp - 1 ? len : sizeof tmp - 1;
        memcpy(tmp, line, tl); tmp[tl] = 0;
        char *t = trim(tmp);
        if (*t == '[') {
            if (in_sec && !done) { o += (size_t)snprintf(out + o, sizeof out - o, "%s=%s\n", key, value); done = 1; }
            snprintf(cur, sizeof cur, "%s", t + 1); char *e = strchr(cur, ']'); if (e) *e = 0;
            in_sec = !SDL_strcasecmp(cur, section);
        } else if (in_sec && !done) {
            char *eq = strchr(t, '=');
            if (eq && *t != ';') {
                *eq = 0;
                if (!SDL_strcasecmp(trim(t), key)) {
                    o += (size_t)snprintf(out + o, sizeof out - o, "%s=%s\n", key, value); done = 1;
                    line += len; continue;
                }
            }
        }
        if (o + len < sizeof out) { memcpy(out + o, line, len); o += len; }
        line += len;
    }
    if (!done) {
        if (!in_sec) o += (size_t)snprintf(out + o, sizeof out - o, "%s[%s]\n", (o && out[o - 1] != '\n') ? "\n" : "", section);
        o += (size_t)snprintf(out + o, sizeof out - o, "%s=%s\n", key, value);
    }
    f = fopen(path, "w");
    if (f) { fwrite(out, 1, o, f); fclose(f); }
}

/* ------------------------------------------------------------------ files */
static int file_exists_ci(const char *dir, const char *name, char *out, size_t outsz) {
    int n = 0;
    char **list = SDL_GlobDirectory(dir, NULL, SDL_GLOB_CASEINSENSITIVE, &n);
    int found = 0;
    for (int i = 0; list && i < n; i++)
        if (!SDL_strcasecmp(list[i], name)) { snprintf(out, outsz, "%s/%s", dir, list[i]); found = 1; break; }
    SDL_free(list);
    return found;
}
/* the folder at or below root (at most "depth" levels down) that holds "name";
 * shallow folders first */
static int find_below(const char *root, const char *name, int depth, char *out, size_t outsz) {
    char t[1600];
    if (file_exists_ci(root, name, t, sizeof t)) { snprintf(out, outsz, "%s", root); return 1; }
    if (depth <= 0) return 0;
    int n = 0;
    char **list = SDL_GlobDirectory(root, NULL, 0, &n);
    int found = 0;
    for (int pass = 1; pass <= depth && !found; pass++)
        for (int i = 0; list && i < n && !found; i++) {
            char sub[1400]; SDL_PathInfo info;
            if (list[i][0] == '.') continue;
            snprintf(sub, sizeof sub, "%s/%s", root, list[i]);
            if (!SDL_GetPathInfo(sub, &info) || info.type != SDL_PATHTYPE_DIRECTORY) continue;
            found = find_below(sub, name, pass - 1, out, outsz);
        }
    SDL_free(list);
    return found;
}
/* the game folder at or below root: a folder with both SHADOW.COM and GAME.EXE.
 * Lets the program sit in the top folder of a GOG (GAME/SHADOW) or Steam
 * (games/Shadow Sorcerer/GAME/SHADOW) installation; shallow folders first */
static int find_game_below(const char *root, int depth, char *out, size_t outsz) {
    char t[1600];
    if (file_exists_ci(root, GAME_PROGRAM, t, sizeof t) && file_exists_ci(root, "GAME.EXE", t, sizeof t)) { snprintf(out, outsz, "%s", root); return 1; }
    if (depth <= 0) return 0;
    int n = 0;
    char **list = SDL_GlobDirectory(root, NULL, 0, &n);
    int found = 0;
    for (int pass = 1; pass <= depth && !found; pass++)
        for (int i = 0; list && i < n && !found; i++) {
            char sub[1400]; SDL_PathInfo info;
            if (list[i][0] == '.' || list[i][0] == '_') continue;
            snprintf(sub, sizeof sub, "%s/%s", root, list[i]);
            if (!SDL_GetPathInfo(sub, &info) || info.type != SDL_PATHTYPE_DIRECTORY) continue;
            found = find_game_below(sub, pass - 1, out, outsz);
        }
    SDL_free(list);
    return found;
}
/* a ROM folder: the one in the ini file, or "name" (mt32-roms / soundcanvas-roms)
 * next to the program, in the game folder or above it, or in DOSBox Staging's
 * folder. probe(dir) says whether a folder is the right one. */
static int find_rom_dir(const char *base, const char *gamedir, const char *given, const char *name,
                        int (*probe)(const char *, char *, size_t, const char *), const char *arg, char *out, size_t outsz) {
    char cand[10][1300]; int n = 0;
    if (given && given[0]) snprintf(cand[n++], sizeof cand[0], "%s", given);
    else {
        snprintf(cand[n++], sizeof cand[0], "%s%s", base, name);
        snprintf(cand[n++], sizeof cand[0], "%s/%s", gamedir, name);
        snprintf(cand[n++], sizeof cand[0], "%s/../%s", gamedir, name);
        snprintf(cand[n++], sizeof cand[0], "%s/../../%s", gamedir, name);
        const char *la = getenv("LOCALAPPDATA");
        if (la) snprintf(cand[n++], sizeof cand[0], "%s/DOSBox/%s", la, name);
        snprintf(cand[n++], sizeof cand[0], "%s", gamedir);   /* the ROM files loose in the game folder */
        snprintf(cand[n++], sizeof cand[0], "%s.", base);
        snprintf(cand[n++], sizeof cand[0], "%s/Bloodnet/%s", gamedir, name);   /* next to BloodNet Enhanced */
    }
    for (int i = 0; i < n; i++) if (probe(cand[i], out, outsz, arg)) return 1;
    return 0;
}
static int probe_mt32(const char *dir, char *out, size_t outsz, const char *arg) {
    (void)arg; char t[1400];
    if (!file_exists_ci(dir, "MT32_CONTROL.ROM", t, sizeof t) && !file_exists_ci(dir, "CM32L_CONTROL.ROM", t, sizeof t)) return 0;
    snprintf(out, outsz, "%s", dir);
    return 1;
}
/* ------------------------------------------------------------------ keys */
static int sdl_to_xt(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_ESCAPE: return 0x01;
    case SDL_SCANCODE_1: return 0x02; case SDL_SCANCODE_2: return 0x03; case SDL_SCANCODE_3: return 0x04;
    case SDL_SCANCODE_4: return 0x05; case SDL_SCANCODE_5: return 0x06; case SDL_SCANCODE_6: return 0x07;
    case SDL_SCANCODE_7: return 0x08; case SDL_SCANCODE_8: return 0x09; case SDL_SCANCODE_9: return 0x0A;
    case SDL_SCANCODE_0: return 0x0B; case SDL_SCANCODE_MINUS: return 0x0C; case SDL_SCANCODE_EQUALS: return 0x0D;
    case SDL_SCANCODE_BACKSPACE: return 0x0E; case SDL_SCANCODE_TAB: return 0x0F;
    case SDL_SCANCODE_Q: return 0x10; case SDL_SCANCODE_W: return 0x11; case SDL_SCANCODE_E: return 0x12;
    case SDL_SCANCODE_R: return 0x13; case SDL_SCANCODE_T: return 0x14; case SDL_SCANCODE_Y: return 0x15;
    case SDL_SCANCODE_U: return 0x16; case SDL_SCANCODE_I: return 0x17; case SDL_SCANCODE_O: return 0x18;
    case SDL_SCANCODE_P: return 0x19; case SDL_SCANCODE_LEFTBRACKET: return 0x1A; case SDL_SCANCODE_RIGHTBRACKET: return 0x1B;
    case SDL_SCANCODE_RETURN: return 0x1C; case SDL_SCANCODE_LCTRL: return 0x1D;
    case SDL_SCANCODE_A: return 0x1E; case SDL_SCANCODE_S: return 0x1F; case SDL_SCANCODE_D: return 0x20;
    case SDL_SCANCODE_F: return 0x21; case SDL_SCANCODE_G: return 0x22; case SDL_SCANCODE_H: return 0x23;
    case SDL_SCANCODE_J: return 0x24; case SDL_SCANCODE_K: return 0x25; case SDL_SCANCODE_L: return 0x26;
    case SDL_SCANCODE_SEMICOLON: return 0x27; case SDL_SCANCODE_APOSTROPHE: return 0x28; case SDL_SCANCODE_GRAVE: return 0x29;
    case SDL_SCANCODE_LSHIFT: return 0x2A; case SDL_SCANCODE_BACKSLASH: return 0x2B;
    case SDL_SCANCODE_Z: return 0x2C; case SDL_SCANCODE_X: return 0x2D; case SDL_SCANCODE_C: return 0x2E;
    case SDL_SCANCODE_V: return 0x2F; case SDL_SCANCODE_B: return 0x30; case SDL_SCANCODE_N: return 0x31;
    case SDL_SCANCODE_M: return 0x32; case SDL_SCANCODE_COMMA: return 0x33; case SDL_SCANCODE_PERIOD: return 0x34;
    case SDL_SCANCODE_SLASH: return 0x35; case SDL_SCANCODE_RSHIFT: return 0x36; case SDL_SCANCODE_KP_MULTIPLY: return 0x37;
    case SDL_SCANCODE_LALT: return 0x38; case SDL_SCANCODE_SPACE: return 0x39; case SDL_SCANCODE_CAPSLOCK: return 0x3A;
    case SDL_SCANCODE_F1: return 0x3B; case SDL_SCANCODE_F2: return 0x3C; case SDL_SCANCODE_F3: return 0x3D;
    case SDL_SCANCODE_F4: return 0x3E; case SDL_SCANCODE_F5: return 0x3F; case SDL_SCANCODE_F6: return 0x40;
    case SDL_SCANCODE_F7: return 0x41; case SDL_SCANCODE_F8: return 0x42; case SDL_SCANCODE_F9: return 0x43;
    case SDL_SCANCODE_F10: return 0x44; case SDL_SCANCODE_NUMLOCKCLEAR: return 0x45; case SDL_SCANCODE_SCROLLLOCK: return 0x46;
    case SDL_SCANCODE_KP_7: return 0x47; case SDL_SCANCODE_KP_8: return 0x48; case SDL_SCANCODE_KP_9: return 0x49;
    case SDL_SCANCODE_KP_MINUS: return 0x4A; case SDL_SCANCODE_KP_4: return 0x4B; case SDL_SCANCODE_KP_5: return 0x4C;
    case SDL_SCANCODE_KP_6: return 0x4D; case SDL_SCANCODE_KP_PLUS: return 0x4E; case SDL_SCANCODE_KP_1: return 0x4F;
    case SDL_SCANCODE_KP_2: return 0x50; case SDL_SCANCODE_KP_3: return 0x51; case SDL_SCANCODE_KP_0: return 0x52;
    case SDL_SCANCODE_KP_PERIOD: return 0x53;
    case SDL_SCANCODE_KP_ENTER: return 0x11C; case SDL_SCANCODE_RCTRL: return 0x11D; case SDL_SCANCODE_KP_DIVIDE: return 0x135;
    case SDL_SCANCODE_RALT: return 0x138; case SDL_SCANCODE_HOME: return 0x147; case SDL_SCANCODE_UP: return 0x148;
    case SDL_SCANCODE_PAGEUP: return 0x149; case SDL_SCANCODE_LEFT: return 0x14B; case SDL_SCANCODE_RIGHT: return 0x14D;
    case SDL_SCANCODE_END: return 0x14F; case SDL_SCANCODE_DOWN: return 0x150; case SDL_SCANCODE_PAGEDOWN: return 0x151;
    case SDL_SCANCODE_INSERT: return 0x152; case SDL_SCANCODE_DELETE: return 0x153;
    default: return 0;
    }
}

/* ------------------------------------------------------------------ app */
typedef struct {
    Config cfg;
    char base[1024], ini_path[1200];
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex, *sharp; int tex_w, tex_h, sharp_k;
    CrtGL *gl; char gl_error[512];
    SDL_AudioStream *audio;
    Machine *m;
    uint32_t *frame;
    SDL_FRect dst;
    char status[160]; Uint64 status_until;
    const char *shader_name;
    double tempo; Uint64 tempo_t0; double tempo_emu0;
} App;

static void send_key(App *a, int code, int down) { machine_key(a->m, code & 0xFF, (code & 0x100) != 0, down); }

static void update_layout(App *a) {
    if (a->gl) return;
    int ww, wh;
    SDL_GetRenderOutputSize(a->ren, &ww, &wh);
    double src_w = 320, src_h = a->cfg.aspect ? 240 : 200;
    double s = SDL_min(ww / src_w, wh / src_h);
    if (a->cfg.integer_only && s >= 1) s = SDL_floor(s);
    a->dst.w = (float)(src_w * s); a->dst.h = (float)(src_h * s);
    a->dst.x = (float)((ww - a->dst.w) / 2); a->dst.y = (float)((wh - a->dst.h) / 2);
}

static void update_title(App *a) {
    char title[256];
    int n = snprintf(title, sizeof title, APP_NAME " v" APP_VERSION "  |  %.0f cycles", a->cfg.cycles);
    if (a->tempo > 0 && a->tempo < 0.97) n += snprintf(title + n, sizeof title - n, "  |  tempo %.0f%%", a->tempo * 100);
    if (a->status[0]) snprintf(title + n, sizeof title - n, "  |  %s", a->status);
    SDL_SetWindowTitle(a->win, title);
}

static void set_status(App *a, const char *msg) {
    snprintf(a->status, sizeof a->status, "%s", msg);
    a->status_until = SDL_GetTicks() + 2500;
    update_title(a);
}

static void gl_text_box(App *a, int x, int y, const char *txt, uint32_t col) {
    static uint32_t buf[(160 * 8 + 8) * 14];
    int n = (int)strlen(txt);
    if (n > 160) n = 160;
    int bw = n * 8 + 8, bh = 14;
    const uint8_t *font = machine_font8x8();
    for (int i = 0; i < bw * bh; i++) buf[i] = 0xC8000000u;
    for (int c = 0; c < n; c++)
        for (int yy = 0; yy < 8; yy++)
            for (int xx = 0; xx < 8; xx++)
                if (font[(uint8_t)txt[c] * 8 + yy] & (0x80 >> xx)) buf[(3 + yy) * bw + 4 + c * 8 + xx] = col;
    crtgl_overlay(a->gl, buf, bw, bh, x * 2, y * 2, 2);
}

static void present(App *a) {
    int w, h;
    if (!machine_render(a->m, a->frame, &w, &h)) return;
    if (a->gl) {
        const char *nm = crtgl_frame(a->gl, a->frame, w, h, a->cfg.shader, a->cfg.scale_mode, a->cfg.aspect, a->cfg.integer_only, &a->dst);
        if (nm[0] && nm != a->shader_name) {
            if (a->shader_name && a->cfg.shader != SHADER_NONE) { char msg[96]; snprintf(msg, sizeof msg, "Display: %s", nm); set_status(a, msg); }
            a->shader_name = nm;
        }
        if (a->status[0] && SDL_GetTicks() < a->status_until) gl_text_box(a, 4, 4, a->status, 0xFF78E6FFu);
        else if (a->status[0]) { a->status[0] = 0; update_title(a); }
        crtgl_swap(a->gl);
        return;
    }
    if (!a->tex || w != a->tex_w || h != a->tex_h) {
        if (a->tex) SDL_DestroyTexture(a->tex);
        if (a->sharp) { SDL_DestroyTexture(a->sharp); a->sharp = NULL; }
        a->tex = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        SDL_SetTextureScaleMode(a->tex, a->cfg.scale_mode == 1 ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        a->tex_w = w; a->tex_h = h;
        update_layout(a);
    }
    SDL_UpdateTexture(a->tex, NULL, a->frame, w * 4);
    SDL_SetRenderDrawColor(a->ren, 0, 0, 0, 255);
    SDL_RenderClear(a->ren);
    if (a->cfg.scale_mode == 2) {
        int k = (int)SDL_ceil(SDL_max(a->dst.w / w, a->dst.h / h));
        if (k < 1) k = 1;
        if (k > 8) k = 8;
        if (!a->sharp || a->sharp_k != k) {
            if (a->sharp) SDL_DestroyTexture(a->sharp);
            a->sharp = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w * k, h * k);
            SDL_SetTextureScaleMode(a->sharp, SDL_SCALEMODE_LINEAR);
            a->sharp_k = k;
        }
        SDL_SetRenderTarget(a->ren, a->sharp);
        SDL_RenderTexture(a->ren, a->tex, NULL, NULL);
        SDL_SetRenderTarget(a->ren, NULL);
        SDL_RenderTexture(a->ren, a->sharp, NULL, &a->dst);
    } else SDL_RenderTexture(a->ren, a->tex, NULL, &a->dst);
    if (a->status[0] && SDL_GetTicks() < a->status_until) {
        SDL_SetRenderScale(a->ren, 2, 2);
        SDL_SetRenderDrawColor(a->ren, 0, 0, 0, 200);
        SDL_FRect r = {4, 4, (float)(strlen(a->status) * 8 + 8), 14};
        SDL_RenderFillRect(a->ren, &r);
        SDL_SetRenderDrawColor(a->ren, 255, 230, 120, 255);
        SDL_RenderDebugText(a->ren, 8, 7, a->status);
        SDL_SetRenderScale(a->ren, 1, 1);
    } else if (a->status[0]) { a->status[0] = 0; update_title(a); }
    SDL_RenderPresent(a->ren);
}

static void screenshot(App *a) {
    int w, h;
    machine_render(a->m, a->frame, &w, &h);
    SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ABGR8888, a->frame, w * 4);
    if (!s) return;
    char fn[1300];
    for (int i = 1; i < 10000; i++) {
        snprintf(fn, sizeof fn, "%sshadow%04d.bmp", a->base, i);
        FILE *f = fopen(fn, "rb");
        if (f) { fclose(f); continue; }
        break;
    }
    SDL_SaveBMP(s, fn);
    SDL_DestroySurface(s);
}

static void set_cycles(App *a, double c) {
    if (c < 1000) c = 1000;
    if (c > 200000) c = 200000;
    a->cfg.cycles = c;
    a->m->ips = c / 1000.0;
    char v[32]; snprintf(v, sizeof v, "%.0f", c);
    ini_set(a->ini_path, "game", "cycles", v);
    char msg[64]; snprintf(msg, sizeof msg, "Speed: %.0f cycles (saved)", c);
    set_status(a, msg);
}

static void toggle_fullscreen(App *a) {
    a->cfg.fullscreen = !a->cfg.fullscreen;
    SDL_SetWindowFullscreen(a->win, a->cfg.fullscreen);
}

static void error_box(const char *msg) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_NAME, msg, NULL);
}

int main(int argc, char **argv) {
    static App app;
    App *a = &app;
    config_defaults(&a->cfg);
    const char *bp = SDL_GetBasePath();
    snprintf(a->base, sizeof a->base, "%s", bp ? bp : "./");
    snprintf(a->ini_path, sizeof a->ini_path, "%s%s", a->base, INI_NAME);
    config_load(&a->cfg, a->ini_path);
    {   /* write the ini file of this version (keeping the values) */
        FILE *f = fopen(a->ini_path, "r");
        char first[128] = "";
        if (f) { if (!fgets(first, sizeof first, f)) first[0] = 0; fclose(f); }
        size_t fl = strlen(first);
        while (fl && (first[fl - 1] == '\n' || first[fl - 1] == '\r')) first[--fl] = 0;
        if (strcmp(first, "; " APP_NAME " v" APP_VERSION " settings")) {
            /* before 0.2.2 mt32 was the default, written into every ini file: the CM-32L plays the sound effects too */
            int v1 = 0, v2 = 0, v3 = 0;
            int ver = sscanf(first, "; " APP_NAME " v%d.%d.%d", &v1, &v2, &v3) == 3 ? v1 * 10000 + v2 * 100 + v3 : 0;
            if (ver && ver < 202) a->cfg.mt32_model = 0;
            /* before 0.4.4: music=mt32 with mt32_model; mt32 + cm32l was the default, now auto */
            if (ver && ver < 404 && a->cfg.music == MUSIC_MT32) a->cfg.music = a->cfg.mt32_model ? MUSIC_MT32 : MUSIC_AUTO;
            config_write(a->ini_path, &a->cfg);
        }
    }
    ini_cfg = a->cfg;   /* as in the ini file, before the command line and the game search */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--fullscreen")) a->cfg.fullscreen = 1;
        else if (!strcmp(argv[i], "--window")) a->cfg.fullscreen = 0;
        else if (!strcmp(argv[i], "--gamedir") && i + 1 < argc) snprintf(a->cfg.gamedir, sizeof a->cfg.gamedir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--cycles") && i + 1 < argc) a->cfg.cycles = atof(argv[++i]);
        else if (!strcmp(argv[i], "--music") && i + 1 < argc) { i++; for (int k = 0; k < MUSIC_COUNT; k++) if (!SDL_strcasecmp(argv[i], music_names[k]) || (k == MUSIC_AMIGA && !SDL_strcasecmp(argv[i], "amiga"))) a->cfg.music = k; }
    }
    if (!a->cfg.gamedir[0]) {   /* the folder of this program, one of the three above it,
                                 * or a folder up to four levels below it (GOG / Steam top folder) */
        static const char *up[] = {"", "..", "../..", "../../.."};
        char t[1400]; int ok = 0;
        snprintf(a->cfg.gamedir, sizeof a->cfg.gamedir, "%s", a->base);
        for (size_t k = 0; k < sizeof up / sizeof up[0]; k++) {
            char d[1300]; snprintf(d, sizeof d, "%s%s", a->base, up[k]);
            if (file_exists_ci(d, GAME_PROGRAM, t, sizeof t) && file_exists_ci(d, "GAME.EXE", t, sizeof t)) { snprintf(a->cfg.gamedir, sizeof a->cfg.gamedir, "%s", d); ok = 1; break; }
        }
        if (!ok) {
            char b[1300]; snprintf(b, sizeof b, "%s", a->base);
            size_t bl = strlen(b);
            while (bl > 1 && (b[bl - 1] == '/' || b[bl - 1] == '\\')) b[--bl] = 0;
            if (find_game_below(b, 4, t, sizeof t)) snprintf(a->cfg.gamedir, sizeof a->cfg.gamedir, "%s", t);
        }
    }
    size_t gl = strlen(a->cfg.gamedir);
    while (gl > 1 && (a->cfg.gamedir[gl - 1] == '/' || a->cfg.gamedir[gl - 1] == '\\')) a->cfg.gamedir[--gl] = 0;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");

    char tmp[1400];
    static const char *need[] = {GAME_PROGRAM, "GAME.EXE", "INTRO.EXE", "VCLIPS.DAT", "TEXT.DAT"};
    for (size_t k = 0; k < sizeof need / sizeof need[0]; k++) {
        if (!file_exists_ci(a->cfg.gamedir, need[k], tmp, sizeof tmp)) {
            char msg[1800];
            snprintf(msg, sizeof msg,
                "Shadow Sorcerer was not found in:\n%s\n(%s is missing)\n\n"
                "Put ShadowSorcerer-Enhanced.exe in the folder of the game (the folder with "
                "SHADOW.COM and GAME.EXE), in a folder up to four levels above it (such as the "
                "top folder of a GOG or Steam installation), or set gamedir= in %s.",
                a->cfg.gamedir, need[k], INI_NAME);
            error_box(msg);
            return 1;
        }
    }

    SDL_WindowFlags wflags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (!a->cfg.renderer_sdl) {
        crtgl_set_attributes();
        a->win = SDL_CreateWindow(APP_NAME " v" APP_VERSION, a->cfg.width, a->cfg.height, wflags | SDL_WINDOW_OPENGL);
        if (a->win) {
            a->gl = crtgl_create(a->win, a->gl_error, sizeof a->gl_error);
            if (a->gl) { crtgl_set_white_point(a->gl, (float)a->cfg.white_point); crtgl_set_monitor(a->gl, 0); }
            else { SDL_DestroyWindow(a->win); a->win = NULL; }
        } else snprintf(a->gl_error, sizeof a->gl_error, "no OpenGL window: %s", SDL_GetError());
        char lp[1300]; snprintf(lp, sizeof lp, "%s" GL_LOG_NAME, a->base);
        if (!a->gl) {
            FILE *lf = fopen(lp, "w");
            if (lf) { fprintf(lf, APP_NAME " v" APP_VERSION ": OpenGL not available, CRT shader off.\n%s\n", a->gl_error); fclose(lf); }
        } else remove(lp);
    }
    if (!a->win) {
        a->win = SDL_CreateWindow(APP_NAME " v" APP_VERSION, a->cfg.width, a->cfg.height, wflags);
        if (!a->win) { error_box(SDL_GetError()); return 1; }
        a->ren = SDL_CreateRenderer(a->win, NULL);
        if (!a->ren) { error_box(SDL_GetError()); return 1; }
        SDL_SetRenderVSync(a->ren, 1);
    }
    if (a->cfg.fullscreen) SDL_SetWindowFullscreen(a->win, true);

    /* music: the card the game is started with, and where the MT-32 music goes */
    Synth *synth = NULL;
    char smsg[1600] = "", sshort[160] = "", amiga_sfx[1400] = "", amiga_mus[1400] = "";
    {   /* the Amiga files (hurt.wav ... and title.ogg ...): in amiga_dir, the game
         * folder or a folder below either, or a shadow-sorcerer-NG folder next to the game */
        char cand[4][1400]; int n = 0;
        if (a->cfg.amiga_dir[0]) snprintf(cand[n++], sizeof cand[0], "%s", a->cfg.amiga_dir);
        snprintf(cand[n++], sizeof cand[0], "%s", a->cfg.gamedir);
        snprintf(cand[n++], sizeof cand[0], "%s/../shadow-sorcerer-NG", a->cfg.gamedir);
        for (int i = 0; i < n; i++) {
            if (!amiga_sfx[0]) find_below(cand[i], "hurt.wav", 4, amiga_sfx, sizeof amiga_sfx);
            if (!amiga_mus[0]) find_below(cand[i], "overworld.ogg", 4, amiga_mus, sizeof amiga_mus);
        }
    }
    if (a->cfg.music == MUSIC_OPL3) a->cfg.music = MUSIC_ADLIB;   /* --music opl3 */
    /* auto (Vincent): ng > cm32l > mt32 > adlib, each only when its files/ROMs are there.
       cm32l asks Munt for a CM-32L and it falls back to MT-32 ROMs; no ROMs -> adlib below. */
    int chosen = a->cfg.music;   /* for the start message: what the player asked for */
    char missing[64] = "";
    if (chosen == MUSIC_AMIGA && !amiga_mus[0]) snprintf(missing, sizeof missing, "NG: files not found. ");
    if (a->cfg.music == MUSIC_AUTO)
        a->cfg.music = amiga_mus[0] ? MUSIC_AMIGA : MUSIC_CM32L;
    if (a->cfg.music == MUSIC_CM32L) { a->cfg.music = MUSIC_MT32; a->cfg.mt32_model = 0; }
    else if (a->cfg.music == MUSIC_MT32) a->cfg.mt32_model = 1;
    if (a->cfg.music == MUSIC_AMIGA && !amiga_mus[0]) {
        snprintf(smsg, sizeof smsg, "Music: the NG music (overworld.ogg ...) was not found - ");
        a->cfg.music = MUSIC_MT32; a->cfg.mt32_model = 0;
        if (amiga_sfx[0]) a->cfg.mt32_effects = MT32FX_AMIGA;   /* the effects that were found */
    }
    static char theme_dir[1400];   /* Munt's ROM folder, for a second Munt with our own pieces */
    if (a->cfg.music == MUSIC_AMIGA) snprintf(smsg, sizeof smsg, "Music: NG, from %s", amiga_mus);
    else if (a->cfg.music == MUSIC_MT32) {
        char err[512] = "", dir[1400];
        const char *dev = a->cfg.mt32_device;
        if (!SDL_strcasecmp(dev, "emulated") || !dev[0]) {
            if (find_rom_dir(a->base, a->cfg.gamedir, a->cfg.mt32_roms, "mt32-roms", probe_mt32, NULL, dir, sizeof dir))
                { synth_set_mt32_model(a->cfg.mt32_model); synth = synth_open(SYNTH_MT32EMU, dir, 44100, 0, err, sizeof err);
                  if (synth) snprintf(theme_dir, sizeof theme_dir, "%s", dir); }
            else snprintf(err, sizeof err, "no MT-32 ROM files found (folder mt32-roms)");
        } else synth = synth_open(SYNTH_PORT, dev, 44100, a->cfg.mt32_rev0, err, sizeof err);
        size_t l = strlen(smsg);
        if (synth) snprintf(smsg + l, sizeof smsg - l, "Music: %s%s%s", synth_name(synth), theme_dir[0] ? ", ROM files from " : "", theme_dir);
        else {
            snprintf(smsg + l, sizeof smsg - l, "Music: %s - ", err); a->cfg.music = MUSIC_ADLIB;
            if (chosen == MUSIC_MT32 || chosen == MUSIC_CM32L)
                snprintf(missing, sizeof missing, "%s: %s. ", chosen == MUSIC_CM32L ? "CM-32L" : "MT-32",
                         !SDL_strcasecmp(dev, "emulated") || !dev[0] ? "ROMs not found" : "MIDI port not found");
        }
    }
    if (a->cfg.music == MUSIC_ADLIB) { size_t l = strlen(smsg); snprintf(smsg + l, sizeof smsg - l, "Music: AdLib (FM)"); }
    else if (a->cfg.music == MUSIC_PCSPEAKER) snprintf(smsg, sizeof smsg, "Music: PC speaker");
    /* on screen only the mode that plays (Vincent); the details go to the log */
    /* Vincent: what was missing of an explicit choice first, and whether the new music is on where it can play */
    int nm = a->cfg.music == MUSIC_ADLIB || (a->cfg.music == MUSIC_MT32 && theme_dir[0]);
    snprintf(sshort, sizeof sshort, "%sMusic: %s%s", missing, a->cfg.music == MUSIC_AMIGA ? "NG"
             : a->cfg.music == MUSIC_ADLIB ? "AdLib" : a->cfg.music == MUSIC_PCSPEAKER ? "PC speaker"
             : synth && synth_kind(synth) == SYNTH_PORT ? "MIDI port" : synth && strstr(synth_name(synth), "CM-32L") ? "CM-32L" : "MT-32",
             !nm ? "" : a->cfg.new_music ? ", New music: on" : ", New music: off");

    MachineConfig mc = {0};
    mc.hostdir = a->cfg.gamedir;
    mc.program = GAME_PROGRAM;
    mc.args = music_args[a->cfg.music];
    a->m = machine_create(&mc);
    if (!a->m) { error_box("Could not start " GAME_PROGRAM); return 1; }
    a->m->synth = synth;
    {   /* a log next to the program, for problem reports */
        char lp[1300]; snprintf(lp, sizeof lp, "%s" LOG_NAME, a->base);
        FILE *lf = fopen(lp, "w");
        if (lf) { a->m->log = lf; a->m->log_level = getenv("SSE_LOG") ? atoi(getenv("SSE_LOG")) : 0; }
        machine_logf(a->m, 0, APP_NAME " v" APP_VERSION " in %s: SHADOW %s\n", a->cfg.gamedir, mc.args);
        char ports[1024]; synth_list_ports(ports, sizeof ports);
        machine_logf(a->m, 0, "MIDI ports: %s\n", ports[0] ? ports : "(none)");
        machine_logf(a->m, 0, "%s\n", smsg);
    }
    a->m->ips = a->cfg.cycles / 1000.0;
    a->m->music_volume = a->cfg.music_volume;
    a->m->jr_auto = a->cfg.journal_auto;
    a->m->new_music = a->cfg.new_music;
    a->m->ii_enabled = a->cfg.item_info;
    a->m->lore_spells = a->cfg.spell_info;
    machine_panel_parchment = a->cfg.panels_parchment;
    a->m->lore_monsters = a->cfg.monster_info;
    a->m->hi_enabled = a->cfg.hero_info;
    a->m->hx_on = a->cfg.terrain_info;
    a->m->hx_top = a->cfg.terrain_top;
    a->m->hx_clock = a->cfg.time_info;
    a->m->move_speed = a->cfg.move_speed;
    a->m->map_speed = a->cfg.map_speed;
    a->m->pathfinding = a->cfg.pathfinding;
    a->m->keep_facing = a->cfg.keep_facing;
    a->m->kbd_modern = a->cfg.keyboard_modern;
    a->m->fireball_target = a->cfg.fireball_target;
    a->m->spell_aim = a->cfg.spell_aim;
    a->m->sfx_volume = a->cfg.effects_volume;
    a->m->am_volume = a->cfg.amiga_volume;
    machine_sfx_set_map(a->m, a->cfg.mt32_effect_keys);
    if (a->cfg.music == MUSIC_AMIGA) {
        int ns = amiga_sfx[0] ? machine_sfx_load(a->m, amiga_sfx) : 0;
        int nm = machine_amiga_load_music(a->m, amiga_mus);
        a->m->amiga_music = 1;
        a->m->sfx_mode = ns >= 5 ? SFX_AMIGA : SFX_SYNTH;   /* no effects found: the MT-32 driver's (unheard) */
        machine_logf(a->m, 0, "Amiga: %d music tracks, %d sound effects\n", nm, ns);
    } else if (a->cfg.music == MUSIC_ADLIB) {   /* the game's AdLib music and effects, our pieces on OPL3 */
        machine_opl3_init(a->m);
    } else if (a->cfg.music == MUSIC_MT32) {   /* the sound effects with the MT-32 music */
        if (theme_dir[0]) {   /* Munt: our own pieces on a second one, as with opl3 (Vincent) */
            char err[256];
            Synth *ts = synth_open(SYNTH_MT32EMU, theme_dir, 44100, 0, err, sizeof err);
            if (ts) machine_mt32_theme_init(a->m, ts);
        }
        const char *dev = a->cfg.mt32_device;
        int emulated = !SDL_strcasecmp(dev, "emulated") || !dev[0];
        int cm32l = emulated ? strstr(synth_name(synth), "CM-32L") != NULL : a->cfg.mt32_model == 0;
        int mode = a->cfg.mt32_effects;
        if (mode == MT32FX_AMIGA) {
            if (amiga_sfx[0] && machine_sfx_load(a->m, amiga_sfx) >= 5) a->m->sfx_mode = SFX_AMIGA;
            else mode = MT32FX_AUTO;
        }
        if (mode == MT32FX_CM32L) a->m->sfx_mode = SFX_SYNTH;
        else if (mode == MT32FX_MT32) a->m->sfx_mode = SFX_MT32_KEYS;
        else if (mode == MT32FX_AUTO) a->m->sfx_mode = cm32l ? SFX_SYNTH : SFX_MT32_KEYS;
        machine_logf(a->m, 0, "Effects: %s%s\n", a->m->sfx_mode == SFX_AMIGA ? "Amiga samples from " : a->m->sfx_mode == SFX_MT32_KEYS ? "MT-32 drum sounds" : "the synth's own",
                     a->m->sfx_mode == SFX_AMIGA ? amiga_sfx : "");
    }
    for (const char *p = a->cfg.journal_seen; *p; ) {
        int e = atoi(p);
        if (e >= 1 && e <= 21) a->m->jr_legacy |= 1u << e;
        while (*p && *p != ',') p++;
        if (*p) p++;
    }
    a->frame = calloc(640 * 480, 4);
    set_status(a, sshort); a->status_until = SDL_GetTicks() + 5000;
    a->tempo_t0 = SDL_GetTicks();
    update_title(a);

    if (a->cfg.sound) {
        SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, 44100};
        a->audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (a->audio) {
            machine_set_audio_rate(a->m, 44100);
            SDL_SetAudioStreamGain(a->audio, a->cfg.volume / 100.0f);
            SDL_ResumeAudioStreamDevice(a->audio);
        }
    }
    if (!a->gl && !a->cfg.renderer_sdl && a->cfg.shader != SHADER_NONE)
        set_status(a, "OpenGL 3.3 not available: CRT shader off (see " GL_LOG_NAME ")");

    Uint64 last = SDL_GetPerformanceCounter();
    double freq = (double)SDL_GetPerformanceFrequency();
    int running = 1;
    static int16_t abuf[8192 * 2];
    int mouse_btn = 0;
    while (running && !a->m->exited) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_QUIT: running = 0; break;
            case SDL_EVENT_WINDOW_RESIZED: case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: update_layout(a); break;
            case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: {
                int down = e.type == SDL_EVENT_KEY_DOWN;
                SDL_Scancode sc = e.key.scancode;
                int ctrl = (e.key.mod & SDL_KMOD_CTRL) != 0;
                if (down && sc == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)) { toggle_fullscreen(a); send_key(a, 0x38, 0); break; }
                if (sc == SDL_SCANCODE_F11 && !ctrl) { if (down && !e.key.repeat) toggle_fullscreen(a); break; }
                if (sc == SDL_SCANCODE_F12 && !ctrl) { if (down && !e.key.repeat) screenshot(a); break; }
                if ((sc == SDL_SCANCODE_F11 || sc == SDL_SCANCODE_F12) && ctrl) {
                    if (down) {
                        double c = a->cfg.cycles * (sc == SDL_SCANCODE_F12 ? 1.1 : 1.0 / 1.1);
                        c = SDL_round(c / 500.0) * 500.0;
                        set_cycles(a, c);
                        send_key(a, 0x1D, 0);
                    }
                    break;
                }
                if (sc == SDL_SCANCODE_F6 && ctrl) {
                    if (down && !e.key.repeat) {
                        if (!a->gl) set_status(a, "The CRT shader needs OpenGL 3.3 (renderer=opengl)");
                        else {
                            a->cfg.shader = a->cfg.shader == SHADER_NONE ? SHADER_CRT_AUTO : SHADER_NONE;
                            ini_set(a->ini_path, "display", "shader", shader_to_str(a->cfg.shader));
                            a->shader_name = NULL;
                            set_status(a, a->cfg.shader != SHADER_NONE ? "CRT shader on (saved)" : "CRT shader off (saved)");
                        }
                        send_key(a, 0x1D, 0);
                    }
                    break;
                }
                a->m->host_shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
                if (e.key.repeat) break; /* the emulated BIOS repeats held keys itself */
                int xt = sdl_to_xt(sc);
                if (xt) send_key(a, xt, down);
                break;
            }
            case SDL_EVENT_MOUSE_MOTION: {
                if (!a->cfg.mouse || a->dst.w <= 0) break;
                float d = SDL_GetWindowPixelDensity(a->win);
                double fx = (e.motion.x * d - a->dst.x) / a->dst.w, fy = (e.motion.y * d - a->dst.y) / a->dst.h;
                if (fx < 0) fx = 0; if (fx > 0.9999) fx = 0.9999;
                if (fy < 0) fy = 0; if (fy > 0.9999) fy = 0.9999;
                machine_mouse_abs(a->m, fx, fy);
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: {
                if (!a->cfg.mouse) break;
                int bit = e.button.button == SDL_BUTTON_LEFT ? 1 : (e.button.button == SDL_BUTTON_RIGHT ? 2 : (e.button.button == SDL_BUTTON_MIDDLE ? 4 : 0));
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) mouse_btn |= bit; else mouse_btn &= ~bit;
                a->m->host_shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
                machine_mouse_buttons(a->m, mouse_btn);
                break;
            }
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                mouse_btn = 0; machine_mouse_buttons(a->m, 0);
                break;
            default: break;
            }
        }
        /* hide the Windows pointer over the picture: the game draws its own */
        if (a->cfg.mouse) {
            float mx, my; SDL_GetMouseState(&mx, &my);
            float d = SDL_GetWindowPixelDensity(a->win);
            int over = (SDL_GetWindowFlags(a->win) & SDL_WINDOW_MOUSE_FOCUS) && mx * d >= a->dst.x && my * d >= a->dst.y &&
                       mx * d < a->dst.x + a->dst.w && my * d < a->dst.y + a->dst.h;
            if (over) SDL_HideCursor(); else SDL_ShowCursor();
        }

        Uint64 now = SDL_GetPerformanceCounter();
        double dt = (now - last) / freq;
        last = now;
        if (dt > 0.1) dt = 0.1;
        machine_keys_tick(a->m, dt);
        if (a->m->hx_changed) {   /* Hex info switched in the Extras menu: keep it in the ini */
            a->m->hx_changed = 0;
            a->cfg.terrain_info = ini_cfg.terrain_info = a->m->hx_on;
            a->cfg.time_info = ini_cfg.time_info = a->m->hx_clock;
            a->cfg.new_music = ini_cfg.new_music = a->m->new_music;
            config_write(a->ini_path, &ini_cfg);
        }
        if (a->m->kbm_moved) {   /* the Windows pointer follows, so the mouse goes on from there */
            a->m->kbm_moved = 0;
            if (a->cfg.mouse && a->dst.w > 0 && (SDL_GetWindowFlags(a->win) & SDL_WINDOW_MOUSE_FOCUS)) {
                float d = SDL_GetWindowPixelDensity(a->win);
                if (d <= 0) d = 1;
                SDL_WarpMouseInWindow(a->win, (float)((a->dst.x + a->m->mouse_gfx / 320.0 * a->dst.w) / d),
                                      (float)((a->dst.y + a->m->mouse_gfy / 200.0 * a->dst.h) / d));
            }
        }
        machine_run(a->m, dt * 1e6);
        synth_sync_clock(a->m->synth, a->m->time_us);

        if (a->audio) {
            const int bytes_per_ms = 44100 * 4 / 1000;
            int queued = SDL_GetAudioStreamQueued(a->audio);
            if (queued < 5 * bytes_per_ms) {
                static int16_t silence[44100 / 1000 * 60 * 2];
                SDL_PutAudioStreamData(a->audio, silence, sizeof silence);
                queued += (int)sizeof silence;
            }
            int n;
            while ((n = machine_audio_pull(a->m, abuf, 8192)) > 0)
                if (queued < 200 * bytes_per_ms) { SDL_PutAudioStreamData(a->audio, abuf, n * 4); queued += n * 4; }
        }
        Uint64 tnow = SDL_GetTicks();
        if (machine_journal_active(a->m)) { a->tempo_t0 = tnow; a->tempo_emu0 = a->m->time_us; }
        if (tnow - a->tempo_t0 >= 1000) {
            a->tempo = (a->m->time_us - a->tempo_emu0) / 1000.0 / (double)(tnow - a->tempo_t0);
            a->tempo_emu0 = a->m->time_us;
            a->tempo_t0 = tnow;
            update_title(a);
        }
        present(a);
        {   /* test hook: screenshot and quit after N emulated seconds */
            const char *q = getenv("SSE_DEBUG_QUIT");
            if (q && a->m->time_us >= atof(q) * 1e6) { screenshot(a); running = 0; }
        }
        double frame = (SDL_GetPerformanceCounter() - now) / freq;
        if (frame < 0.004) SDL_Delay(2);
    }
    if (a->gl) crtgl_destroy(a->gl);
    machine_destroy(a->m);
    SDL_Quit();
    return 0;
}
