// Lines of the original dialogue whose codes don't do what the people say.
// In each case another reply of the same person shows what was meant.
//
// A row only applies to the shipped line, so that a mod or a later patch with
// its own version wins. Both the original and the patched game have all of
// them: `arcanum-dlg-dump <repo-list> -repairs` checks that.
#include "game/dialog_repairs.h"

#include <SDL3/SDL.h>

#include <string.h>

// clang-format off
const DialogRepair dialog_repairs[] = {
    // Radcliffe thanks you for the ring, but it stays in your bag and his gang
    // still comes after it. 87 and 91 do hand it over.
    { FEATURE_QUEST_HANDOVERS, 1329, 97, 5, 101, "in 2804", "", "in 2804", "in 2804, gf2311 1, lf3 1", 0 },
    { FEATURE_QUEST_HANDOVERS, 1329, 99, -4, 101, "in 2804", "", "in 2804", "in 2804, gf2311 1, lf3 1", 0 },
    // Nor does the gang take it from a character of low Intelligence. 77 does.
    { FEATURE_QUEST_HANDOVERS, 1704, 81, -4, 86, "in 2804", "", "in 2804", "in 2804", 0 },

    // Randver rewards the news of where Thorvald is (78), but not bringing him
    // home, and then never speaks of it again.
    { FEATURE_QUEST_HANDOVERS, 1067, 79, 5, 87, "gf1049 1", "", "gf1049 1", "qu1042 4", 1042 },
    { FEATURE_QUEST_HANDOVERS, 1067, 80, 5, 90, "gf1046 1", "", "gf1046 1", "qu1042 4", 1042 },

    // Winde and Thrayne hear that the man you were to find is dead, and the
    // quest stays open for good. Winde has lines for a failed one. Thrayne can
    // be told by a player who never agreed to look.
    { FEATURE_QUEST_HANDOVERS, 1394, 107, 0, 0, "", "lf2 1", "", "lf2 1, qu1079 6", 1079 },
    { FEATURE_QUEST_HANDOVERS, 1472, 231, 0, 0, "", "", "", "qu1091 6", 1091 },
    { FEATURE_QUEST_HANDOVERS, 1472, 224, 5, 0, "gf2194 1", "fl 341 ,co", "gf2194 1", "qu1091 6, fl 341 ,co", 1091 },

    // D'ak Taan offers a job, and you already have what he wants. He never
    // takes the statue, as its flag is misspelled, and the poison doesn't count
    // as the job done. Handing it over is taking the job and finishing it.
    { FEATURE_QUEST_HANDOVERS, 1010, 171, 5, 147, "in 3611, lf10 1", "in 3611", "in 3611, lf10 1", "in 3611, qu1007 2, qu1007 4", 0 },
    { FEATURE_QUEST_HANDOVERS, 1010, 172, 5, 147, "in 5604, l9 1", "in 5604", "in 5604, lf9 1", "in 5604, qu1006 2, qu1006 4", 0 },

    // Thorvald names his price, you agree, and he forgets to take it. For the
    // moonshine he gives you a bottle instead of taking yours.
    { FEATURE_AGREED_PRICES, 1066, 417, 5, 467, "$$1500, ha -4", "", "$$1500, ha -4", "$$-1500", 0 },
    { FEATURE_AGREED_PRICES, 1066, 423, 5, 463, "in 3602,ps 9,lf24 1", "in -3602", "in 3602,ps 9,lf24 1", "in 3602", 0 },
    { FEATURE_AGREED_PRICES, 1066, 446, 5, 467, "$$1500", "qu1042 2", "$$1500", "$$-1500, qu1042 2", 0 },
    { FEATURE_AGREED_PRICES, 1066, 447, 5, 467, "$$1500", "al -100", "$$1500", "$$-1500, al -100", 0 },
    { FEATURE_AGREED_PRICES, 1066, 540, 5, 26, "$$1000,lf21 1", "", "$$1000,lf21 1", "$$-1000", 0 },
    { FEATURE_AGREED_PRICES, 1066, 542, 5, 26, "ha 9,$$500", "lf21 0,lf22 1", "ha 9,$$500", "$$-500, lf21 0,lf22 1", 0 },
    { FEATURE_AGREED_PRICES, 1066, 546, 5, 26, "$$500,lf22 1", "", "$$500,lf22 1", "$$-500", 0 },
    // Now that it costs something, the rich can decline too. And don't let
    // anybody leave between paying and the map, or he charges them again.
    { FEATURE_AGREED_PRICES, 1066, 541, 5, 0, "$$-999,lf21 1", "fl 525", "lf21 1", "fl 525", 0 },
    { FEATURE_AGREED_PRICES, 1066, 547, 5, 0, "$$-499,lf22 1", "fl 525", "lf22 1", "fl 525", 0 },
    { FEATURE_AGREED_PRICES, 1066, 28, 5, 0, "", "", "gf2526 1", "", 0 },

    // Parnell agrees on a price for Gar and then never sells him, as the money
    // is checked with one $ instead of two. For the pelt he pays you.
    { FEATURE_AGREED_PRICES, 1079, 83, 5, 377, "lf15 1, gf1095 0, $2750", "", "lf15 1, gf1095 0, $$2750", "", 0 },
    { FEATURE_AGREED_PRICES, 1079, 84, 5, 383, "lf16 1, gf1095 0, $2500", "", "lf16 1, gf1095 0, $$2500", "", 0 },
    { FEATURE_AGREED_PRICES, 1079, 85, 5, 389, "lf17 1, gf1095 0, $2250", "", "lf17 1, gf1095 0, $$2250", "", 0 },
    { FEATURE_AGREED_PRICES, 1079, 339, 5, 297, "$$1250", "$$1250 ", "$$1250", "$$-1250", 0 },
    { FEATURE_AGREED_PRICES, 1079, 341, -4, 297, "$$1250", "$$1250 ", "$$1250", "$$-1250", 0 },
    // He forgets that you'll be back with 1,750, but not with less (332, 338).
    { FEATURE_AGREED_PRICES, 1079, 323, 5, 327, "$$ -1750", "lf11 1 ", "$$ -1750", "lf11 1, lf7 1", 0 },
    { FEATURE_AGREED_PRICES, 1079, 325, -4, 327, "$$ -1750", "lf11 1 ", "$$ -1750", "lf11 1, lf7 1", 0 },

    // Farad pays for the same news on every visit. He notes that he's heard it
    // (246), but nothing asks.
    { FEATURE_AGREED_PRICES, 1005, 221, 5, 223, "", "", "lf3 0", "", 0 },

    // "Here money!", says a character of low Intelligence, and keeps it.
    { FEATURE_AGREED_PRICES, 1278, 15, -4, 108, "$$250, gf2106 1, qu1059 2", "", "$$250, gf2106 1, qu1059 2", "$$-250", 0 },
    { FEATURE_AGREED_PRICES, 1083, 216, -4, 237, "$$600, ha-13", "", "$$600, ha-13", "$$-600", 0 },

    // Come back to Bingham, Almstead or Hallaway with too little, and they
    // take nothing but hand over the goods. The same deal on the spot asks for
    // the money first. Everybody has another reply that leaves.
    { FEATURE_AGREED_PRICES, 1083, 59, 5, 190, "lf6 0, lf1 1", "$$-500", "lf6 0, lf1 1, $$500", "$$-500", 0 },
    { FEATURE_AGREED_PRICES, 1083, 60, 5, 190, "lf6 0, lf2 1", "$$-475", "lf6 0, lf2 1, $$475", "$$-475", 0 },
    { FEATURE_AGREED_PRICES, 1083, 61, 5, 190, "lf6 0, lf3 1", "$$-450", "lf6 0, lf3 1, $$450", "$$-450", 0 },
    { FEATURE_AGREED_PRICES, 1083, 62, 5, 190, "lf6 0, lf4 1", "$$-425", "lf6 0, lf4 1, $$425", "$$-425", 0 },
    { FEATURE_AGREED_PRICES, 1083, 63, 5, 190, "lf6 0, lf5 1", "$$-400", "lf6 0, lf5 1, $$400", "$$-400", 0 },
    { FEATURE_AGREED_PRICES, 1083, 203, -4, 237, "lf12 1, lf14 0", "$$-600", "lf12 1, lf14 0, $$600", "$$-600", 0 },
    { FEATURE_AGREED_PRICES, 1083, 204, -4, 237, "lf8 1, lf14 0", "$$-575", "lf8 1, lf14 0, $$575", "$$-575", 0 },
    { FEATURE_AGREED_PRICES, 1083, 205, -4, 237, "lf9 1, lf14 0", "$$-550", "lf9 1, lf14 0, $$550", "$$-550", 0 },
    { FEATURE_AGREED_PRICES, 1083, 206, -4, 237, "lf10 1, lf14 0", "$$-525", "lf10 1, lf14 0, $$525", "$$-525", 0 },
    { FEATURE_AGREED_PRICES, 1083, 207, -4, 237, "lf11 1, lf14 0", "$$-500", "lf11 1, lf14 0, $$500", "$$-500", 0 },
    { FEATURE_AGREED_PRICES, 1727, 7, 5, 154, "lf5 1, qb1083 2", "$$ -80", "lf5 1, qb1083 2, $$80", "$$ -80", 0 },
    { FEATURE_AGREED_PRICES, 1727, 10, -4, 154, "lf5 1, qb1083 2", "$$ -80", "lf5 1, qb1083 2, $$80", "$$ -80", 0 },
    { FEATURE_AGREED_PRICES, 1726, 119, 5, -2, "lf 10 0, gf 2400 0", "$$ -25, lf 11 0, lf 10 1, gf 2326 1", "$$25, lf 10 0, gf 2400 0", "$$ -25, lf 11 0, lf 10 1, gf 2326 1", 0 },
    { FEATURE_AGREED_PRICES, 1726, 121, -4, -2, "lf 10 0, gf 2400 0", "$$ -25, lf 11 0, lf 10 1, gf 2326 1", "$$25, lf 10 0, gf 2400 0", "$$ -25, lf 11 0, lf 10 1, gf 2326 1", 0 },
};
// clang-format on

const size_t dialog_repairs_count = SDL_arraysize(dialog_repairs);

const DialogRepair* dialog_repair_find(int script, int line, int iq, int response, const char* conditions, const char* actions)
{
    for (size_t i = 0; i < SDL_arraysize(dialog_repairs); i++) {
        const DialogRepair* repair = &(dialog_repairs[i]);
        if (repair->script == script
            && repair->line == line
            && repair->iq == iq
            && repair->response == response
            && strcmp(conditions != NULL ? conditions : "", repair->conditions) == 0
            && strcmp(actions != NULL ? actions : "", repair->actions) == 0) {
            return repair;
        }
    }
    return NULL;
}
