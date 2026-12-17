/* Shadow Sorcerer Enhanced - the refugee council: Extras > Council explains
 * how it votes, and after you have addressed it a panel gives each leader's
 * roll and vote. GPL-3.0-or-later.
 *
 * GAME.EXE (offsets from the load segment; the names are those of Nancy
 * Sadkov's decompilation, which shadow-sorcerer-NG is built on):
 * companion_react_tile(ent, ask, kind) at 8314h runs the vote. ent 1 is the
 * refugees (the council of Elistan, Brookland, Eben, Briar and Locar),
 * ent 2-6 a leader's people that went their own way. question_chain (80E1h)
 * asks "Do you wish to address them?" (ask = 1, the evening meeting) and the
 * five ways of address (806Bh; 8114h stores the choice). Each leader i gets
 * random_cell(11 + i, choice) = a number from a table (by choice and leader)
 * + d20 in [bp-0Ah + 2i] (the loop ends at 83A8h); then Elistan with the
 * party adds 10 to Elistan and takes 10 from Locar, Goldmoon adds 15 to Briar
 * (else Riverwind 5), Gilthanas or Laurana 5 to Brookland (8426h). The mood
 * [bp-10h] is -1, -10 more without food (refugees' attr bit 2), -3 more after
 * an attack (bit 3). Score = roll + mood, 0-20, level = (score + 4) / 5;
 * level -> vote (table DS:1CD4h: 0 go back, 1 stop here, 2 continue) and a
 * flag that the leader leaves when outvoted (DS:1CF2h). Eben (i = 2) is
 * counted out (84BDh). For the refugees the votes are in [bp-2Ah + 2i] (vote
 * | 8 = may leave), the result in [bp-2Ch]; the leaders that leave have been
 * announced at 85B7h. For a leader's own people the vote is in [bp-0Eh] at
 * 863Ah. */
#include <stdio.h>
#include <string.h>
#include "ss.h"

#define FIVE_OFF     0x8114   /* mov [bp-4],ax: the way of address chosen */
#define ROLL_OFF     0x83A8   /* the five rolls are made */
#define MODS_OFF     0x8426   /* the heroes' bonuses are added, the mood is known */
#define REF_END_OFF  0x85B7   /* the refugees' vote is announced */
#define FAC_END_OFF  0x863A   /* a leader's people's vote is announced */
#define FUNC_OFF     0x8314
#define DATA_SEG_OFF 0x0FDD
#define PARTY_KIND   0x2B74   /* DS: party_table[2 + i].kind, 22 bytes a record; 0 = with the refugees */
#define HOOK_BASE 30

static const char *leader[5] = {"Elistan", "Brookland", "Eben", "Briar", "Locar"};
static const char *address[5] = {"Entreat to action", "Plea for loyalty", "Reason with them", "Threaten them", "Use physical force"};
static const char *vote_name[3] = {"go back", "stop here", "continue"};

static const uint8_t func_sig[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x38, 0x57, 0x56, 0xC7, 0x46, 0xF0, 0xFF, 0xFF};
static const uint8_t five_sig[] = {0x89, 0x46, 0xFC, 0x8B, 0x46, 0xFC};
static const uint8_t roll_sig[] = {0xFF, 0x76, 0x04, 0xB8, 0x0B, 0x00};
static const uint8_t mods_sig[] = {0x8B, 0x46, 0x04, 0xE9};
static const uint8_t ref_end_sig[] = {0xE9, 0x99, 0x00};
static const uint8_t fac_end_sig[] = {0xEB, 0x17};

