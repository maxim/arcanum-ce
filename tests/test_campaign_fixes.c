// `loghaire resurrection`, `vollinger resurrection` and `shrouded hills
// ending`. People are raised by the game's own `combat_heal`, which runs the
// scripts below. They have the shipped numbers and codes, but none of the text.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "game/campaign_fixes.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/feature.h"
#include "game/gamelib.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/script.h"

#include "obj_harness.h"
#include "test_harness.h"

enum {
    LOGHAIRE_DYING = 2263,
    LOGHAIRE_RAISED = 3054,
    LOGHAIRE_DEAD = 2690,
    VOLLINGER_DYING = 2274,
    VOLLINGER_AFTER_RAISE = 2273,
    HIT_POINTS = 10,
};

// script.c's cache entry, as test_script.c also repeats it. A script that's
// already in the cache needs no file.
typedef struct TestScriptCacheEntry {
    int script_id;
    DateTime datetime;
    int ref_count;
    ScriptFile* file;
} TestScriptCacheEntry;

extern TestScriptCacheEntry* script_cache_entries;
extern int script_cache_capacity;
extern int* script_global_flags;

// Whoever is being raised here stands on no map, so nothing of him is drawn and
// no blood lies around. test_imports.c and test_compare_fixes.c look at it too.
int64_t raised_off_map;

void __real_object_flags_unset(int64_t obj, unsigned int flags);
void __wrap_object_flags_unset(int64_t obj, unsigned int flags)
{
    if (raised_off_map == OBJ_HANDLE_NULL || raised_off_map != obj) {
        __real_object_flags_unset(obj, flags);
    }
}

static int refusals;

void __real_magictech_error_unressurectable(int64_t obj);
void __wrap_magictech_error_unressurectable(int64_t obj)
{
    if (raised_off_map != OBJ_HANDLE_NULL && raised_off_map == obj) {
        refusals++;
    } else {
        __real_magictech_error_unressurectable(obj);
    }
}

static ScriptCondition loghaire_raised[2];
static ScriptCondition after_raise[12];
static ScriptFile files[2];
static TestScriptCacheEntry cache[2];
static TestScriptCacheEntry* old_cache;
static int old_cache_capacity;
static int flags[MAX_GLOBAL_FLAGS];
static int* old_flags;
static char old_module[TIG_MAX_PATH];
static int lines_spoken;
static MagicTechRunInfo* spells_before;

static void speak(int64_t npc_obj, int64_t pc_obj, const char* str, int speech_id)
{
    (void)npc_obj;
    (void)pc_obj;
    (void)str;
    (void)speech_id;
    lines_spoken++;
}

static ScriptAction action(int type, int operand)
{
    ScriptAction result = { .type = type, .op_type = { SVT_NUMBER }, .op_value = { operand } };
    return result;
}

static void begin(FeatureId feature)
{
    memset(loghaire_raised, 0, sizeof(loghaire_raised));
    loghaire_raised[0].action = (ScriptAction) {
        .type = SAT_ASSIGN_NUM,
        .op_type = { SVT_GL_FLAG, SVT_NUMBER },
        .op_value = { LOGHAIRE_DEAD, 1 },
    };
    loghaire_raised[1].action = action(SAT_RETURN_AND_RUN_DEFAULT, 0);

    // Alive: lines 1 to 6 thank the player, 9 to 11 if he still follows.
    memset(after_raise, 0, sizeof(after_raise));
    after_raise[0].type = SCT_OBJ_IS_DEAD;
    after_raise[0].op_type[0] = SFO_ATTACHEE;
    after_raise[0].action = action(SAT_GOTO, 7);
    after_raise[7].action = action(SAT_FLOAT_LINE, 16);
    after_raise[7].action.op_type[1] = SFO_ATTACHEE;
    after_raise[8].action = action(SAT_RETURN_AND_SKIP_DEFAULT, 0);

    files[0] = (ScriptFile) { .num_entries = 2, .max_entries = 2, .entries = loghaire_raised };
    files[1] = (ScriptFile) { .num_entries = 12, .max_entries = 12, .entries = after_raise };
    memset(cache, 0, sizeof(cache));
    cache[0].script_id = LOGHAIRE_RAISED;
    cache[0].file = &(files[0]);
    cache[1].script_id = VOLLINGER_AFTER_RAISE;
    cache[1].file = &(files[1]);
    old_cache = script_cache_entries;
    old_cache_capacity = script_cache_capacity;
    script_cache_entries = cache;
    script_cache_capacity = 2;

    memset(flags, 0, sizeof(flags));
    old_flags = script_global_flags;
    script_global_flags = flags;
    script_set_callbacks(NULL, speak);
    lines_spoken = 0;
    // No spell is running, but the raised one is looked up among them.
    spells_before = magictech_run_info;
    magictech_run_info = calloc(512, sizeof(*magictech_run_info));

    snprintf(old_module, sizeof(old_module), "%s", gamelib_current_module_name_get());
    gamelib_current_mode_name_set("Arcanum");
    feature_clear_overrides();
    if (feature != FEATURE_COUNT) {
        feature_override(feature, true);
    }
}

