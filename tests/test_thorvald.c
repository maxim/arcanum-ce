// `thorvald spectacles`: he gives up the pair he carries at line 681, by the
// action his other replies have. The replies are picked through
// `dialog_select_option` and the pair moves by the game's own `item_transfer`.
// The dialogue below has the shipped numbers and codes, but none of the text.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/dialog.h"
#include "game/feature.h"
#include "game/gamelib.h"
#include "game/item.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/quest.h"
#include "game/script.h"
#include "game/stat.h"

#include "obj_harness.h"
#include "test_harness.h"

enum {
    SCRIPT = 1066,
    SPECTACLES = 2806,
    QUEST = 1042,
    TOO_WEAK = 4, // the hotfixes' local flag: strength 14 or less
};

// test_trade.c: things that lie nowhere can change hands.
extern bool without_world;
// test_dialog_options.c: the NPC can speak.
extern bool armed_speak;

int dialog_collect_pc_options(DialogState* state, int* out);
bool dialog_build_pc_option(int num, int index, DialogState* state);
void dialog_build_exchange(DialogState* state, bool replay);

typedef struct Line {
    int num;
    const char* rest; // from the third field on
} Line;

static const Line shipped[] = {
    { 226, "{}{5}{}{235}{}" },
    { 235, "{b}{}{}{}{in-2806}" },
    { 236, "{}{1}{}{0}{}" },
    { 672, "{}{-4}{}{675}{}" },
    { 673, "{b}{}{}{}{}" },
    { 674, "{}{-4}{}{0}{in-2806, qu1042 2}" },
    { 675, "{b}{}{}{}{}" },
    { 676, "{}{-4}{lf4 1}{0}{co, fl 522}" },
    { 677, "{}{-4}{lf4 0}{681}{}" },
    { 681, "{b}{}{}{}{}" },
    { 682, "{}{-4}{}{0}{}" },
    // Ours: a line without a reply would need the game's stock farewells.
    { 683, "{}{1}{}{0}{}" },
    { 700, "{b}{}{}{}{}" },
    { 701, "{}{1}{}{0}{}" },
};

static DialogState state;
static int64_t spectacles;
static MagicTechRunInfo* spells_before;
static char old_module[TIG_MAX_PATH];

// Starts a talk with the shipped lines, or with `changed` in place of one.
static bool begin(bool on, const Line* changed)
{
    static int seq;
    char path[64];
    FILE* stream;

    CHECK(obj_harness_init());
    snprintf(path, sizeof(path), "./arcanum_test_thorvald%d.dlg", ++seq);
    stream = fopen(path, "wb");
    CHECK(stream != NULL);
    if (stream == NULL) {
        return false;
    }
    for (size_t i = 0; i < SDL_arraysize(shipped); i++) {
        const Line* line = changed != NULL && changed->num == shipped[i].num ? changed : &shipped[i];
        if (line->rest != NULL) {
            fprintf(stream, "{%d}{a}%s\r\n", line->num, line->rest);
        }
    }
    fclose(stream);

    memset(&state, 0, sizeof(state));
    bool loaded = dialog_load(path, &state.dlg);
    remove(path);
    CHECK(loaded);
    if (!loaded) {
        return false;
    }

    snprintf(old_module, sizeof(old_module), "%s", gamelib_current_module_name_get());
    gamelib_current_mode_name_set("Arcanum");
    feature_override(FEATURE_THORVALD_SPECTACLES, on);
    without_world = true;
    armed_speak = true;
    spells_before = magictech_run_info;
    magictech_run_info = calloc(512, sizeof(*magictech_run_info));

    state.script_num = SCRIPT;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    state.npc_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 4);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_STRENGTH, 16);
    // The AI's own numbers aren't loaded, and with zeros he'd attack on sight.
    obj_field_int32_set(state.pc_obj, OBJ_F_FLAGS, obj_field_int32_get(state.pc_obj, OBJ_F_FLAGS) | OF_INVULNERABLE);
    Script script = { { 0, 0 }, SCRIPT };
    obj_arrayfield_script_set(state.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &script);

    spectacles = obj_harness_create_proto(OBJ_TYPE_ARMOR);
    obj_field_int32_set(spectacles, OBJ_F_NAME, SPECTACLES);
    obj_field_int32_set(spectacles, OBJ_F_FLAGS, obj_field_int32_get(spectacles, OBJ_F_FLAGS) | OF_INVENTORY);
    item_insert(spectacles, state.npc_obj, 0);
    return true;
}

static void end(void)
{
    obj_harness_destroy(spectacles);
    obj_harness_destroy(state.npc_obj);
    obj_harness_destroy(state.pc_obj);
    free(magictech_run_info);
    magictech_run_info = spells_before;
    armed_speak = false;
    without_world = false;
    feature_clear_overrides();
    gamelib_current_mode_name_set(old_module);
    dialog_unload(state.dlg);
}

// Picks reply `num` at NPC line `node` as a click does. False if it isn't offered.
static bool say(int node, int num)
{
    int offered[5];
    state.status_num = node;
    state.status = DIALOG_STATUS_CONTINUE;
    int count = dialog_collect_pc_options(&state, offered);
    for (int i = 0; i < count; i++) {
        if (offered[i] == num) {
            CHECK(dialog_build_pc_option(num, 0, &state));
            dialog_select_option(&state, 0);
            return true;
        }
    }
    return false;
}

static int carried(int64_t critter_obj)
{
    return obj_field_int32_get(critter_obj, OBJ_F_CRITTER_INVENTORY_NUM);
}