void machine_council_game_loaded(Machine *m, uint16_t load_seg) {
    for (int k = 0; k < 6; k++) m->cpu.hook_lin[HOOK_BASE + k] = 0;
    S.cv_func_lin = S.cv_five_lin = S.cv_roll_lin = S.cv_mods_lin = S.cv_ref_end_lin = S.cv_fac_end_lin = 0;
    S.cv_five = 0;
    uint32_t cs = (uint32_t)load_seg << 4;
    if (cs + 0x8700 >= MEM_SIZE || memcmp(m->mem + cs + FUNC_OFF, func_sig, sizeof func_sig) ||
        memcmp(m->mem + cs + FIVE_OFF, five_sig, sizeof five_sig) || memcmp(m->mem + cs + ROLL_OFF, roll_sig, sizeof roll_sig) ||
        memcmp(m->mem + cs + MODS_OFF, mods_sig, sizeof mods_sig) || memcmp(m->mem + cs + REF_END_OFF, ref_end_sig, sizeof ref_end_sig) ||
        memcmp(m->mem + cs + FAC_END_OFF, fac_end_sig, sizeof fac_end_sig)) {
        machine_logf(m, 0, "council: GAME.EXE's vote not found; no council panel\n");
        return;
    }
    m->cpu.hook_lin[HOOK_BASE + 0] = S.cv_five_lin = cs + FIVE_OFF;
    m->cpu.hook_lin[HOOK_BASE + 1] = S.cv_roll_lin = cs + ROLL_OFF;
    m->cpu.hook_lin[HOOK_BASE + 2] = S.cv_mods_lin = cs + MODS_OFF;
    m->cpu.hook_lin[HOOK_BASE + 3] = S.cv_ref_end_lin = cs + REF_END_OFF;
    m->cpu.hook_lin[HOOK_BASE + 4] = S.cv_fac_end_lin = cs + FAC_END_OFF;
    m->cpu.hook_lin[HOOK_BASE + 5] = S.cv_func_lin = cs + FUNC_OFF;
}

static int16_t frame_w(CPU *c, int off) {
    return (int16_t)mem_rw(c, cpu_lin(c, c->s[SS], (uint16_t)((c->r[EBP] & 0xFFFF) + off)));
}
static int clamp20(int v) { return v < 0 ? 0 : v > 20 ? 20 : v; }

/* one leader's line: name, roll (table + d20), heroes' bonus, mood, score, vote */
static int row(char *o, size_t n, int i, int vote, int may_leave, int outvoted) {
    char hero[8] = "";
    int bonus = S.cv_raw[i] - S.cv_roll[i];
    if (bonus) snprintf(hero, sizeof hero, "%+d", bonus);
    return snprintf(o, n, "%-9s%4d%5s%5d%3d %s%s\r", leader[i], S.cv_roll[i], hero, S.cv_delta,
                    clamp20(S.cv_raw[i] + S.cv_delta), vote < 0 ? "no vote" : vote_name[vote],
                    may_leave && outvoted ? " !" : "");
}

static const char legend[] =
    "\nRoll: your words for this leader + d20. Hero: the heroes with you."
    " Camp: -1, no food -10, attacked -3. =: the score (0-20); the higher, the"
    " more the leader follows you. More in Extras > Council.";