static void end(void)
{
    CHECK_INT(cache[0].ref_count, 0);
    CHECK_INT(cache[1].ref_count, 0);
    free(magictech_run_info);
    magictech_run_info = spells_before;
    feature_clear_overrides();
    gamelib_current_mode_name_set(old_module);
    script_set_callbacks(NULL, NULL);
    script_global_flags = old_flags;
    script_cache_entries = old_cache;
    script_cache_capacity = old_cache_capacity;
}

static int64_t corpse(int dying, int raised)
{
    int64_t obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    Script script = { { 0, 0 }, dying };
    obj_arrayfield_script_set(obj, OBJ_F_SCRIPTS_IDX, SAP_DYING, &script);
    script.num = raised;
    obj_arrayfield_script_set(obj, OBJ_F_SCRIPTS_IDX, SAP_RESURRECT, &script);
    obj_field_int32_set(obj, OBJ_F_HP_PTS, HIT_POINTS);
    obj_field_int32_set(obj, OBJ_F_HP_DAMAGE, 10000);
    CHECK(critter_is_dead(obj));
    return obj;
}

// Raises `obj` and returns whether he lives. The script or the engine may refuse.
static bool raise_with(int64_t obj, unsigned int dam_flags)
{
    CombatContext combat;
    memset(&combat, 0, sizeof(combat));
    combat.target_obj = obj;
    combat.dam_flags = dam_flags;
    refusals = 0;
    raised_off_map = obj;
    combat_heal(&combat);
    raised_off_map = OBJ_HANDLE_NULL;
    return !critter_is_dead(obj);
}

static bool raise(int64_t obj)
{
    return raise_with(obj, CDF_RESURRECT | CDF_FULL);
}

// The king's death marked him dead; what does raising him leave?
static int mark_after(FeatureId feature, unsigned int dam_flags, int critter_flags, bool lives)
{
    begin(feature);
    script_global_flag_set(LOGHAIRE_DEAD, 1);
    int64_t king = corpse(LOGHAIRE_DYING, LOGHAIRE_RAISED);
    obj_field_int32_set(king, OBJ_F_CRITTER_FLAGS, critter_flags);
    CHECK_INT(raise_with(king, dam_flags), lives);
    int mark = script_global_flag_get(LOGHAIRE_DEAD);
    obj_harness_destroy(king);
    end();
    return mark;
}

TEST(a_living_king_is_no_longer_marked_dead)
{
    unsigned int resurrect = CDF_RESURRECT | CDF_FULL;
    CHECK_INT(mark_after(FEATURE_LOGHAIRE_RESURRECTION, resurrect, 0, true), 0);
    CHECK_INT(mark_after(FEATURE_COUNT, resurrect, 0, true), 1);

    // Refused, only partly healed, or raised as an undead: he's still gone.
    CHECK_INT(mark_after(FEATURE_LOGHAIRE_RESURRECTION, resurrect, OCF_UNRESSURECTABLE, false), 1);
    CHECK_INT(mark_after(FEATURE_LOGHAIRE_RESURRECTION, CDF_RESURRECT, 0, false), 1);
    CHECK_INT(mark_after(FEATURE_LOGHAIRE_RESURRECTION, resurrect | CDF_REANIMATE, 0, true), 1);
}

TEST(only_the_shipped_reset_is_corrected)
{
    begin(FEATURE_LOGHAIRE_RESURRECTION);
    script_global_flag_set(LOGHAIRE_DEAD, 1);

    // Somebody else with a raise script of his own.
    int64_t other = corpse(VOLLINGER_DYING, VOLLINGER_AFTER_RAISE);
    campaign_raised(other);
    CHECK_INT(script_global_flag_get(LOGHAIRE_DEAD), 1);
    obj_harness_destroy(other);

    int64_t king = corpse(LOGHAIRE_DYING, LOGHAIRE_RAISED);
    gamelib_current_mode_name_set("Vormantown");
    campaign_raised(king);
    CHECK_INT(script_global_flag_get(LOGHAIRE_DEAD), 1);
    gamelib_current_mode_name_set("Arcanum");

    // A mod uses the script for a flag of its own.
    loghaire_raised[0].action.op_value[0] = LOGHAIRE_DEAD + 1;
    campaign_raised(king);
    CHECK_INT(script_global_flag_get(LOGHAIRE_DEAD), 1);

    loghaire_raised[0].action.op_value[0] = LOGHAIRE_DEAD;
    campaign_raised(king);
    CHECK_INT(script_global_flag_get(LOGHAIRE_DEAD), 0);
    obj_harness_destroy(king);
    end();
}

