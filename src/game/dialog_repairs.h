#ifndef ARCANUM_GAME_DIALOG_REPAIRS_H_
#define ARCANUM_GAME_DIALOG_REPAIRS_H_

#include <stddef.h>

#include "game/feature.h"

// A line of the original dialogue and what an optional rule makes of it.
typedef struct DialogRepair {
    FeatureId rule;
    int script;
    int line;
    int iq; // 0 for the NPC's own lines
    int response;
    // The codes exactly as shipped, stray spaces included, or "" for none.
    const char* conditions;
    const char* actions;
    const char* new_conditions;
    const char* new_actions;
    int quest; // leave the line alone unless this quest is accepted, 0 for none
} DialogRepair;

extern const DialogRepair dialog_repairs[];
extern const size_t dialog_repairs_count;

const DialogRepair* dialog_repair_find(int script, int line, int iq, int response, const char* conditions, const char* actions);

#endif /* ARCANUM_GAME_DIALOG_REPAIRS_H_ */