int machine_council_hook(Machine *m, CPU *c) {
    uint32_t here = ((uint32_t)c->s[CS] << 4) + c->ip;
    if (!S.cv_five_lin || (here != S.cv_five_lin && here != S.cv_roll_lin && here != S.cv_mods_lin &&
                           here != S.cv_ref_end_lin && here != S.cv_fac_end_lin && here != S.cv_func_lin)) return 0;
    if (here == S.cv_func_lin) { S.cv_five = 0; return 1; }   /* a vote starts */
    if (here == S.cv_five_lin) {   /* the way of address: the vote that follows is shown */
        S.cv_five = 1; S.cv_answer = (int16_t)c->r[EAX];
        return 1;
    }
    if (here == S.cv_roll_lin) {
        S.cv_ent = frame_w(c, 4);
        for (int i = 0; i < 5; i++) S.cv_roll[i] = frame_w(c, -0x0A + 2 * i);
        return 1;
    }
    if (here == S.cv_mods_lin) {
        for (int i = 0; i < 5; i++) S.cv_raw[i] = frame_w(c, -0x0A + 2 * i);
        S.cv_delta = frame_w(c, -0x10);
        uint32_t ds = (uint32_t)c->s[DS] << 4;   /* who is with the refugees, before anyone leaves */
        S.cv_away = 0;
        for (int i = 0; i < 5; i++) if (m->mem[ds + PARTY_KIND + 22 * i]) S.cv_away |= 1 << i;
        return 1;
    }
    int shown = S.cv_five && S.cv_info;
    int answer = S.cv_answer;
    S.cv_five = 0;
    if (!shown || answer < 0 || answer > 4) return 1;
    char body[2400]; size_t k = 0;
    #define ADD(...) do { if (k < sizeof body) k += (size_t)snprintf(body + k, sizeof body - k, __VA_ARGS__); } while (0)
    ADD("Leader   Roll Hero Camp  = Vote\r");
    if (here == S.cv_ref_end_lin) {   /* the council of the refugees */
        int winner = frame_w(c, -0x2C), count[3] = {0, 0, 0}, leaving = 0;
        for (int i = 0; i < 5; i++) {
            if (S.cv_away & (1 << i)) { ADD("%-9s  (with their own people)\r", leader[i]); continue; }
            if (i == 2) { k += (size_t)row(body + k, sizeof body - k, i, -1, 0, 0); continue; }
            int a = frame_w(c, -0x2A + 2 * i), v = a & 7;
            if (v > 2) v = 2;
            count[v]++;
            int out = (a & 8) && v != winner;
            leaving |= out << i;
            k += (size_t)row(body + k, sizeof body - k, i, v, a & 8, v != winner);
        }
        ADD("\nThe council: %s (%d continue, %d stop here, %d go back).", vote_name[winner < 0 || winner > 2 ? 2 : winner],
            count[2], count[1], count[0]);
        for (int i = 0; i < 5; i++) if (leaving & (1 << i)) ADD(" %s's people go their own way.", leader[i]);
        if (leaving) ADD(" (!)");
        ADD(" Eben's vote is not counted.");
        ADD("%s", legend);
        char sub[40]; snprintf(sub, sizeof sub, "%s", address[answer]);
        machine_logf(m, 0, "council: %s -> %s\n", address[answer], vote_name[winner < 0 || winner > 2 ? 2 : winner]);
        machine_text_panel(m, "The Refugee Council", sub, body);
    } else {                          /* a leader's own people */
        int j = S.cv_ent - 2;
        if (j < 0 || j > 4) return 1;
        int v = frame_w(c, -0x0E);
        if (v < 0 || v > 2) v = 2;
        k += (size_t)row(body + k, sizeof body - k, j, v, 0, 0);
        ADD("%s", legend);
        char head[40]; snprintf(head, sizeof head, "%s's people", leader[j]);
        machine_text_panel(m, head, address[answer], body);
    }
    #undef ADD
    return 1;
}

/* Extras > Council */
static const char help[] =
    "WHEN THE COUNCIL VOTES"
    "\nEvery evening at 8 the council meets. With the party at the refugees' camp you"
    " may address it; if you do not, it votes as if you reasoned with it. Away from"
    " the camp it votes as if you entreated it."
    "\nWhen you choose a new goal on the map while the party is with the refugees,"
    " you address them at once. To a grove with food and a few other places they"
    " follow without a vote."
    "\fHOW THE VOTE WORKS"
    "\nEach of the five leaders (Elistan, Brookland, Eben, Briar, Locar) rolls: a"
    " number for your way of address and that leader, plus a d20. Then:"
    "\n- Elistan with the party: Elistan +10, Locar -10."
    "\r- Goldmoon: Briar +15 (else Riverwind: +5)."
    "\r- Gilthanas or Laurana: Brookland +5."
    "\r- Always -1; no food: -10; attacked in the last hour: -3."
    "\nThe score (0-20) gives the vote: continue to your goal, stop here or go back."
    " A high score follows you. Eben's vote is never counted."
    "\nContinue wins unless 'stop here' or 'go back' has more votes; a tie goes against it."
    " Brookland, Briar and Locar may leave with their people when outvoted (Elistan never)."
    "\fWAYS OF ADDRESS"
    "\nThe average number for each leader:"
    "\nWay       Eli  Bro  Ebe  Bri   Loc\r"
    "Entreat  +1.5   +2 +3.5   -2    +4\r"
    "Plea     +5.5 +1.5 +2.5    0    +2\r"
    "Reason     +7 +1.5   -1 +3.5    -1\r"
    "Threaten -2.5    0 +6.5   -5    +7\r"
    "Force      -8   +1 +1.5   -2 +11.5"
    "\nReason with them moves the council most often; without food almost nothing"
    " does. After you address the council a panel shows each leader's roll and"
    " vote; it can be switched off in the ini file.";

void machine_council_help(Machine *m) {
    machine_text_panel(m, "The Refugee Council", "How it decides", help);
}
