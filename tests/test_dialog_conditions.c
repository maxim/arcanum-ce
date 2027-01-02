// Porting bugs #66, #67, #68 and #70: dialogue tests that read wrong.
//
// - #66 `$$ -N` ("the party holds at most N gold") compared the gold with the
//   still negative N, so it always failed (original: case 10 of 0x4150D0).
// - #67 `le N` compared the NEGATED level (original: STAT_LEVEL into the
//   shared compare at 0x4156E2).
// - #68 `dialog_parse_params` left a NUL where a range's dash was, in the
//   dialog file's cached string (original restores it at 0x417FD9).
// - #70 `script_local_counter_get` returned every higher counter with the one
//   asked for (original masks at 0x44500C), which `lc N V` reads.
// - #380 `fo` read inverted (original: 0x4156A0-0x4156C3, 0x41595D).
// - #381 a code letter with nothing after it: the original fails the condition
//   (0x415152) and returns from the actions before their attack (0x415C50).
//
// The condition cases go through `dialog_collect_pc_options`, which runs every
// option's conditions, so they test the dialogue as the engine reads it. The
// fixture idiom - a fresh path per load - is test_dialog_options.c's, for the
// reason given there: `dialog_load` hands back a cached parse for a path it has
// seen.

#include <stdio.h>
#include <string.h>

#include "game/critter.h"
#include "game/dialog.h"
#include "game/feature.h"
#include "game/gamelib.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/quest.h"
#include "game/script.h"
#include "game/stat.h"

#include "obj_harness.h"
#include "test_harness.h"

// Globalized out of dialog.c by the build (tests/CMakeLists.txt).
int dialog_collect_pc_options(DialogState* state, int* out);
int dialog_parse_params(int* values, char* str);
bool dialog_check_conditions(DialogState* a1, char* a2);
bool dialog_perform_actions(DialogState* a1, char* a2, int a3);

// `co`'s attack, counted instead of made while `attack_calls` is armed (>= 0)
// (tests/CMakeLists.txt wraps it); other suites get the real one.
static int attack_calls = -1;

void __real_ai_attack(int64_t target_obj, int64_t source_obj, int loudness, unsigned int flags);
void __wrap_ai_attack(int64_t target_obj, int64_t source_obj, int loudness, unsigned int flags);

void __wrap_ai_attack(int64_t target_obj, int64_t source_obj, int loudness, unsigned int flags)
{
    if (attack_calls < 0) {
        __real_ai_attack(target_obj, source_obj, loudness, flags);
        return;
    }
    attack_calls++;
}

#define DLG_DIR "./arcanum_test_dialog"

static int cond_seq;
static char cond_path[128];

// Offers one option, {101}, carrying `cond`, under node {100}; returns how many
// options a PC at `level` with no gold is offered (0 or 1).
static int offered(const char* cond, int level)
{
    char body[512];
    FILE* stream;
    DialogState state;
    int out[8];
    int dlg = -1;
    int count;

    snprintf(body, sizeof(body),
        "{100}{Well?}{}{}{}{0}{}\r\n"
        "{101}{An option.}{}{1}{%s}{0}{}\r\n"
        "{200}{Another node.}{}{}{}{0}{}\r\n",
        cond);

    tig_file_mkdir(DLG_DIR);
    snprintf(cond_path, sizeof(cond_path), DLG_DIR "/%05dcond.dlg", ++cond_seq);
    stream = fopen(cond_path, "wb");
    if (stream == NULL) {
        return -1;
    }
    fwrite(body, 1, strlen(body), stream);
    fclose(stream);

    if (!dialog_load(cond_path, &dlg)) {
        remove(cond_path);
        return -1;
    }

    memset(&state, 0, sizeof(state));
    state.dlg = dlg;
    state.status_num = 100;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    stat_base_set(state.pc_obj, STAT_LEVEL, level);

    count = dialog_collect_pc_options(&state, out);

    obj_harness_destroy(state.pc_obj);
    dialog_unload(dlg);
    remove(cond_path);
    return count;
}

TEST(at_most_n_gold_passes_for_a_party_short_of_money)
{
    // A harness PC carries no gold.
    CHECK_INT(offered("$$ -500", 1), 1);
    CHECK_INT(offered("$$ -0", 1), 1);
    // The positive form, at least N, is the control: it was right before.
    CHECK_INT(offered("$$ 500", 1), 0);
}