TEST(vollinger_can_be_raised)
{
    begin(FEATURE_COUNT);
    int64_t vollinger = corpse(VOLLINGER_DYING, VOLLINGER_AFTER_RAISE);
    CHECK(!raise(vollinger));
    CHECK_INT(refusals, 1);
    end();

    begin(FEATURE_VOLLINGER_RESURRECTION);
    CHECK(raise(vollinger));
    CHECK_INT(lines_spoken, 0);

    // What the engine itself refuses stays refused.
    obj_field_int32_set(vollinger, OBJ_F_HP_DAMAGE, 10000);
    obj_field_int32_set(vollinger, OBJ_F_CRITTER_FLAGS, OCF_UNRESSURECTABLE);
    CHECK(!raise(vollinger));
    obj_harness_destroy(vollinger);
    end();
}

TEST(other_raise_scripts_still_decide)
{
    begin(FEATURE_VOLLINGER_RESURRECTION);

    // The same script, but on somebody who doesn't get it from dying.
    int64_t other = corpse(0, VOLLINGER_AFTER_RAISE);
    CHECK(!raise(other));
    obj_harness_destroy(other);

    int64_t vollinger = corpse(VOLLINGER_DYING, VOLLINGER_AFTER_RAISE);
    gamelib_current_mode_name_set("Vormantown");
    CHECK(!raise(vollinger));
    gamelib_current_mode_name_set("Arcanum");

    // A mod lets the raise through by itself.
    after_raise[8].action.type = SAT_RETURN_AND_RUN_DEFAULT;
    CHECK(!campaign_raise_script_misplaced(vollinger));
    CHECK(raise(vollinger));
    obj_harness_destroy(vollinger);
    end();
}

#define RUINS "slide\\ShroudedDeath.bmp"
#define VOICE "sound\\speech\\slide\\v42_m.mp3"
#define CREDITS_PAGE "slide\\Credits2.bmp"
#define CREDITS_SOUND "sound\\speech\\slide\\10second.mp3"

static void write_empty(const char* path)
{
    FILE* stream = fopen(path, "wb");
    CHECK(stream != NULL);
    if (stream != NULL) {
        fputc(0, stream);
        fclose(stream);
    }
}

static void check_slide(int slide, const char* bmp, const char* speech, bool swapped)
{
    char bmp_path[TIG_MAX_PATH];
    char speech_path[TIG_MAX_PATH];
    snprintf(bmp_path, sizeof(bmp_path), "%s", bmp);
    snprintf(speech_path, sizeof(speech_path), "%s", speech);
    campaign_ending_slide(slide, bmp_path, sizeof(bmp_path), speech_path, sizeof(speech_path));
    CHECK_STR(bmp_path, swapped ? RUINS : bmp);
    CHECK_STR(speech_path, swapped ? VOICE : speech);
}

TEST(the_ending_tells_of_an_unsettled_bridge)
{
#ifndef _WIN32
    // The game looks for files in the current directory. Use an empty one, so
    // that no real slide or voice can be written over or removed.
    char old_dir[TIG_MAX_PATH];
    char dir[] = "./arcanum_ending_test_XXXXXX";
    bool ready = obj_harness_init() && getcwd(old_dir, sizeof(old_dir)) != NULL
        && mkdtemp(dir) != NULL && chdir(dir) == 0;
    CHECK(ready);
    if (!ready) {
        return;
    }

    begin(FEATURE_SHROUDED_HILLS_ENDING);
    check_slide(46, CREDITS_PAGE, CREDITS_SOUND, false); // Nothing to show instead.

    tig_file_mkdir("slide");
    tig_file_mkdir("sound");
    tig_file_mkdir("sound\\speech");
    tig_file_mkdir("sound\\speech\\slide");
    write_empty("slide/ShroudedDeath.bmp");
    check_slide(46, CREDITS_PAGE, CREDITS_SOUND, false); // The voice is missing.
    write_empty("sound/speech/slide/v42_m.mp3");

    check_slide(46, CREDITS_PAGE, CREDITS_SOUND, true);
    check_slide(45, "slide\\Credits.bmp", CREDITS_SOUND, false);
    check_slide(46, "slide\\custom.bmp", CREDITS_SOUND, false);
    check_slide(46, CREDITS_PAGE, "sound\\speech\\slide\\custom.mp3", false);

    gamelib_current_mode_name_set("Vormantown");
    check_slide(46, CREDITS_PAGE, CREDITS_SOUND, false);
    gamelib_current_mode_name_set("Arcanum");
    feature_override(FEATURE_SHROUDED_HILLS_ENDING, false);
    check_slide(46, CREDITS_PAGE, CREDITS_SOUND, false);
    end();

    remove("sound/speech/slide/v42_m.mp3");
    remove("sound/speech/slide");
    remove("sound/speech");
    remove("sound");
    remove("slide/ShroudedDeath.bmp");
    remove("slide");
    CHECK_INT(chdir(old_dir), 0);
    CHECK_INT(rmdir(dir), 0);
#endif
}

void test_campaign_fixes_suite(void)
{
    RUN(a_living_king_is_no_longer_marked_dead);
    RUN(only_the_shipped_reset_is_corrected);
    RUN(vollinger_can_be_raised);
    RUN(other_raise_scripts_still_decide);
    RUN(the_ending_tells_of_an_unsettled_bridge);
}
