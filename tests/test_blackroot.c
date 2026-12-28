// Flip, from xojltoh e94a41a3: reproduce the bad attachment and the
// mayor's choices with an old save's counter, without any game assets.
#include "game/blackroot.h"
#include "game/dialog.h"
#include "game/gamelib.h"
#include "game/obj.h"
#include "game/quest.h"
#include "game/script.h"
#include "game/stat.h"

#include "obj_harness.h"
#include "test_harness.h"

extern bool test_obj_find_move_off;
extern int* script_global_vars;
int dialog_collect_pc_options(DialogState* state, int* out);

static const char* const mobiles[] = {
    "G_066f5793_5858_4b8f_8224_93749c152914",
    "G_3bc6454e_e793_4da3_9b88_c3c1332c37ce",
    "G_6c3e00c6_fc8e_47a8_9324_00075beb80f4",
    "G_a13473db_9297_494f_8061_dd2c403cd2eb",
    "G_b90c5f2c_5f80_4f61_9ea8_dece5873078c",
    "G_de92ac0d_1ba2_47df_b4e5_1319fde6439d",
};

static int64_t make_guard(int64_t proto, int index)
{
    ObjectID id;
    int64_t guard;
    CHECK(objid_id_from_str(&id, mobiles[index]));
    test_obj_find_move_off = true;
    obj_create_inst_with_oid(proto, 1, id, &guard);
    test_obj_find_move_off = false;
    Script death = { { 7, 23 }, 1018 };
    obj_arrayfield_script_set(guard, OBJ_F_SCRIPTS_IDX, index == 0 ? SAP_EXAMINE : SAP_DYING, &death);
    return guard;
}

TEST(only_the_misplaced_script_moves_and_only_once)
{
    int64_t proto = obj_harness_create_proto(OBJ_TYPE_NPC);
    obj_assign_perm_id_a(proto, 17098);
    int64_t guard = make_guard(proto, 0);
    Script script;
    obj_difs_clear(guard);
    gamelib_current_mode_name_set("Vormantown");
    blackroot_repair_guard();
    gamelib_current_mode_name_set("Arcanum");
    CHECK(!obj_is_modified(guard));

    blackroot_repair_guard();
    CHECK(obj_is_modified(guard));
    obj_arrayfield_script_get(guard, OBJ_F_SCRIPTS_IDX, SAP_EXAMINE, &script);
    CHECK_INT(script.num, 0);
    CHECK_INT(script.hdr.flags, 0);
    obj_arrayfield_script_get(guard, OBJ_F_SCRIPTS_IDX, SAP_DYING, &script);
    CHECK_INT(script.num, 1018);
    CHECK_INT(script.hdr.flags, 7);
    CHECK_INT(script.hdr.counters, 23);
    obj_difs_clear(guard);
    blackroot_repair_guard();
    CHECK(!obj_is_modified(guard));

    // A mod has already assigned its own death script.
    obj_arrayfield_script_set(guard, OBJ_F_SCRIPTS_IDX, SAP_EXAMINE, &script);
    script.num = 1234;
    obj_arrayfield_script_set(guard, OBJ_F_SCRIPTS_IDX, SAP_DYING, &script);
    obj_difs_clear(guard);
    blackroot_repair_guard();
    CHECK(!obj_is_modified(guard));
    obj_harness_destroy(guard);

    obj_assign_perm_id_a(proto, 17099);
    guard = make_guard(proto, 0);
    obj_difs_clear(guard);
    blackroot_repair_guard();
    CHECK(!obj_is_modified(guard));
    obj_harness_destroy(guard);
    obj_harness_destroy(proto);
}

static int offered(DialogState* state, int node)
{
    int out[5];
    state->status_num = node;
    int count = dialog_collect_pc_options(state, out);
    CHECK(count <= 1);
    return count == 1 ? out[0] : 0;
}

