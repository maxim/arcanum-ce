// Slips in the shipped campaign's own data, each with its own switch. They're
// inferences about what was meant, so all are off by default. Each first looks
// for exactly what shipped, so a mod or patch with its own version is left alone.
#include "game/campaign_fixes.h"

#include <string.h>

#include "game/feature.h"
#include "game/gamelib.h"
#include "game/obj.h"
#include "game/script.h"

enum {
    LOGHAIRE_RAISED = 3054,
    LOGHAIRE_DEAD_FLAG = 2690,
    VOLLINGER_DYING = 2274,
    VOLLINGER_AFTER_RAISE = 2273,
    SPIRIT_LINE = 16,
};

static Script attached_script(int64_t obj, ScriptAttachmentPoint point)
{
    Script script;
    obj_arrayfield_script_get(obj, OBJ_F_SCRIPTS_IDX, point, &script);
    return script;
}

static bool in_campaign_with(FeatureId feature)
{
    return feature_enabled(feature)
        && strcmp(gamelib_current_module_name_get(), "Arcanum") == 0;
}

static bool is_number(const ScriptAction* action, int slot, int value)
{
    return action->op_type[slot] == SVT_NUMBER && action->op_value[slot] == value;
}

// `vollinger resurrection`: whether the script that runs when `obj` is raised
// is there by mistake, and has to be skipped.
//
// When a companion dies, his dying script hands him another one for talking:
// it speaks for his spirit while he's dead, then thanks the player and offers
// to join again. Vollinger (dying script 2274) gets 2273. Only he also has it
// where the script for the raise itself belongs. He's still dead at that
// moment, so it speaks for the spirit and refuses the raise, and the thanks
// can never be heard. The others have nothing there, or reset a flag.
//
// Found by Simarglok, arcanum-steamwoven cbeda19f (MIT).
bool campaign_raise_script_misplaced(int64_t obj)
{
    if (!in_campaign_with(FEATURE_VOLLINGER_RESURRECTION)) {
        return false;
    }

    Script raised = attached_script(obj, SAP_RESURRECT);
    if (raised.num != VOLLINGER_AFTER_RAISE
        || attached_script(obj, SAP_DYING).num != VOLLINGER_DYING) {
        return false;
    }

    // The refusal: if dead, go to 7, say the spirit's line, skip the default.
    ScriptCondition dead;
    ScriptCondition speak;
    ScriptCondition refuse;
    return script_entry_get(&raised, 0, &dead)
        && script_entry_get(&raised, 7, &speak)
        && script_entry_get(&raised, 8, &refuse)
        && dead.type == SCT_OBJ_IS_DEAD
        && dead.action.type == SAT_GOTO
        && is_number(&(dead.action), 0, 7)
        && speak.type == SCT_TRUE
        && speak.action.type == SAT_FLOAT_LINE
        && is_number(&(speak.action), 0, SPIRIT_LINE)
        && refuse.type == SCT_TRUE
        && refuse.action.type == SAT_RETURN_AND_SKIP_DEFAULT;
}

// `loghaire resurrection`: `obj` is alive again, and not as an undead.
//
// King Loghaire's death sets a flag that only the ending reads (script 2922),
// to tell of his reign or of his death. Script 3054, "Loghaire resurrect flag
// reset", runs when he's raised, but sets the flag again. The resets for
// Magnus (3000), Thorvald (3082) and Arronax (3075) all clear theirs.
//
// Scripts run before the engine knows whether the raise works, so clear the
// flag here, afterwards, rather than change what 3054 assigns.
//
// Based on adraenor's arcanum-modern 783c78af.
void campaign_raised(int64_t obj)
{
    if (!in_campaign_with(FEATURE_LOGHAIRE_RESURRECTION)) {
        return;
    }

    Script raised = attached_script(obj, SAP_RESURRECT);
    ScriptCondition reset;
    if (raised.num == LOGHAIRE_RAISED
        && script_entry_get(&raised, 0, &reset)
        && reset.type == SCT_TRUE
        && reset.action.type == SAT_ASSIGN_NUM
        && reset.action.op_type[0] == SVT_GL_FLAG
        && reset.action.op_value[0] == LOGHAIRE_DEAD_FLAG
        && is_number(&(reset.action), 1, 1)) {
        script_global_flag_set(LOGHAIRE_DEAD_FLAG, 0);
    }
}
