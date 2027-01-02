// `quest handovers` and `agreed prices`: each line in the table, through the
// engine's own ways to show a reply, choose it and run the NPC's line.
// Whether the table has the shipped lines is checked against the game's
// archives by `arcanum-dlg-dump <repo-list> -repairs`.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/dialog.h"
#include "game/dialog_repairs.h"
#include "game/feature.h"
#include "game/gamelib.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/quest.h"
#include "game/script.h"
#include "game/stat.h"

#include "obj_harness.h"
#include "test_harness.h"

int dialog_collect_pc_options(DialogState* state, int* out);
bool dialog_build_pc_option(int num, int index, DialogState* state);
void dialog_build_exchange(DialogState* state, bool replay);
bool dialog_check_conditions(DialogState* state, char* str);

extern int* script_global_flags;
// test_dialog_options.c: the NPC can speak.
extern bool armed_speak;
// test_dialog_conditions.c: quest data isn't loaded, so note the changes.
extern bool noting_quests;
extern char noted_quests[128];

static DialogState state;
static int64_t purse;
static int64_t till;
static int64_t goods;
static int* flags_before;
static char old_module[TIG_MAX_PATH];

// One way in which a mod could have changed the line.
typedef enum Change {
    SHIPPED,
    NUMBER,
    CONDITIONS,
    ACTIONS,
    RESPONSE,
    INTELLIGENCE,
    GENDER,
    PARENT,
    CHANGES,
} Change;

static const char* text(const char* str)
{
    return str != NULL ? str : "";
}

// The line's codes as loaded, without the marker for its parent.
static int loaded_line;
static char loaded_conditions[128];
static char loaded_actions[128];

// Loads the line with a node before and after it. An NPC's has a reply too.
static bool begin(const DialogRepair* row, Change change)
{
    static int seq;
    char path[64];
    char parent[16] = "";
    int response = row->response + (change == RESPONSE ? 1 : 0);
    loaded_line = row->line + (change == NUMBER ? 1 : 0);

    CHECK(obj_harness_init());
    snprintf(path, sizeof(path), "./arcanum_test_repairs%d.dlg", ++seq);
    FILE* stream = fopen(path, "wb");
    CHECK(stream != NULL);
    if (stream == NULL) return false;
    // A voice file, or a flag that's clear unless the test sets it.
    snprintf(loaded_conditions, sizeof(loaded_conditions), "%s%s", row->conditions,
        change != CONDITIONS ? "" : row->iq == 0 ? "1"
                                                 : " lf30 0");
    snprintf(loaded_actions, sizeof(loaded_actions), "%s%s", row->actions, change == ACTIONS ? " lf30 0" : "");
    if (change == PARENT) snprintf(parent, sizeof(parent), "@%d ", loaded_line - 1);

    if (row->iq == 0) {
        fprintf(stream, "{%d}{a}{b}{}{%s}{%d}{%s}\r\n{%d}{a}{}{1}{}{0}{}\r\n",
            loaded_line, loaded_conditions, response, loaded_actions, loaded_line + 1);
    } else {
        fprintf(stream, "{%d}{a}{b}{}{}{}{}\r\n{%d}{a}{%s}{%d}{%s%s}{%d}{%s}\r\n",
            loaded_line - 1, loaded_line, change == GENDER ? "1" : "", row->iq - (change == INTELLIGENCE ? 1 : 0),
            parent, loaded_conditions, response, loaded_actions);
    }
    fprintf(stream, "{%d}{a}{b}{}{}{}{}\r\n", loaded_line + 2);
    fclose(stream);

    memset(&state, 0, sizeof(state));
    bool loaded = dialog_load(path, &state.dlg);
    remove(path);
    CHECK(loaded);
    if (!loaded) return false;

    snprintf(old_module, sizeof(old_module), "%s", gamelib_current_module_name_get());
    gamelib_current_mode_name_set("Arcanum");
    feature_override(row->rule, true);
    armed_speak = true;
    noting_quests = true;
    flags_before = script_global_flags;
    script_global_flags = calloc(MAX_GLOBAL_FLAGS, sizeof(int));

    state.script_num = row->script;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    state.npc_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, row->iq < 0 ? 4 : 8);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_GENDER, 1);
    // The AI's own numbers aren't loaded, and with zeros they'd attack on sight.
    obj_field_int32_set(state.pc_obj, OBJ_F_FLAGS, obj_field_int32_get(state.pc_obj, OBJ_F_FLAGS) | OF_INVULNERABLE);
    Script handler = { { 0, 0 }, row->script };
    obj_arrayfield_script_set(state.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &handler);
    purse = obj_harness_create_proto(OBJ_TYPE_GOLD);
    obj_field_int32_set(purse, OBJ_F_GOLD_QUANTITY, 5000);
    obj_field_handle_set(state.pc_obj, OBJ_F_CRITTER_GOLD, purse);
    till = obj_harness_create_proto(OBJ_TYPE_GOLD);
    obj_field_int32_set(till, OBJ_F_GOLD_QUANTITY, 1);
    obj_field_handle_set(state.npc_obj, OBJ_F_CRITTER_GOLD, till);
    goods = obj_harness_create_proto(OBJ_TYPE_ARMOR);
    obj_field_int32_set(goods, OBJ_F_FLAGS, obj_field_int32_get(goods, OBJ_F_FLAGS) | OF_INVENTORY);
    item_insert(goods, state.pc_obj, 0);
    return true;
}