TEST(the_mayor_checks_the_guards_not_the_old_counter)
{
    const char* path = "./arcanum_test_blackroot.dlg";
    FILE* file = fopen(path, "wb");
    CHECK(file != NULL);
    if (!file) return;
    fputs("{1}{A}{}{}{}{}{}\r\n"
          "{10}{a}{}{5}{qb1000 3, gv 1003 6}{200}{}\r\n"
          "{30}{B}{}{}{}{}{}\r\n"
          "{32}{b}{}{5}{gv 1003 6}{200}{}\r\n"
          "{360}{C}{}{}{}{}{}\r\n"
          "{363}{c}{}{-4}{gv 1003 6}{380}{}\r\n"
          "{470}{D}{}{}{}{}{}\r\n"
          "{479}{d}{}{5}{lf5 0, qb1000 3, gv 1003 6}{200}{}\r\n"
          "{490}{E}{}{}{}{}{}\r\n"
          "{499}{e}{}{5}{lf5 0, qb1000 3, gv 1003 6}{200}{}\r\n"
          "{500}{F}{}{}{}{}{}\r\n"
          "{501}{f}{}{5}{gv 1003 6}{200}{}\r\n", file);
    fclose(file);
    DialogState state = { 0 };
    bool loaded = dialog_load(path, &state.dlg);
    remove(path);
    CHECK(loaded);
    if (!loaded) return;

    int vars[MAX_GLOBAL_VARS] = { 0 };
    int* old_vars = script_global_vars;
    script_global_vars = vars;
    state.script_num = 1009;
    state.pc_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    state.npc_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 10);
    Script mayor = { { 0, 0 }, 1009 };
    obj_arrayfield_script_set(state.npc_obj, OBJ_F_SCRIPTS_IDX, SAP_DIALOG, &mayor);

    script_global_var_set(1003, 6);
    CHECK_INT(offered(&state, 30), 0); // No evidence of any guards.
    int64_t proto = obj_harness_create_proto(OBJ_TYPE_NPC);
    obj_field_int32_set(proto, OBJ_F_HP_PTS, 10);
    int64_t guards[6];
    for (int i = 0; i < 6; i++) {
        guards[i] = make_guard(proto, i);
        if (i != 0) obj_field_int32_set(guards[i], OBJ_F_HP_DAMAGE, 10000);
    }
    CHECK_INT(offered(&state, 30), 0); // Examined six times but still alive.
    CHECK_INT(offered(&state, 500), 501); // Unrelated line.
    state.script_num = 1010;
    CHECK_INT(offered(&state, 30), 32);
    state.script_num = 1009;
    gamelib_current_mode_name_set("Vormantown");
    CHECK_INT(offered(&state, 30), 32);
    gamelib_current_mode_name_set("Arcanum");

    obj_field_int32_set(guards[0], OBJ_F_HP_DAMAGE, 10000);
    script_global_var_set(1003, 125);
    CHECK_INT(offered(&state, 1), 10);
    CHECK_INT(offered(&state, 30), 32);
    CHECK_INT(offered(&state, 470), 479);
    CHECK_INT(offered(&state, 490), 499);
    CHECK_INT(offered(&state, 500), 0);
    CHECK_INT(script_global_var_get(1003), 125);

    script_local_flag_set(state.npc_obj, SAP_DIALOG, 5, 1);
    CHECK_INT(offered(&state, 470), 0);
    PcQuestState quest = { 0 };
    quest.state = QUEST_STATE_COMPLETED;
    obj_arrayfield_pc_quest_set(state.pc_obj, OBJ_F_PC_QUEST_IDX, 1000, &quest);
    CHECK_INT(offered(&state, 1), 0);
    CHECK_INT(offered(&state, 360), 0);
    obj_arrayfield_int32_set(state.pc_obj, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_INTELLIGENCE, 3);
    script_global_var_set(1003, 5);
    CHECK_INT(offered(&state, 360), 363);
    obj_field_int32_set(guards[5], OBJ_F_HP_DAMAGE, 0);
    CHECK_INT(offered(&state, 360), 0);
    obj_field_int32_set(guards[5], OBJ_F_FLAGS, OF_DESTROYED);
    CHECK_INT(offered(&state, 360), 363);

    for (int i = 0; i < 6; i++) obj_harness_destroy(guards[i]);
    obj_harness_destroy(proto);
    obj_harness_destroy(state.npc_obj);
    obj_harness_destroy(state.pc_obj);
    script_global_vars = old_vars;
    dialog_unload(state.dlg);
}

TEST(modified_replies_keep_native_conditions)
{
    char rest[128];
    CHECK(!blackroot_guard_reply(1009, 32, 380, "gv 1003 6", rest, sizeof(rest)));
    CHECK(!blackroot_guard_reply(1009, 32, 200, "gv 1003 60", rest, sizeof(rest)));
    CHECK(!blackroot_guard_reply(1009, 32, 200, "xgv 1003 6", rest, sizeof(rest)));
    CHECK(!blackroot_guard_reply(1009, 32, 200, "gv 1003 6, qb1000 3", rest, sizeof(rest)));
    CHECK(!blackroot_guard_reply(1009, 10, 200, "qb1000 3, gv 1003 6", rest, 4));
}

TEST(decayed_guards_need_distinct_destruction_records_after_reload)
{
    const char* dir = "./arcanum_test_blackroot";
    const char* path = "./arcanum_test_blackroot/mobile.des";
    tig_file_mkdir(dir);
    ObjectID ids[6];
    for (int i = 0; i < 6; i++) CHECK(objid_id_from_str(&ids[i], mobiles[i]));
    FILE* file = fopen(path, "wb");
    CHECK(file != NULL);
    if (!file) return;
    fwrite(ids, sizeof(ObjectID), 5, file);
    fwrite(ids, sizeof(ObjectID), 1, file); // Older saves can repeat IDs.
    fclose(file);
    CHECK(!blackroot_guards_dead(dir));
    file = fopen(path, "ab");
    CHECK(file != NULL);
    if (file) {
        fwrite(&ids[5], sizeof(ObjectID), 1, file);
        fclose(file);
        CHECK(blackroot_guards_dead(dir));
    }
    remove(path);
    remove(dir);
}

void test_blackroot_suite(void)
{
    CHECK(obj_harness_init());
    RUN(only_the_misplaced_script_moves_and_only_once);
    RUN(the_mayor_checks_the_guards_not_the_old_counter);
    RUN(modified_replies_keep_native_conditions);
    RUN(decayed_guards_need_distinct_destruction_records_after_reload);
}
