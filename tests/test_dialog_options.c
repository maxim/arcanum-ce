// Tests for `dialog_collect_pc_options` — how the engine decides which player
// options a dialogue node offers, and the CE parent link added 2026-08-30.
//
// **Why this suite exists at all.** The parent link's whole point is a second
// collection pass, so shipping it with that pass untested would be shipping the
// interesting half on faith. `dialog_collect_pc_options` is `static`, so
// `tests/CMakeLists.txt` globalizes it with `objcopy` — the same trick the
// emudiff oracle already uses for `art.c`, and for the same reason: it needs no
// source change and no runtime behaviour change.
//
// **What the engine does, which the cases below pin.** Entries are sorted by
// line number at load (`dialog_file_load` qsorts them), so a node's options are
// the entries that follow it *numerically*, up to the next NPC line — an entry
// whose minimum-intelligence field is blank. At most five options are collected,
// and each must pass a gender test, an intelligence test and its conditions.
//
// **What CE adds.** A second pass over entries carrying an `@N` marker in their
// conditions field, naming the node they belong to. It exists because adjacency
// is a hard constraint: 48% of the 15,444 shipped nodes have no free number
// before the next node, so without it a mod cannot add a player option to half
// the game's dialogue however it is authored.

#include <stdio.h>
#include <string.h>

#include "game/ai.h"
#include "game/dialog.h"
#include "game/feature.h"
#include "game/gamelib.h"
#include "game/obj.h"
#include "game/script.h"
#include "game/stat.h"

#include "obj_harness.h"
#include "test_harness.h"

// Globalized out of dialog.c by the build; not in any header, because it is
// `static` in the shipped engine and this suite does not change that.
int dialog_collect_pc_options(DialogState* state, int* out);
bool dialog_build_pc_option(int entry_num, int slot, DialogState* state);
void dialog_build_greeting(DialogState* a1, const char* str);

#define DLG_DIR "./arcanum_test_dialog"

// A FRESH PATH PER FIXTURE, and it is not tidiness.
//
// `dialog_load` does not reload a file it already holds: `find_dialog` looks the
// path up in `dialog_files` and, on a hit, bumps the refcount and hands back the
// existing parse. `dialog_unload` only decrements that refcount - it does not
// free the entries. So a suite that wrote different content to one path would
// silently test its FIRST fixture over and over. Measured: seven of these ten
// cases failed that way before the counter was added, including one that
// contains no parent markers at all, which is what gave the game away.
static int dlg_seq;
static char dlg_path[128];

static void dlg_write(const char* body)
{
    FILE* stream;

    tig_file_mkdir(DLG_DIR);
    snprintf(dlg_path, sizeof(dlg_path), DLG_DIR "/%05dtest.dlg", ++dlg_seq);
    stream = fopen(dlg_path, "wb");
    if (stream != NULL) {
        fwrite(body, 1, strlen(body), stream);
        fclose(stream);
    }
}

static void dlg_remove(void)
{
    remove(dlg_path);
}

// Collect the options a node offers, into `out`. Returns the count.
//
// The PC object is a real critter from the object harness, because the engine
// reads STAT_GENDER and STAT_INTELLIGENCE off it and `critter_is_dumb` looks at
// its stats too - a fake would be testing the fake.
// The first collected option's text, as `dialog_substitute_names` left it.
static char first_option[1000];

static int collect(const char* body, int node, int* out)
{
    DialogState state;
    int dlg = -1;
    int count;

    dlg_write(body);
    if (!dialog_load(dlg_path, &dlg)) {
        return -1;
    }

    memset(&state, 0, sizeof(state));
    state.dlg = dlg;
    state.status_num = node;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);

    count = dialog_collect_pc_options(&state, out);
    // The collector stores entry numbers; the text is built one slot at a
    // time by `dialog_build_pc_option`, which is where `@...@` substitution
    // happens.
    first_option[0] = '\0';
    if (count > 0) {
        dialog_build_pc_option(out[0], 0, &state);
        strcpy(first_option, state.options[0]);
    }

    obj_harness_destroy(state.pc_obj);
    dialog_unload(dlg);
    dlg_remove();
    return count;
}

