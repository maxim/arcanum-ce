// Slips in the shipped campaign's own data, each with its own switch. They're
// inferences about what was meant, so all are off by default. Each first looks
// for exactly what shipped, so a mod or patch with its own version is left alone.
#include "game/campaign_fixes.h"

#include <stdio.h>
#include <string.h>

#include <tig/tig.h>

#include "game/feature.h"
#include "game/gamelib.h"
#include "game/obj.h"
#include "game/script.h"

enum {
    LOGHAIRE_DYING = 2263,
    LOGHAIRE_RAISED = 3054,
    LOGHAIRE_DEAD_FLAG = 2690,
    VOLLINGER_DYING = 2274,
    VOLLINGER_AFTER_RAISE = 2273,
    SPIRIT_LINE = 16,
    BRIDGE_UNSETTLED_SLIDE = 46,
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

    // The refusal: if he's dead, go to 7, say the spirit's line, skip the default.
    ScriptCondition dead;
    ScriptCondition speak;
    ScriptCondition refuse;
    // The shipped handler has no flags. Even identical instructions
    // can be a one-time refusal if the script removes itself.
    ScriptFlags flags;
    return script_flags(&raised, &flags)
        && flags == 0
        && script_entry_get(&raised, 0, &dead)
        && script_entry_get(&raised, 7, &speak)
        && script_entry_get(&raised, 8, &refuse)
        && dead.type == SCT_OBJ_IS_DEAD
        && dead.op_type[0] == SFO_ATTACHEE
        && dead.action.type == SAT_GOTO
        && is_number(&(dead.action), 0, 7)
        && speak.type == SCT_TRUE
        && speak.action.type == SAT_FLOAT_LINE
        && is_number(&(speak.action), 0, SPIRIT_LINE)
        && speak.action.op_type[1] == SFO_ATTACHEE
        && refuse.type == SCT_TRUE
        && refuse.action.type == SAT_RETURN_AND_SKIP_DEFAULT;
}

// `loghaire resurrection`: whether raising `obj` is about to run the king's
// faulty reset. Ask before the raise, as a script can put another in its place.
//
// King Loghaire's death sets a flag that only the ending reads (script 2922),
// to tell of his reign or of his death. Script 3054, "Loghaire resurrect flag
// reset", runs when he's raised, but sets the flag again. The resets for
// Magnus (3000), Thorvald (3082) and Arronax (3075) all clear theirs.
//
// It runs before the engine knows whether the raise works, so the flag is
// cleared afterwards (`campaign_unmark_king`), not by changing what 3054 assigns.
//
// Based on adraenor's arcanum-modern 783c78af.
bool campaign_king_rises(int64_t obj)
{
    if (!in_campaign_with(FEATURE_LOGHAIRE_RESURRECTION)) {
        return false;
    }

    Script raised = attached_script(obj, SAP_RESURRECT);
    ScriptCondition reset;
    ScriptCondition done;
    return raised.num == LOGHAIRE_RAISED
        && attached_script(obj, SAP_DYING).num == LOGHAIRE_DYING
        && script_entry_get(&raised, 0, &reset)
        && script_entry_get(&raised, 1, &done)
        && reset.type == SCT_TRUE
        && reset.action.type == SAT_ASSIGN_NUM
        && reset.action.op_type[0] == SVT_GL_FLAG
        && reset.action.op_value[0] == LOGHAIRE_DEAD_FLAG
        && is_number(&(reset.action), 1, 1)
        && done.type == SCT_TRUE
        && done.action.type == SAT_RETURN_AND_RUN_DEFAULT;
}

// The king is alive again, and not as an undead.
void campaign_unmark_king(void)
{
    script_global_flag_set(LOGHAIRE_DEAD_FLAG, 0);
}

// `shrouded hills ending`: swaps the files of an ending slide.
//
// Script 2928 tells what became of Shrouded Hills. If the thieves were neither
// driven off nor helped, for example after paying their toll, it asks for
// slide 46. In slide.mes that's the second page of the credits, without a
// voice. One of the two voices that no slide uses, v42_m, tells just this
// case: almost word for word slide 7, in which the player ruined the town for
// the thieves, only here they find somebody else. So it gets slide 7's picture
// of the ruins too; slide 10, another sad end for the town, also shows it.
//
// Nothing else in the ending asks for a page of the credits. They have a show
// of their own, which the caller leaves alone.
//
// Based on adraenor's arcanum-modern 783c78af.
void campaign_ending_slide(int slide, char* bmp_path, size_t bmp_path_size, char* speech_path, size_t speech_path_size)
{
    static const char ruins[] = "slide\\ShroudedDeath.bmp";
    static const char voice[] = "sound\\speech\\slide\\v42_m.mp3";

    if (slide == BRIDGE_UNSETTLED_SLIDE
        && in_campaign_with(FEATURE_SHROUDED_HILLS_ENDING)
        && SDL_strcasecmp(bmp_path, "slide\\Credits2.bmp") == 0
        && SDL_strcasecmp(speech_path, "sound\\speech\\slide\\10second.mp3") == 0
        && tig_file_exists(ruins, NULL)
        && tig_file_exists(voice, NULL)) {
        snprintf(bmp_path, bmp_path_size, "%s", ruins);
        snprintf(speech_path, speech_path_size, "%s", voice);
    }
}