TEST(le_reads_the_level_itself)
{
    CHECK_INT(offered("le 5", 5), 1);
    CHECK_INT(offered("le 6", 5), 0);
    CHECK_INT(offered("le -5", 5), 1);
    CHECK_INT(offered("le -4", 5), 0);
}

TEST(a_range_reads_the_same_the_second_time)
{
    // The shape of a shipped rumour line, "R: $0, 1175-1183".
    char str[] = "1175-1183";
    int values[100];

    CHECK_INT(dialog_parse_params(values, str), 9);
    CHECK_STR(str, "1175-1183");
    CHECK_INT(dialog_parse_params(values, str), 9);
    CHECK_INT(values[8], 1183);
}

TEST(a_list_with_a_range_is_left_as_it_was)
{
    char str[] = "1,3-5,9";
    int values[100];

    CHECK_INT(dialog_parse_params(values, str), 5);
    CHECK_STR(str, "1,3-5,9");
}

TEST(a_local_counter_is_one_byte)
{
    int64_t obj;
    Script scr;

    CHECK(obj_harness_init());
    obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    CHECK(obj != OBJ_HANDLE_NULL);
    if (obj == OBJ_HANDLE_NULL) {
        return;
    }

    // The dice game's state: counter 2 holds a roll, counter 3 the gambling
    // difference plus 20 (01620's entries 2-3).
    memset(&scr, 0, sizeof(scr));
    scr.num = 1620;
    scr.hdr.counters = (23u << 24) | (6u << 16) | (0u << 8) | 1u;
    obj_arrayfield_script_set(obj, OBJ_F_SCRIPTS_IDX, 0, &scr);

    CHECK_INT(script_local_counter_get(obj, 0, 0), 1);
    CHECK_INT(script_local_counter_get(obj, 0, 1), 0);
    CHECK_INT(script_local_counter_get(obj, 0, 2), 6);
    CHECK_INT(script_local_counter_get(obj, 0, 3), 23);

    obj_harness_destroy(obj);
}

static DialogState direct;

static bool direct_setup(void)
{
    if (!obj_harness_init()) {
        return false;
    }
    memset(&direct, 0, sizeof(direct));
    direct.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    direct.npc_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    return direct.pc_obj != OBJ_HANDLE_NULL && direct.npc_obj != OBJ_HANDLE_NULL;
}

static void direct_teardown(void)
{
    obj_harness_destroy(direct.npc_obj);
    obj_harness_destroy(direct.pc_obj);
}

static bool cond(const char* line)
{
    char buf[128];

    snprintf(buf, sizeof(buf), "%s", line);
    return dialog_check_conditions(&direct, buf);
}

static bool act(const char* line)
{
    char buf[128];

    snprintf(buf, sizeof(buf), "%s", line);
    return dialog_perform_actions(&direct, buf, 0);
}

static int64_t rejected_payer;
static bool testing_purses;
static int emptied_purses;

bool __real_item_gold_transfer(int64_t from, int64_t to, int qty, int64_t gold);
bool __wrap_item_gold_transfer(int64_t from, int64_t to, int qty, int64_t gold)
{
    if (rejected_payer != OBJ_HANDLE_NULL && from == rejected_payer) {
        return false;
    }
    return __real_item_gold_transfer(from, to, qty, gold);
}

void __real_object_destroy(int64_t obj);
void __wrap_object_destroy(int64_t obj)
{
    // Keep empty purses on the harness objects instead of destroying a world
    // item. The balance check, debit and credit all run in item_gold_transfer.
    if (testing_purses && obj_field_int32_get(obj, OBJ_F_TYPE) == OBJ_TYPE_GOLD) {
        emptied_purses++;
        obj_field_int32_set(obj, OBJ_F_GOLD_QUANTITY, 0);
        return;
    }
    __real_object_destroy(obj);
}

static int64_t purse(int64_t owner, int amount)
{
    int64_t gold = obj_harness_create_proto(OBJ_TYPE_GOLD);
    obj_field_int32_set(gold, OBJ_F_GOLD_QUANTITY, amount);
    obj_field_handle_set(owner, OBJ_F_CRITTER_GOLD, gold);
    return gold;
}

extern bool test_reject_object_creation;