// A node with two adjacent options, then a second node. Intelligence 1 so every
// option qualifies on the IQ test.
#define BODY_ADJACENT                \
    "{100}{Well?}{}{}{}{0}{}\r\n"    \
    "{101}{First.}{}{1}{}{0}{}\r\n"  \
    "{102}{Second.}{}{1}{}{0}{}\r\n" \
    "{200}{Another node.}{}{}{}{0}{}\r\n"

TEST(adjacent_options_are_collected_in_order)
{
    int out[8];
    int count = collect(BODY_ADJACENT, 100, out);

    CHECK_INT(count, 2);
    if (count == 2) {
        CHECK_INT(out[0], 101);
        CHECK_INT(out[1], 102);
    }
}

// The block ends at the next NPC line - an entry with a blank intelligence
// field. Without that the walk would run to the end of the file.
TEST(the_next_npc_line_ends_the_block)
{
    int out[8];
    int count = collect(BODY_ADJACENT, 200, out);

    // Node 200 is last and has no options of its own.
    CHECK_INT(count, 0);
}

// **The parent link.** The option is numbered far away - nowhere near node 100 -
// and names its node with `@100` instead.
TEST(a_parent_linked_option_is_collected_though_it_is_not_adjacent)
{
    int out[8];
    int count = collect(
        "{100}{Well?}{}{}{}{0}{}\r\n"
        "{200}{Another node.}{}{}{}{0}{}\r\n"
        "{20000}{Added by a mod.}{}{1}{@100}{0}{}\r\n",
        100, out);

    CHECK_INT(count, 1);
    if (count == 1) {
        CHECK_INT(out[0], 20000);
    }
}

// Adjacent options keep Troika's numbers and come first; the linked one fills a
// remaining slot. A mod can add to a node, never displace what was there.
TEST(adjacent_options_come_before_parent_linked_ones)
{
    int out[8];
    int count = collect(
        "{100}{Well?}{}{}{}{0}{}\r\n"
        "{101}{First.}{}{1}{}{0}{}\r\n"
        "{102}{Second.}{}{1}{}{0}{}\r\n"
        "{200}{Another node.}{}{}{}{0}{}\r\n"
        "{20000}{Added by a mod.}{}{1}{@100}{0}{}\r\n",
        100, out);

    CHECK_INT(count, 3);
    if (count == 3) {
        CHECK_INT(out[0], 101);
        CHECK_INT(out[1], 102);
        CHECK_INT(out[2], 20000);
    }
}

// A marker naming a different node must not leak into this one.
TEST(a_parent_link_only_answers_its_own_node)
{
    int out[8];
    int count = collect(
        "{100}{Well?}{}{}{}{0}{}\r\n"
        "{200}{Another node.}{}{}{}{0}{}\r\n"
        "{20000}{For the other node.}{}{1}{@200}{0}{}\r\n",
        100, out);

    CHECK_INT(count, 0);
}

// The five-slot cap is the engine's, and the parent pass must respect it rather
// than overrun the caller's array. Six linked options, five collected.
TEST(the_five_option_cap_holds_across_both_passes)
{
    int out[8];
    int count = collect(
        "{100}{Well?}{}{}{}{0}{}\r\n"
        "{101}{Adjacent one.}{}{1}{}{0}{}\r\n"
        "{102}{Adjacent two.}{}{1}{}{0}{}\r\n"
        "{200}{Another node.}{}{}{}{0}{}\r\n"
        "{20000}{Mod one.}{}{1}{@100}{0}{}\r\n"
        "{20001}{Mod two.}{}{1}{@100}{0}{}\r\n"
        "{20002}{Mod three.}{}{1}{@100}{0}{}\r\n"
        "{20003}{Mod four.}{}{1}{@100}{0}{}\r\n",
        100, out);

    CHECK_INT(count, 5);
    if (count == 5) {
        // The two Troika wrote, then three of the mod's - never the reverse.
        CHECK_INT(out[0], 101);
        CHECK_INT(out[1], 102);
        CHECK_INT(out[4], 20002);
    }
}

