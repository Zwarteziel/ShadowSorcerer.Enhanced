/* Shadow Sorcerer Enhanced - its own settings in the settings menu (Ctrl+M;
 * core/host/menu.h). The settings of the core are in the core; the values and
 * their defaults come from ini_read and ini_write in game.c, and
 * settings_apply there carries a new value out. To add a setting: a line in
 * those three, and one here. GPL-3.0-or-later. */
#include "ss_menu.h"

const MenuItem ss_menu[] = {
    {"Display", "display", "monitor", "Monitor", "auto=auto|vga=VGA|ega=EGA", .help =
        "For the CRT shader. VGA draws every line twice, EGA once and in EGA colours. auto = VGA, as the game was mostly played. Ctrl+F1 switches it."},

    /* ---- Sound */
    {"Sound", "game", "music", "Music", "auto=auto|ng=NancyGold|cm32l=CM-32L|mt32=MT-32|adlib=AdLib|pcspeaker=PC speaker", .flags = MENU_RESTART, .after = "sound", .help =
        "What plays the music and effects. NancyGold needs her files, CM-32L and MT-32 their ROM files. auto takes the first of this list that it finds."},
    {"Sound", "game", "new_music", "New music", MENU_ONOFF, .after = "music", .help =
        "New music on the map and inside the sites, where the original is silent. Not with NancyGold or PC speaker. Extras > New music too."},
    {"Sound", "game", "mt32_effects", "Effects with Roland", "auto=auto|cm32l=CM-32L|mt32=MT-32 drums|ng=NancyGold", .flags = MENU_RESTART, .after = "new_music", .help =
        "The effects with CM-32L or MT-32 music. Only a CM-32L has effects of its own; an MT-32 uses its drums. auto = as the synth needs."},
    {"Sound", "game", "music_volume", "Roland volume", NULL, 0, 200, 10, "%", .after = "mt32_effects", .help =
        "The volume of the emulated CM-32L or MT-32."},
    {"Sound", "game", "ng_volume", "NancyGold: music", NULL, 0, 100, 5, .flags = MENU_BAR, .after = "music_volume", .help =
        "The volume of the music from NancyGold's version."},
    {"Sound", "game", "effects_volume", "NancyGold: effects", NULL, 0, 100, 5, .flags = MENU_BAR, .after = "ng_volume", .help =
        "The volume of the sound effects from NancyGold's version."},

    /* ---- Input */
    {"Input", "game", "keyboard", "Keyboard", "modern=modern|original=original", .help =
        "modern = the pointer speeds up while you hold an arrow key, Enter is the left mouse button and Backspace the right one. original = as in 1991."},

    /* ---- Gameplay */
    {"Gameplay", "game", "move_speed", "Movement speed", NULL, 25, 400, 25, "%", .help =
        "How fast everyone moves and fights in dungeons, towns and battlefields. 100 = the original. The map stays the same."},
    {"Gameplay", "game", "map_speed", "Map speed", NULL, 25, 100, 5, "%", .help =
        "How fast time goes by on the map. Lower is slower, as on an older PC. Travel takes as many hours as before."},
    {"Gameplay", "game", "pathfinding", "Pathfinding", "smart=everyone|heroes=heroes only|original=original", .help =
        "Heroes and monsters walk around walls and pillars. original = they walk straight on and stop at a wall."},
    {"Gameplay", "game", "keep_facing", "Heroes keep facing", MENU_ONOFF, .help =
        "After a fight, heroes that stand still keep looking the same way. off = as the original, where they sometimes turn round."},
    {"Gameplay", "game", "spell_aim", "Aimed spells", "target=at your target|original=first in path", .help =
        "Charm Person, Hold Person, Sleep and Web hit the monster you click. original = the first one in their path."},
    {"Gameplay", "game", "fireball", "Fire Ball bursts", "original=first in path|target=at your target", .help =
        "On the first monster in its path, as in the original, or on the point you click. It burns heroes near that point too."},

    /* ---- Info: the texts shown over the game */
    {"Info", "game", "journal", "Journal by itself", MENU_ONOFF, .help =
        "Shows a journal entry when the game says to read it. J opens the journal at any time."},
    {"Info", "game", "item_info", "Item information", MENU_ONOFF, .help =
        "Under the item window: the name of the item, what it does and its weight."},
    {"Info", "game", "spell_info", "Spell descriptions", MENU_ONOFF, .help =
        "Right click on a spell in the Cast or Memorize menu to read about it."},
    {"Info", "game", "monster_info", "Monster information", MENU_ONOFF, .help =
        "Right click on a monster to read about it. off = a right click gives an order, as in the original."},
    {"Info", "game", "hero_info", "Hero values", MENU_ONOFF, .help =
        "Shows the abilities, hit points and weapons of the hero under the pointer in the Party list."},
    {"Info", "game", "council_info", "Council votes", MENU_ONOFF, .help =
        "After you address the refugees: how each leader rolled and voted."},
    {"Info", "game", "terrain_info", "Hex info", "off=off|click=Shift+click|hover=under pointer", .help =
        "What lies on a hex of the map, and how long it takes to get there. Extras > Hex info switches it too."},
    {"Info", "game", "terrain_panel", "Hex info: place", "bottom=bottom|top=top", .help =
        "Where the panel with the hex info is. It moves aside for the pointer."},
    {"Info", "game", "time_info", "Time info", MENU_ONOFF, .help =
        "Shows the day and the hour with the pointer on the time bar. Extras > Time info switches it too."},
    {"Info", "game", "panels", "Panel colours", "parchment=parchment|grey=grey", .help =
        "The colours of the journal and all these panels. grey is the colour of the game's own windows."},
    {0}
};

/* the colours of "custom" in this game: the parchment with the
 * rope around it of the journal and the panels; the player can change them in
 * the menu */
const char ss_menu_custom[] =
    "window=#3c2814 window_line=#d2a86a title=#f5e8c8 title_back=#3c2814 panel=#dec898 line=#785a32 tab=#50351c "
    "tab_on=#f5e8c8 tab_back=#800000 text=#28140a value=#800000 select=#f5e8c8 select_back=#800000 head=#800000";

/* what a button can do: the keys of the game */
const char ss_menu_actions[] =
    "click=Left click|rclick=Right click|J=Journal|F1=Hero 1|F2=Hero 2|F3=Hero 3|F4=Hero 4|"
    "H=Melee|R=Ranged|S=Cast|M=Memorize|I=Look|T=Take|G=Give|C=Talk|W=Walk|P=Party move|A=Auto combat|"
    "MINUS=Keypad -|PLUS=Keypad +|F9=Game faster|F10=Game slower|ENTER=Enter|SPACE=Space|ESC=Esc|"
    "layer=Second layer|none=nothing";