static bool player_has_them(void)
{
    int64_t owner_obj = OBJ_HANDLE_NULL;
    item_parent(spectacles, &owner_obj);
    CHECK_INT(carried(state.pc_obj) + carried(state.npc_obj), 1);
    return owner_obj == state.pc_obj;
}

static int quest(void)
{
    PcQuestState pc_quest;
    obj_arrayfield_pc_quest_get(state.pc_obj, OBJ_F_PC_QUEST_IDX, QUEST, &pc_quest);
    return pc_quest.state;
}

TEST(giving_in_moves_his_pair_once_and_only_when_on)
{
    CHECK(!feature_default(FEATURE_THORVALD_SPECTACLES));
    for (int on = 0; on <= 1; on++) {
        if (!begin(on, NULL)) {
            return;
        }
        CHECK(say(675, 677));
        CHECK_INT(state.status_num, 681);
        CHECK_INT(state.num_options, 2);
        CHECK_INT(player_has_them(), on);
        CHECK_INT(quest(), 0);

        // Threatening him again finds nothing more to give.
        CHECK(say(675, 677));
        CHECK_INT(state.status_num, 681);
        CHECK_INT(player_has_them(), on);
        CHECK_INT(quest(), 0);
        end();
    }
}

// A save from before the switch was on: he already gave in, but kept them.
TEST(he_still_has_them_after_an_old_talk)
{
    if (!begin(false, NULL)) {
        return;
    }
    CHECK(say(675, 677));
    CHECK(!player_has_them());
    feature_override(FEATURE_THORVALD_SPECTACLES, true);
    CHECK(say(675, 677));
    CHECK(player_has_them());
    end();
}

TEST(redrawing_the_line_gives_nothing)
{
    if (!begin(true, NULL)) {
        return;
    }
    state.status_num = 681;
    dialog_build_exchange(&state, true);
    CHECK_INT(state.num_options, 2);
    CHECK(!player_has_them());
    dialog_build_exchange(&state, false);
    CHECK(player_has_them());
    end();
}

TEST(without_them_he_gives_nothing_else)
{
    if (!begin(true, NULL)) {
        return;
    }
    obj_field_int32_set(spectacles, OBJ_F_NAME, SPECTACLES + 1);
    CHECK(say(675, 677));
    CHECK_INT(state.status_num, 681);
    CHECK(!player_has_them());
    end();
}

TEST(strength_and_intelligence_still_decide)
{
    if (!begin(true, NULL)) {
        return;
    }
    script_local_flag_set(state.npc_obj, SAP_DIALOG, TOO_WEAK, 1);
    CHECK(!say(675, 677));
    script_local_flag_set(state.npc_obj, SAP_DIALOG, TOO_WEAK, 0);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 5);
    CHECK(!say(675, 677));
    CHECK(!player_has_them());
    end();

    // Without the hotfixes the engine doesn't know the condition, so he's
    // never asked. The switch leaves that alone.
    static const Line unknown = { 677, "{}{-4}{st 15}{681}{}" };
    if (!begin(true, &unknown)) {
        return;
    }
    CHECK(!say(675, 677));
    CHECK(!player_has_them());
    end();
}

TEST(his_promise_is_as_before)
{
    for (int on = 0; on <= 1; on++) {
        if (!begin(on, NULL)) {
            return;
        }
        obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 10);
        state.status_num = 235;
        dialog_build_exchange(&state, false);
        CHECK(player_has_them());
        CHECK_INT(quest(), 0);

        // Having them, a threat adds nothing.
        obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 4);
        CHECK(say(675, 677));
        CHECK(player_has_them());
        end();
    }
}

TEST(other_dialogues_and_changed_lines_are_left_alone)
{
    static const Line changed[] = {
        { 235, NULL },
        { 235, "{b}{}{}{}{in-2807}" },
        { 674, NULL },
        { 674, "{}{-4}{}{0}{qu1042 2}" },
        { 677, "{}{-4}{lf4 0}{681}{gf2000 0}" },
        { 681, "{b}{}{}{}{re +0}" },
        { 681, "{b}{}{}{700}{}" },
        { 682, NULL },
        { 682, "{}{-4}{}{0}{in-2806}" },
        { 682, "{}{-4}{}{700}{}" },
    };
    for (size_t i = 0; i < SDL_arraysize(changed); i++) {
        if (!begin(true, &changed[i])) {
            return;
        }
        state.status_num = 681;
        dialog_build_exchange(&state, false);
        CHECK(!player_has_them());
        end();
    }

    if (!begin(true, NULL)) {
        return;
    }
    state.script_num = SCRIPT + 1;
    CHECK(say(675, 677));
    CHECK(!player_has_them());
    state.script_num = SCRIPT;
    gamelib_current_mode_name_set("Vormantown");
    CHECK(say(675, 677));
    CHECK(!player_has_them());
    gamelib_current_mode_name_set("Arcanum");
    state.status_num = 700;
    dialog_build_exchange(&state, false);
    CHECK(!player_has_them());
    CHECK(say(675, 677));
    CHECK(player_has_them());
    end();
}

void test_thorvald_suite(void)
{
    RUN(giving_in_moves_his_pair_once_and_only_when_on);
    RUN(he_still_has_them_after_an_old_talk);
    RUN(redrawing_the_line_gives_nothing);
    RUN(without_them_he_gives_nothing_else);
    RUN(strength_and_intelligence_still_decide);
    RUN(his_promise_is_as_before);
    RUN(other_dialogues_and_changed_lines_are_left_alone);
}