static void end(void)
{
    obj_harness_destroy(goods);
    obj_harness_destroy(till);
    obj_harness_destroy(purse);
    obj_harness_destroy(state.npc_obj);
    obj_harness_destroy(state.pc_obj);
    free(script_global_flags);
    script_global_flags = flags_before;
    noting_quests = false;
    armed_speak = false;
    feature_clear_overrides();
    gamelib_current_mode_name_set(old_module);
    dialog_unload(state.dlg);
}

static void set_quest(int num, int value)
{
    PcQuestState quest = { 0 };
    quest.state = value;
    obj_arrayfield_pc_quest_set(state.pc_obj, OBJ_F_PC_QUEST_IDX, num, &quest);
}

// Gives the player everything `conditions` asks for, except skills.
// `flip` turns every flag the other way.
static void stage(const char* conditions, bool flip)
{
    for (const char* pch = conditions; *pch != '\0'; pch++) {
        int num;
        int value;
        if (sscanf(pch, "lf%d %d", &num, &value) == 2) {
            script_local_flag_set(state.npc_obj, SAP_DIALOG, num, value != flip);
        } else if (sscanf(pch, "gf%d %d", &num, &value) == 2) {
            script_global_flag_set(num, value != flip);
        } else if (sscanf(pch, "qu%d %d", &num, &value) == 2) {
            set_quest(num, value);
        } else if (sscanf(pch, "in %d", &num) == 1) {
            obj_field_int32_set(goods, OBJ_F_NAME, num);
        }
    }
}

static bool passes(const char* conditions)
{
    char buffer[128];
    snprintf(buffer, sizeof(buffer), "%s", conditions);
    return dialog_check_conditions(&state, buffer);
}

static bool offered(void)
{
    int replies[5];
    state.status_num = loaded_line - 1;
    return dialog_collect_pc_options(&state, replies) > 0 && replies[0] == loaded_line;
}

// What hearing the NPC's line does to the quests.
static const char* quests_after(void)
{
    noted_quests[0] = '\0';
    state.status = DIALOG_STATUS_CONTINUE;
    state.status_num = loaded_line;
    dialog_build_exchange(&state, false);
    return noted_quests;
}

static const char* quest_codes(const char* actions)
{
    static char codes[128];
    codes[0] = '\0';
    for (const char* pch = actions; (pch = strstr(pch, "qu")) != NULL; pch++) {
        int num;
        int value;
        if (sscanf(pch, "qu%d %d", &num, &value) == 2) {
            snprintf(codes + strlen(codes), sizeof(codes) - strlen(codes), "%d=%d ", num, value);
        }
    }
    return codes;
}