// An NPC line carrying a marker is a mod's mistake, not an instruction. It is
// skipped rather than offered as an option the player could pick.
TEST(a_parent_marker_on_an_npc_line_is_ignored)
{
    int out[8];
    int count = collect(
        "{100}{Well?}{}{}{}{0}{}\r\n"
        "{200}{Another node.}{}{}{}{0}{}\r\n"
        "{20000}{An NPC line with a marker.}{}{}{@100}{0}{}\r\n",
        100, out);

    CHECK_INT(count, 0);
}

// The marker is stripped, so what reaches the condition evaluator is the
// conditions and nothing else. A marker followed by a real condition must have
// that condition still honoured - here one that cannot pass, so the option is
// filtered out rather than offered.
TEST(the_marker_is_stripped_and_the_conditions_still_apply)
{
    int out[8];
    int count = collect(
        "{100}{Well?}{}{}{}{0}{}\r\n"
        "{200}{Another node.}{}{}{}{0}{}\r\n"
        // `lf1 0` is a "logic flag 1 is 0" style test; whatever it evaluates to
        // it must be EVALUATED, which a marker left in place would prevent.
        "{20000}{Conditional.}{}{1}{@100 gd1 99}{0}{}\r\n",
        100, out);

    // The condition names an impossible global-flag value, so nothing is
    // offered. What matters is that the marker did not make the string
    // unparseable, which would have produced a collected option instead.
    CHECK_INT(count, 0);
}

// A file with no markers must behave exactly as it did before the change. This
// is the regression half: the first pass was refactored from `return` to
// `break` so a second pass could follow it.
TEST(a_file_without_markers_behaves_as_before)
{
    int out[8];
    int count = collect(
        "{100}{Well?}{}{}{}{0}{}\r\n"
        "{101}{One.}{}{1}{}{0}{}\r\n"
        "{102}{Two.}{}{1}{}{0}{}\r\n"
        "{103}{Three.}{}{1}{}{0}{}\r\n"
        "{200}{Another.}{}{}{}{0}{}\r\n"
        "{201}{Not mine.}{}{1}{}{0}{}\r\n",
        100, out);

    CHECK_INT(count, 3);
    if (count == 3) {
        CHECK_INT(out[2], 103);
    }
}

// A node that is not in the file at all yields nothing, rather than reading past
// the array. The bsearch returning NULL is the guard.
// `dialog_substitute_names` walks `@...@` pairs in an option's text. Until
// 2026-10-22 a line with an odd number of `@` dereferenced the NULL that
// `strchr` returned for the missing closing one (review finding 5).
TEST(a_lone_at_sign_in_an_option_keeps_the_text_and_does_not_crash)
{
    int out[5];

    CHECK_INT(collect("{100}{Well?}{}{}{}{0}{}\r\n"
                      "{101}{Ask @pcname about it}{}{1}{}{0}{}\r\n",
                  100, out),
        1);
    CHECK_STR(first_option, "Ask @pcname about it");
}

TEST(a_paired_unknown_token_is_still_dropped)
{
    int out[5];

    // Faithful: an unrecognised `@word@` contributes nothing.
    CHECK_INT(collect("{100}{Well?}{}{}{}{0}{}\r\n"
                      "{101}{x @foo@ y}{}{1}{}{0}{}\r\n",
                  100, out),
        1);
    CHECK_STR(first_option, "x  y");
}

TEST(an_unknown_node_offers_nothing)
{
    int out[8];
    CHECK_INT(collect(BODY_ADJACENT, 999, out), 0);
}

// Porting bug #379: "no parent" was 0, so a node numbered 0 - where the elf
// trader's and the Tarant paperboy's dialogue start - had every unmarked option
// in the file collected again by the parent pass: 1, 2, 3, 1, 2.
TEST(a_node_numbered_zero_lists_its_options_once)
{
    int out[8];
    int count = collect(
        "{0}{Greetings.}{}{}{}{0}{}\r\n"
        "{1}{One.}{}{1}{}{0}{}\r\n"
        "{2}{Two.}{}{1}{}{0}{}\r\n"
        "{3}{Three.}{}{1}{}{0}{}\r\n"
        "{10}{Another node.}{}{}{}{0}{}\r\n"
        "{11}{Not mine.}{}{1}{}{0}{}\r\n",
        0, out);

    CHECK_INT(count, 3);
    if (count == 3) {
        CHECK_INT(out[0], 1);
        CHECK_INT(out[2], 3);
    }
}