TEST(failed_transfers_neither_create_nor_consume_gold)
{
    CHECK(direct_setup());
    int64_t wallet = purse(direct.pc_obj, 30);
    CHECK(!item_gold_transfer(direct.npc_obj, direct.pc_obj, 10, OBJ_HANDLE_NULL));
    CHECK_INT(item_gold_get(direct.pc_obj), 30);

    test_reject_object_creation = true;
    CHECK(!item_gold_transfer(direct.pc_obj, direct.npc_obj, 10, OBJ_HANDLE_NULL));
    test_reject_object_creation = false;
    CHECK_INT(item_gold_get(direct.pc_obj), 30);
    CHECK_INT(item_gold_get(direct.npc_obj), 0);

    // Reject a credit that cannot fit without taking the payer's gold.
    int64_t full = purse(direct.npc_obj, INT32_MAX);
    CHECK(!item_gold_transfer(direct.pc_obj, direct.npc_obj, 1, OBJ_HANDLE_NULL));
    CHECK_INT(item_gold_get(direct.pc_obj), 30);
    CHECK_INT(item_gold_get(direct.npc_obj), INT32_MAX);
    obj_harness_destroy(full);

    obj_harness_destroy(wallet);
    direct_teardown();
}

TEST(dialogue_only_charges_the_party_for_a_complete_payment)
{
    CHECK(direct_setup());
    int64_t first = obj_harness_create_proto(OBJ_TYPE_NPC);
    int64_t last = obj_harness_create_proto(OBJ_TYPE_NPC);
    obj_arrayfield_obj_set(direct.pc_obj, OBJ_F_CRITTER_FOLLOWER_IDX, 0, first);
    obj_arrayfield_obj_set(direct.pc_obj, OBJ_F_CRITTER_FOLLOWER_IDX, 1, last);
    int64_t hero_gold = purse(direct.pc_obj, 30);
    int64_t first_gold = purse(first, 30);
    int64_t last_gold = purse(last, 40);
    int64_t vendor_gold = purse(direct.npc_obj, 0);
    testing_purses = true;

    // The recipient can also be a party member. Never destroy its stack
    // and then try to credit that same handle.
    CHECK(item_gold_transfer(first, first, 30, OBJ_HANDLE_NULL));
    CHECK_INT(emptied_purses, 0);
    CHECK(!cond("$$ 101"));
    CHECK(act("$$ -101")); // The conversation goes on, but nobody pays.
    CHECK_INT(item_gold_get(direct.npc_obj), 0);
    CHECK(cond("$$ 100"));
    rejected_payer = last;
    CHECK(act("$$ -100"));
    rejected_payer = OBJ_HANDLE_NULL;
    CHECK_INT(item_gold_get(direct.pc_obj), 30);
    CHECK_INT(item_gold_get(first), 30);
    CHECK_INT(item_gold_get(last), 40);
    CHECK_INT(item_gold_get(direct.npc_obj), 0);

    CHECK(act("$$ -100"));
    CHECK_INT(item_gold_get(direct.pc_obj), 0);
    CHECK_INT(item_gold_get(first), 0);
    CHECK_INT(item_gold_get(last), 0);
    CHECK_INT(item_gold_get(direct.npc_obj), 100);

    // All three purses are empty. Refill just the last and take only what's owed.
    obj_field_int32_set(last_gold, OBJ_F_GOLD_QUANTITY, 75);
    CHECK(act("$$ -50"));
    CHECK_INT(item_gold_get(last), 25);
    CHECK_INT(item_gold_get(direct.npc_obj), 150);

    obj_field_int32_set(hero_gold, OBJ_F_GOLD_QUANTITY, 1500000000);
    obj_field_int32_set(first_gold, OBJ_F_GOLD_QUANTITY, 1000000000);
    CHECK(cond("$$ 2000000000"));
    CHECK(!cond("$$ -2000000000"));
    CHECK(act("$$ -2147483648"));
    CHECK_INT(item_gold_get(direct.npc_obj), 150);

    testing_purses = false;
    obj_harness_destroy(vendor_gold);
    obj_harness_destroy(last_gold);
    obj_harness_destroy(first_gold);
    obj_harness_destroy(hero_gold);
    obj_harness_destroy(last);
    obj_harness_destroy(first);
    direct_teardown();
}