// Checks every place that reads the line's codes, for a rich and a poor player
// and with the flags as the line wants them and the other way.
static void check_codes(const DialogRepair* row, bool repaired)
{
    const char* conditions = repaired ? row->new_conditions : loaded_conditions;
    const char* actions = repaired ? row->new_actions : loaded_actions;
    bool differ = false;

    if (row->quest != 0) set_quest(row->quest, QUEST_STATE_ACCEPTED);
    if (row->iq == 0) {
        CHECK_STR(quests_after(), quest_codes(actions));
        return;
    }

    CHECK(dialog_build_pc_option(loaded_line, 0, &state));
    CHECK_STR(text(state.actions[0]), actions);
    for (int i = 0; i < 4; i++) {
        stage(row->new_conditions, (i & 1) != 0);
        obj_field_int32_set(purse, OBJ_F_GOLD_QUANTITY, (i & 2) != 0 ? 10 : 5000);
        CHECK_INT(offered(), passes(conditions));
        differ |= passes(loaded_conditions) != passes(row->new_conditions);
    }
    // Otherwise this couldn't tell which of the two were read.
    CHECK(differ || strcmp(row->conditions, row->new_conditions) == 0);
}

TEST(each_line_follows_its_rule)
{
    for (size_t i = 0; i < dialog_repairs_count; i++) {
        const DialogRepair* row = &dialog_repairs[i];
        CHECK(row->rule == FEATURE_QUEST_HANDOVERS || row->rule == FEATURE_AGREED_PRICES);
        CHECK(!feature_default(row->rule));
        CHECK(strcmp(row->conditions, row->new_conditions) != 0 || strcmp(row->actions, row->new_actions) != 0);
        // An NPC line's conditions name its voice file.
        CHECK(row->iq != 0 || strcmp(row->conditions, row->new_conditions) == 0);
        if (!begin(row, SHIPPED)) return;
        check_codes(row, true);

        // The other rule doesn't do.
        feature_override(row->rule, false);
        feature_override(row->rule == FEATURE_AGREED_PRICES ? FEATURE_QUEST_HANDOVERS : FEATURE_AGREED_PRICES, true);
        check_codes(row, false);
        feature_override(row->rule, true);

        gamelib_current_mode_name_set("Vormantown");
        check_codes(row, false);
        gamelib_current_mode_name_set("Arcanum");

        // Somebody else's dialogue, or his own read out by another script.
        state.script_num++;
        check_codes(row, false);
        state.script_num--;
        Script handler = { { 0, 0 }, row->script + 1 };
        obj_arrayfield_script_set(state.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &handler);
        check_codes(row, false);
        // Nor is a copy under another number his.
        state.script_num++;
        check_codes(row, false);
        state.script_num--;
        handler.num = row->script;
        obj_arrayfield_script_set(state.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &handler);

        // And nothing of it has stuck to the loaded dialogue.
        check_codes(row, true);
        end();
    }
}

TEST(a_changed_line_is_left_alone)
{
    for (size_t i = 0; i < dialog_repairs_count; i++) {
        const DialogRepair* row = &dialog_repairs[i];
        for (Change change = NUMBER; change < CHANGES; change++) {
            // An NPC's line has no such fields.
            if (row->iq == 0 && change > RESPONSE) break;
            if (!begin(row, change)) return;
            check_codes(row, false);
            end();
        }
    }
}