// ...and an explicit `@0` still links an option to node 0.
TEST(a_parent_marker_can_name_node_zero)
{
    int out[8];
    int count = collect(
        "{0}{Greetings.}{}{}{}{0}{}\r\n"
        "{10}{Another node.}{}{}{}{0}{}\r\n"
        "{20000}{Added by a mod.}{}{1}{@0}{0}{}\r\n",
        0, out);

    CHECK_INT(count, 1);
    if (count == 1) {
        CHECK_INT(out[0], 20000);
    }
}

// A bare `@` is no marker: the option stays unlinked, and in particular is not
// linked to node 0.
TEST(a_bare_at_sign_links_nothing_to_node_zero)
{
    int out[8];
    int count = collect(
        "{0}{Greetings.}{}{}{}{0}{}\r\n"
        "{10}{Another node.}{}{}{}{0}{}\r\n"
        "{11}{Stray.}{}{1}{@}{0}{}\r\n",
        0, out);

    CHECK_INT(count, 0);
}

int __real_ai_can_speak(int64_t npc_obj, int64_t pc_obj, bool a3);

bool armed_speak;

// Building a line asks whether the NPC can speak, which reads its spells; the
// harness has no magictech, so the armed answer is yes.
int __wrap_ai_can_speak(int64_t npc_obj, int64_t pc_obj, bool a3)
{
    return armed_speak ? AI_SPEAK_OK : __real_ai_can_speak(npc_obj, pc_obj, a3);
}

// Porting bug #391: the greeting's scan for the next number stops at the end
// of its string (0x4192B9-0x4192C4). The bytes after this one's NUL would
// float a dead NPC's line 20; the string itself says line 10.
TEST(a_greeting_override_ends_at_its_string)
{
    static const char greeting[] = "0 fl10,\0"
                                   "0 fl20";
    DialogState state;
    int dlg = -1;

    dlg_write("{10}{Ten.}{}{}{}{0}{}\r\n"
              "{20}{Twenty.}{}{}{}{0}{}\r\n");
    CHECK(dialog_load(dlg_path, &dlg));
    if (dlg == -1) {
        return;
    }

    memset(&state, 0, sizeof(state));
    state.dlg = dlg;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    state.npc_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    obj_field_int32_set(state.npc_obj, OBJ_F_HP_DAMAGE, 10000);

    armed_speak = true;
    dialog_build_greeting(&state, greeting);
    CHECK_INT(state.status, DIALOG_STATUS_FLOAT_AND_END);
    CHECK_INT(state.num, 10);

    // A bad status must stop the overrides before writing past flags[9].
    state.status = 0;
    state.num = 0;
    dialog_build_greeting(&state, "0 fl10,10 fl30,0 fl20");
    armed_speak = false;
    CHECK_INT(state.status, DIALOG_STATUS_FLOAT_AND_END);
    CHECK_INT(state.num, 10);

    obj_harness_destroy(state.npc_obj);
    obj_harness_destroy(state.pc_obj);
    dialog_unload(dlg);
    dlg_remove();
}

// Card HW1: a parsed dialogue file stays parsed. The original kept the ten
// most recent and parsed an eleventh NPC's file over the oldest unused one,
// so speaking to the first NPC again read its file from the archives again.
// Twelve files are loaded and let go; then the first one's text changes on
// disk, and loading it again still answers with the parse already held.
TEST(the_first_of_twelve_dialogue_files_is_still_parsed)
{
    DialogState state;
    char paths[12][128];
    int out[8];
    int dlg;
    int index;
    FILE* stream;

    for (index = 0; index < 12; index++) {
        dlg_write(BODY_ADJACENT);
        strcpy(paths[index], dlg_path);
        dlg = -1;
        CHECK(dialog_load(dlg_path, &dlg));
        dialog_unload(dlg);
    }

    stream = fopen(paths[0], "wb");
    if (stream != NULL) {
        fputs("{100}{Well?}{}{}{}{0}{}\r\n{101}{Changed.}{}{1}{}{0}{}\r\n", stream);
        fclose(stream);
    }

    dlg = -1;
    CHECK(dialog_load(paths[0], &dlg));
    memset(&state, 0, sizeof(state));
    state.dlg = dlg;
    state.status_num = 100;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    CHECK_INT(dialog_collect_pc_options(&state, out), 2);
    obj_harness_destroy(state.pc_obj);
    dialog_unload(dlg);
    for (index = 0; index < 12; index++) {
        remove(paths[index]);
    }
}