TEST(fo_one_passes_for_a_follower_of_the_pc)
{
    int64_t other;

    CHECK(direct_setup());
    if (direct.npc_obj == OBJ_HANDLE_NULL) {
        return;
    }
    other = obj_harness_create_proto(OBJ_TYPE_NPC);

    // No leader: `fo 0` passes, `fo 1` fails; any other value passes.
    CHECK(cond("fo 0"));
    CHECK(!cond("fo 1"));
    CHECK(cond("fo 2"));

    // Following the PC: Weldo's {294}/{301} `fo 1` is offered.
    critter_leader_set(direct.npc_obj, direct.pc_obj);
    CHECK(!cond("fo 0"));
    CHECK(cond("fo 1"));
    CHECK(cond("fo 2"));

    // Following someone else reads as not following the PC.
    critter_leader_set(direct.npc_obj, other);
    CHECK(cond("fo 0"));
    CHECK(!cond("fo 1"));

    obj_harness_destroy(other);
    direct_teardown();
}

TEST(a_lone_code_letter_fails_the_condition)
{
    CHECK(direct_setup());
    if (direct.npc_obj == OBJ_HANDLE_NULL) {
        return;
    }

    // Controls: a passing code, and trailing separators after it.
    CHECK(cond("fo 0"));
    CHECK(cond("fo 0, "));
    CHECK(cond(" 7 "));
    // One character after the last code letter: the original's 0x415156.
    CHECK(!cond("z"));
    CHECK(!cond("$"));
    CHECK(!cond("fo 0, z"));
    CHECK(!cond("fo 0 x"));

    direct_teardown();
}

TEST(a_lone_code_letter_ends_the_actions_before_the_attack)
{
    CHECK(direct_setup());
    if (direct.npc_obj == OBJ_HANDLE_NULL) {
        return;
    }
    attack_calls = 0;

    // Control: `co` at the end attacks once (0x4166FB-0x416717).
    CHECK(act("co"));
    CHECK_INT(attack_calls, 1);
    CHECK(act("co, "));
    CHECK_INT(attack_calls, 2);
    // A lone letter after it returns through 0x41671F, past the attack.
    CHECK(act("co a"));
    CHECK(act("co, $"));
    CHECK_INT(attack_calls, 2);

    attack_calls = -1;
    direct_teardown();
}

TEST(bad_numbers_do_not_change_an_unrelated_flag_or_wrap_a_limit)
{
    CHECK(direct_setup());
    Script scr = { 0 };
    scr.num = 1620;
    obj_arrayfield_script_set(direct.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &scr);
    // Extra cells stand in for memory just beyond the save's arrays.
    extern int* script_global_vars;
    extern int* script_global_flags;
    int* old_vars = script_global_vars;
    int* old_flags = script_global_flags;
    int vars[2001] = { 0 };
    int flags[101] = { 0 };
    script_global_vars = vars;
    script_global_flags = flags;
    act("gv 2000 1");
    act("gf 3200 1");
    CHECK_INT(vars[2000], 0);
    CHECK_INT(flags[100], 0);
    CHECK(!cond("gv 2000 0"));
    CHECK(!cond("gf 3200 0"));
    CHECK(!cond("pv 65536 0"));
    CHECK(!cond("pf 65536 0"));
    script_global_vars = old_vars;
    script_global_flags = old_flags;
    CHECK(cond("$$ -2147483648"));
    CHECK(!cond("$$ -2147483649"));
    CHECK(!cond("le -999999999999999999999999"));
    CHECK(!cond("lf -32 0"));
    CHECK(!cond("lc -1 0"));
    act("lf -32 1");
    act("lc -4 17");
    act("lc 1 4294967297");
    CHECK(cond("lf 0 0"));
    CHECK(cond("lc 0 0"));
    CHECK(cond("lc 1 0"));
    int values[100];
    char last[] = "2147483646-2147483647";
    CHECK_INT(dialog_parse_params(values, last), 2);
    char overflow[] = "4294967297,1-4294967299,4";
    CHECK_INT(dialog_parse_params(values, overflow), 1);
    CHECK_INT(values[0], 4);
    direct_teardown();
}

void dialog_build_exchange(DialogState* state, bool replay);
void test_cache_dialog_script(int num, ScriptFile* script);
void test_release_dialog_script(void);