TEST(no_quest_ends_that_was_not_accepted)
{
    for (size_t i = 0; i < dialog_repairs_count; i++) {
        const DialogRepair* row = &dialog_repairs[i];
        if (row->rule != FEATURE_QUEST_HANDOVERS || strstr(row->new_actions, "qu") == NULL) continue;
        if (!begin(row, SHIPPED)) return;
        for (int quest = QUEST_STATE_UNKNOWN; quest <= QUEST_STATE_BOTCHED && row->quest != 0; quest++) {
            set_quest(row->quest, quest);
            if (row->iq == 0) {
                CHECK_STR(quests_after(), quest == QUEST_STATE_ACCEPTED ? quest_codes(row->new_actions) : "");
            } else {
                CHECK(dialog_build_pc_option(loaded_line, 0, &state));
                CHECK_STR(text(state.actions[0]), quest == QUEST_STATE_ACCEPTED ? row->new_actions : row->actions);
            }
        }
        // D'ak Taan's is accepted on the spot.
        if (row->quest == 0) {
            int num;
            int value;
            CHECK_INT(row->script, 1010);
            CHECK_INT(sscanf(strstr(row->new_actions, "qu"), "qu%d %d", &num, &value), 2);
            CHECK_INT(value, QUEST_STATE_ACCEPTED);
        }
        end();
    }
}

static const DialogRepair* find(int script, int line)
{
    for (size_t i = 0; i < dialog_repairs_count; i++) {
        if (dialog_repairs[i].script == script && dialog_repairs[i].line == line) return &dialog_repairs[i];
    }
    return NULL;
}

// Shows the reply and picks it as a click does, for real money.
static int gold_left(int script, int line, bool on, int gold)
{
    const DialogRepair* row = find(script, line);
    CHECK(row != NULL);
    if (row == NULL || !begin(row, SHIPPED)) return -1;
    feature_override(row->rule, on);
    stage(row->new_conditions, false);
    obj_field_int32_set(purse, OBJ_F_GOLD_QUANTITY, gold);
    int left = -1;
    if (offered()) {
        CHECK(dialog_build_pc_option(loaded_line, 0, &state));
        state.status = DIALOG_STATUS_CONTINUE;
        dialog_select_option(&state, 0);
        left = item_gold_get(state.pc_obj);
    }
    end();
    return left;
}

TEST(the_money_changes_hands_or_the_reply_is_gone)
{
    // Bens: 250 from a character of low Intelligence.
    CHECK_INT(gold_left(1278, 15, false, 300), 300);
    CHECK_INT(gold_left(1278, 15, true, 300), 50);
    CHECK_INT(gold_left(1278, 15, true, 249), -1);
    // Parnell pays 1,250 for his own pelt.
    CHECK_INT(gold_left(1079, 339, false, 1500), 2750);
    CHECK_INT(gold_left(1079, 339, true, 1500), 250);
    // Gar, at the price agreed. The next reply takes the money.
    CHECK_INT(gold_left(1079, 85, false, 2250), -1);
    CHECK_INT(gold_left(1079, 85, true, 2250), 2250);
    CHECK_INT(gold_left(1079, 85, true, 2249), -1);
    // Bingham: 475, or the shovel for nothing.
    CHECK_INT(gold_left(1083, 60, false, 10), 10);
    CHECK_INT(gold_left(1083, 60, true, 10), -1);
    CHECK_INT(gold_left(1083, 60, true, 500), 25);
    // Thorvald: whoever can pay 1,000 may also come back later.
    CHECK_INT(gold_left(1066, 541, false, 2000), -1);
    CHECK_INT(gold_left(1066, 541, true, 2000), 2000);
    CHECK_INT(gold_left(1066, 541, true, 10), 10);
}

// Thorvald has his money and asks for the map. Whoever left now would pay
// again, so there's no goodbye until he's marked it.
TEST(thorvald_marks_the_map_before_goodbye)
{
    const DialogRepair* row = find(1066, 28);
    CHECK(row != NULL);
    if (row == NULL || !begin(row, SHIPPED)) return;
    CHECK(!offered());
    script_global_flag_set(2526, 1);
    CHECK(offered());
    script_global_flag_set(2526, 0);
    feature_override(row->rule, false);
    CHECK(offered());
    end();
}

void test_dialog_repairs_suite(void)
{
    RUN(each_line_follows_its_rule);
    RUN(a_changed_line_is_left_alone);
    RUN(no_quest_ends_that_was_not_accepted);
    RUN(the_money_changes_hands_or_the_reply_is_gone);
    RUN(thorvald_marks_the_map_before_goodbye);
}
