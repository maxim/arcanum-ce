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