// Successful negotiations lead to report 4. Reply -16 dispatches by score.
static void setup_report(ScriptCondition* lines)
{
    lines[10] = (ScriptCondition) { SCT_EQ, { SVT_GL_FLAG, SVT_NUMBER }, { 2227, 1 },
        { SAT_GOTO, { SVT_NUMBER }, { 14 } } };
    lines[14].action = (ScriptAction) { SAT_DIALOG, { SVT_NUMBER }, { 4 } };
    lines[16] = (ScriptCondition) { SCT_LE, { SVT_GL_VAR, SVT_NUMBER }, { 1028, 1 },
        { SAT_DIALOG, { SVT_NUMBER }, { 10 } }, { SAT_GOTO, { SVT_NUMBER }, { 18 } } };
    lines[18] = (ScriptCondition) { SCT_LE, { SVT_GL_VAR, SVT_NUMBER }, { 1028, 25 },
        { SAT_DIALOG, { SVT_NUMBER }, { 30 } }, { SAT_GOTO, { SVT_NUMBER }, { 20 } } };
    lines[20] = (ScriptCondition) { SCT_LE, { SVT_GL_VAR, SVT_NUMBER }, { 1028, 37 },
        { SAT_DIALOG, { SVT_NUMBER }, { 50 } }, { SAT_GOTO, { SVT_NUMBER }, { 22 } } };
    lines[22].action = (ScriptAction) { SAT_DIALOG, { SVT_NUMBER }, { 70 } };
}

// An interrupted report can have a completed quest but no local farewell
// flag. Re-enter the paid lines with a real purse and the quest as saved.
TEST(willoughsby_still_offers_training_without_a_second_reward)
{
    char old_module[TIG_MAX_PATH];
    const char* path = "./arcanum_test_willoughsby.dlg";
    FILE* stream = fopen(path, "wb");
    CHECK(stream != NULL);
    if (stream == NULL) return;
    fputs("{4}{a}{b}{}{}{}{}\r\n"
          "{5}{a}{}{5}{in 5658}{-16}{in 5658}\r\n"
          "{6}{a}{}{5}{ni 5658}{-16}{}\r\n"
          "{50}{a}{b}{}{}{}{$$7000, qu1098 4}\r\n"
          "{51}{a}{}{5}{}{80}{}\r\n"
          "{56}{a}{}{5}{}{0}{lf4 1}\r\n"
          "{70}{a}{b}{}{}{}{}\r\n"
          "{71}{a}{}{5}{}{73}{}\r\n"
          "{73}{a}{b}{}{}{}{$$11000, rp 1044, qu1098 4}\r\n"
          "{74}{a}{}{5}{}{80}{lf5 1}\r\n"
          "{80}{a}{b}{}{}{}{tr 11 3, rq 2157, rp 1018}\r\n",
        stream);
    fclose(stream);
    CHECK(direct_setup());
    bool loaded = dialog_load(path, &direct.dlg);
    remove(path);
    CHECK(loaded);
    if (!loaded) {
        direct_teardown();
        return;
    }

    snprintf(old_module, sizeof(old_module), "%s", gamelib_current_module_name_get());
    gamelib_current_mode_name_set("Arcanum");
    direct.script_num = 1565;
    Script handler = { { 0, 0 }, direct.script_num };
    obj_arrayfield_script_set(direct.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &handler);
    ScriptCondition lines[24] = { 0 };
    setup_report(lines);
    ScriptFile script = { 0 };
    script.entries = lines;
    script.num_entries = 24;
    test_cache_dialog_script(handler.num, &script);
    obj_arrayfield_int32_set(direct.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 8);
    PcQuestState quest = { 0 };
    quest.state = QUEST_STATE_COMPLETED;
    obj_arrayfield_pc_quest_set(direct.pc_obj, OBJ_F_PC_QUEST_IDX, 1098, &quest);
    int64_t wallet = purse(direct.pc_obj, 10);
    CHECK(!feature_default(FEATURE_WILLOUGHSBY_REWARD));
    feature_override(FEATURE_WILLOUGHSBY_REWARD, true);
    direct.status_num = 50;
    dialog_build_exchange(&direct, false);
    CHECK_INT(item_gold_get(direct.pc_obj), 10);
    CHECK_INT(direct.option_response_nums[0], 80);
    direct.status_num = 73;
    dialog_build_exchange(&direct, false);
    CHECK_INT(item_gold_get(direct.pc_obj), 10);
    CHECK_INT(direct.option_response_nums[0], 80);

    gamelib_current_mode_name_set("Vormantown");
    dialog_build_exchange(&direct, false);
    CHECK_INT(item_gold_get(direct.pc_obj), 11010);
    gamelib_current_mode_name_set("Arcanum");
    feature_override(FEATURE_WILLOUGHSBY_REWARD, false);
    direct.status_num = 50;
    dialog_build_exchange(&direct, false);
    CHECK_INT(item_gold_get(direct.pc_obj), 18010);

    // A replacement script completes the quest on entry, *before* paying
    // either award. The entire dialogue, including the training, is intact.
    feature_override(FEATURE_WILLOUGHSBY_REWARD, true);
    lines[0].action = (ScriptAction) { SAT_SET_PC_QUEST_STATE,
        { SFO_TRIGGERER, SVT_NUMBER, SVT_NUMBER }, { 0, 1098, QUEST_STATE_COMPLETED } };
    dialog_build_exchange(&direct, false);
    CHECK_INT(item_gold_get(direct.pc_obj), 25010);
    direct.status_num = 73;
    dialog_build_exchange(&direct, false);
    CHECK_INT(item_gold_get(direct.pc_obj), 36010);

    // A routing-only script can also use a different score table.
    lines[0].action.type = SAT_DO_NOTHING;
    lines[20].op_value[0]++;
    dialog_build_exchange(&direct, false);
    CHECK_INT(item_gold_get(direct.pc_obj), 47010);
    test_release_dialog_script();
    feature_clear_overrides();
    gamelib_current_mode_name_set(old_module);
    obj_harness_destroy(wallet);
    dialog_unload(direct.dlg);
    direct_teardown();
}