TEST(expanded_player_name_stays_in_its_option)
{
    DialogState state = { 0 };
    char line[1100];
    int dlg = -1;

    // The field fits on disk, but the name takes more space than @pcname@.
    snprintf(line, sizeof(line), "{101}{%0991d@pcname@}{}{1}{}{0}{}\r\n", 1);
    dlg_write(line);
    CHECK(dialog_load(dlg_path, &dlg));
    if (dlg == -1) {
        return;
    }

    state.dlg = dlg;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    obj_field_string_set(state.pc_obj, OBJ_F_PC_PLAYER_NAME, "Christopher");
    strcpy(state.options[1], "Next line");
    CHECK(dialog_build_pc_option(101, 0, &state));
    CHECK_INT(state.options[0][999], '\0');
    CHECK_STR(state.options[1], "Next line");

    obj_harness_destroy(state.pc_obj);
    dialog_unload(dlg);
    dlg_remove();
}

TEST(a_high_byte_is_not_the_end_of_dialogue)
{
    int out[8];
    CHECK_INT(collect("{100}{Well?}{}{}{}{0}{}\r\n"
                      "{101}{A\xff!}{}{1}{}{0}{}\r\n", 100, out), 1);
    CHECK_STR(first_option, "A\xff!");
}

// The Arcanum reply repairs change eligibility, not the cached dialogue.
// Try both settings on the same parse. Only the line codes are real.
static int single_reply(DialogState* state)
{
    int out[5];
    int count = dialog_collect_pc_options(state, out);
    CHECK(count <= 1);
    return count == 1 ? out[0] : 0;
}

static void check_reply(const char* body, int script, int node, int race, FeatureId feature, int on, int off)
{
    DialogState state = { 0 };
    char module[TIG_MAX_PATH];

    CHECK(obj_harness_init());
    dlg_write(body);
    bool loaded = dialog_load(dlg_path, &state.dlg);
    dlg_remove();
    CHECK(loaded);
    if (!loaded) {
        return;
    }

    state.script_num = script;
    state.status_num = node;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 5);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_RACE, race);
    feature_override(feature, true);
    CHECK_INT(single_reply(&state), on);
    snprintf(module, sizeof(module), "%s", gamelib_current_module_name_get());
    gamelib_current_mode_name_set("Vormantown");
    CHECK_INT(single_reply(&state), off);
    gamelib_current_mode_name_set(module);
    state.script_num++;
    CHECK_INT(single_reply(&state), off);
    state.script_num--;
    feature_override(feature, false);
    CHECK_INT(single_reply(&state), off);
    feature_override(feature, true);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 4);
    CHECK_INT(single_reply(&state), 0);
    feature_clear_overrides();
    obj_harness_destroy(state.pc_obj);
    dialog_unload(state.dlg);
}

#define MCPHERSON(exclusions, action)                             \
    "{17}{a}{b}{}{}{}{}\r\n"                                     \
    "{21}{a}{}{5}{" exclusions "}{28}{re -5}\r\n"                \
    "{22}{a}{}{5}{ra 1, ra 7, ra 8, ra 11}{28}{" action "}\r\n" \
    "{28}{a}{b}{}{}{}{}\r\n"