// Quest data isn't loaded here. Count completions of 1098 instead.
static bool counting_completions;
static int completions;

// Or list every change: "1098=4 " (test_dialog_repairs.c).
bool noting_quests;
char noted_quests[128];

int __real_quest_state_set(int64_t pc_obj, int num, int state, int64_t npc_obj);
int __wrap_quest_state_set(int64_t pc_obj, int num, int state, int64_t npc_obj)
{
    if (noting_quests) {
        size_t used = strlen(noted_quests);
        snprintf(noted_quests + used, sizeof(noted_quests) - used, "%d=%d ", num, state);
        return state;
    }
    if (!counting_completions) {
        return __real_quest_state_set(pc_obj, num, state, npc_obj);
    }
    completions += num == 1098 && state == QUEST_STATE_COMPLETED;
    return state;
}

typedef struct FeeLine {
    int num;
    const char* rest; // from the third field on
} FeeLine;

// Willoughsby's lines about the small fee, with their shipped codes.
static const FeeLine fee_lines[] = {
    { 30, "{b}{}{}{}{}" },
    { 31, "{}{5}{}{35}{}" },
    { 32, "{}{5}{}{39}{}" },
    { 35, "{b}{}{}{}{qu1098 4}" },
    { 36, "{}{5}{}{}{co, fl 43}" },
    { 37, "{}{5}{}{0}{$$3000, lf3 1}" },
    { 39, "{b}{}{}{}{}" },
    { 40, "{}{5}{}{}{co, fl 43}" },
    { 41, "{}{5}{}{0}{$$3000, lf3 1}" },
};

// Any other code in the exchange could mean a different arrangement.
static const FeeLine fee_changes[] = {
    { 30, "{b}{}{}{}{qu1098 3}" },
    { 31, "{}{5}{}{30}{}" },
    { 32, "{}{5}{lf1 1}{39}{}" },
    { 35, "{b}{}{}{}{}" },
    { 36, "{}{5}{}{}{}" },
    { 37, "{}{5}{}{0}{$$3000}" },
    { 39, "{b}{}{}{}{lf1 0}" },
    { 40, "{}{1}{}{}{co, fl 43}" },
    { 41, "{}{5}{}{0}{$$300, lf3 1}" },
};

static int completions_at(int line)
{
    completions = 0;
    direct.status_num = line;
    dialog_build_exchange(&direct, false);
    return completions;
}

// Loads the lines, or `changed` in place of one.
static bool load_fee(const FeeLine* changed)
{
    static int seq;
    char path[64];

    snprintf(path, sizeof(path), "./arcanum_test_fee%d.dlg", ++seq);
    FILE* stream = fopen(path, "wb");
    if (stream == NULL) return false;
    for (size_t i = 0; i < SDL_arraysize(fee_lines); i++) {
        const FeeLine* line = changed != NULL && changed->num == fee_lines[i].num ? changed : &fee_lines[i];
        fprintf(stream, "{%d}{a}%s\r\n", line->num, line->rest);
    }
    fclose(stream);
    bool loaded = dialog_load(path, &direct.dlg);
    remove(path);
    return loaded;
}

TEST(willoughsbys_small_fee_completes_the_quest_either_way)
{
    char old_module[TIG_MAX_PATH];

    CHECK(direct_setup());
    snprintf(old_module, sizeof(old_module), "%s", gamelib_current_module_name_get());
    gamelib_current_mode_name_set("Arcanum");
    direct.script_num = 1565;
    Script handler = { { 0, 0 }, direct.script_num };
    obj_arrayfield_script_set(direct.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &handler);
    ScriptCondition lines[24] = { 0 };
    setup_report(lines);
    ScriptFile script = { 0 };
    script.entries = lines;
    script.num_entries = 24;
    test_cache_dialog_script(handler.num, &script);
    obj_arrayfield_int32_set(direct.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 8);
    counting_completions = true;

    CHECK(!feature_default(FEATURE_WILLOUGHSBY_FEE));
    feature_override(FEATURE_WILLOUGHSBY_FEE, true);
    for (size_t i = 0; i < SDL_arraysize(fee_changes); i++) {
        CHECK(load_fee(&fee_changes[i]));
        CHECK_INT(completions_at(39), 0);
        dialog_unload(direct.dlg);
    }

    CHECK(load_fee(NULL));
    CHECK_INT(completions_at(39), 1);
    CHECK_INT(direct.num_options, 2);
    CHECK_INT(completions_at(35), 1);
    CHECK_INT(completions_at(30), 0);
    feature_override(FEATURE_WILLOUGHSBY_FEE, false);
    CHECK_INT(completions_at(39), 0);
    CHECK_INT(completions_at(35), 1);
    feature_override(FEATURE_WILLOUGHSBY_FEE, true);

    gamelib_current_mode_name_set("Vormantown");
    CHECK_INT(completions_at(39), 0);
    gamelib_current_mode_name_set("Arcanum");

    // Another script can borrow his dialogue, or his own can be replaced.
    handler.num = 1000;
    obj_arrayfield_script_set(direct.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &handler);
    CHECK_INT(completions_at(39), 0);
    handler.num = direct.script_num;
    obj_arrayfield_script_set(direct.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &handler);
    lines[18].op_value[1]++;
    CHECK_INT(completions_at(39), 0);
    lines[18].op_value[1]--;
    CHECK_INT(completions_at(39), 1);
    test_release_dialog_script();
    // Nor is a copy under another number his.
    direct.script_num = handler.num = 1566;
    obj_arrayfield_script_set(direct.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &handler);
    test_cache_dialog_script(handler.num, &script);
    CHECK_INT(completions_at(39), 0);

    counting_completions = false;
    test_release_dialog_script();
    feature_clear_overrides();
    gamelib_current_mode_name_set(old_module);
    dialog_unload(direct.dlg);
    direct_teardown();
}

void test_dialog_conditions_suite(void)
{
    RUN(willoughsbys_small_fee_completes_the_quest_either_way);
    RUN(willoughsby_still_offers_training_without_a_second_reward);
    RUN(bad_numbers_do_not_change_an_unrelated_flag_or_wrap_a_limit);
    RUN(at_most_n_gold_passes_for_a_party_short_of_money);
    RUN(dialogue_only_charges_the_party_for_a_complete_payment);
    RUN(failed_transfers_neither_create_nor_consume_gold);
    RUN(le_reads_the_level_itself);
    RUN(a_range_reads_the_same_the_second_time);
    RUN(a_list_with_a_range_is_left_as_it_was);
    RUN(a_local_counter_is_one_byte);
    RUN(fo_one_passes_for_a_follower_of_the_pc);
    RUN(a_lone_code_letter_fails_the_condition);
    RUN(a_lone_code_letter_ends_the_actions_before_the_attack);
}