TEST(mcpherson_offers_one_of_two_replies_to_each_race)
{
    const char* hotfix = MCPHERSON("ra -1, ra -7, ra -8, ra -11", "re-10");
    CHECK(!feature_default(FEATURE_MCPHERSON_REPLY));
    for (int race = 0; race < RACE_COUNT; race++) {
        bool excluded = race == RACE_HUMAN || race == RACE_HALF_ORC || race == RACE_HALF_OGRE || race == RACE_ORC;
        check_reply(hotfix, 1510, 17, race, FEATURE_MCPHERSON_REPLY, excluded ? 22 : 21, excluded ? 0 : 21);
    }
    check_reply(MCPHERSON("ra -1", "re-10"), 1510, 17, RACE_HUMAN, FEATURE_MCPHERSON_REPLY, 0, 0);
    check_reply(MCPHERSON("ra -1, ra -7, ra -8, ra -11", "re-1"), 1510, 17, RACE_HUMAN, FEATURE_MCPHERSON_REPLY, 0, 0);
}

#define THORVALD(conditions, target)                               \
    "{152}{a}{b}{}{}{}{gf1035 1, gf2526 1, ru2027, gf2701 1}\r\n" \
    "{317}{a}{b}{}{}{}{}\r\n"                                     \
    "{320}{a}{}{5}{" conditions "}{325}{}\r\n"                    \
    "{325}{a}{b}{}{}{}{gf1035 1, gf2526 1, ru2027, gf2701 1}\r\n" \
    "{526}{a}{b}{}{}{}{}\r\n"                                     \
    "{533}{a}{}{5}{gf1040 0,gf1040 1}{" target "}{}\r\n"

TEST(thorvald_only_answers_after_marking_and_before_explaining)
{
    extern int* script_global_flags;
    int* previous = script_global_flags;
    int flags[MAX_GLOBAL_FLAGS] = { 0 };
    const char* body = THORVALD("gf1035 0,gf1040 1", "152");

    CHECK(!feature_default(FEATURE_THORVALD_QUESTION));
    script_global_flags = flags;
    for (int explained = 0; explained <= 1; explained++) {
        for (int marked = 0; marked <= 1; marked++) {
            script_global_flag_set(1035, explained);
            script_global_flag_set(1040, marked);
            check_reply(body, 1066, 526, RACE_HUMAN, FEATURE_THORVALD_QUESTION, marked && !explained ? 533 : 0, 0);
        }
    }
    script_global_flag_set(1035, 0);
    check_reply(THORVALD("gf1040 1", "152"), 1066, 526, RACE_HUMAN, FEATURE_THORVALD_QUESTION, 0, 0);
    check_reply(THORVALD("gf1035 0,gf1040 1", "325"), 1066, 526, RACE_HUMAN, FEATURE_THORVALD_QUESTION, 0, 0);
    script_global_flags = previous;
}

void test_dialog_options_suite(void)
{
    RUN(mcpherson_offers_one_of_two_replies_to_each_race);
    RUN(thorvald_only_answers_after_marking_and_before_explaining);
    RUN(a_high_byte_is_not_the_end_of_dialogue);
    RUN(expanded_player_name_stays_in_its_option);
    RUN(the_first_of_twelve_dialogue_files_is_still_parsed);
    RUN(adjacent_options_are_collected_in_order);
    RUN(the_next_npc_line_ends_the_block);
    RUN(a_parent_linked_option_is_collected_though_it_is_not_adjacent);
    RUN(adjacent_options_come_before_parent_linked_ones);
    RUN(a_parent_link_only_answers_its_own_node);
    RUN(the_five_option_cap_holds_across_both_passes);
    RUN(a_parent_marker_on_an_npc_line_is_ignored);
    RUN(the_marker_is_stripped_and_the_conditions_still_apply);
    RUN(a_file_without_markers_behaves_as_before);
    RUN(an_unknown_node_offers_nothing);
    RUN(a_node_numbered_zero_lists_its_options_once);
    RUN(a_parent_marker_can_name_node_zero);
    RUN(a_bare_at_sign_links_nothing_to_node_zero);
    RUN(a_lone_at_sign_in_an_option_keeps_the_text_and_does_not_crash);
    RUN(a_paired_unknown_token_is_still_dropped);
    RUN(a_greeting_override_ends_at_its_string);
}
