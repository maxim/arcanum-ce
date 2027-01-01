// Tests for `magictech_invocation_parent_get`.
//
// Audit E from `CORRECTNESS-AUDIT-CANDIDATES.md`. This function is the trap a
// mod hits when it creates an item object directly: the magictech invocation
// uses the *wielder* as the parent only when the object is an inventory item
// with OF_INVENTORY set, and otherwise uses the object itself. The original
// 0x450A50 decompiles as:
//
//     if (obj != OBJ_HANDLE_NULL) {
//         type = obj_field_int32_get(obj, OBJ_F_TYPE);
//         if (type != OBJ_TYPE_PC
//             && type != OBJ_TYPE_NPC
//             && type > OBJ_TYPE_PROJECTILE      // > 4
//             && type < OBJ_TYPE_PC              // < 15
//             && (obj_field_int32_get(obj, OBJ_F_FLAGS) & OF_INVENTORY) != 0) {
//             return obj_field_handle_get(obj, OBJ_F_ITEM_PARENT);
//         }
//     }
//     return obj;
//
// So the full decision table is: WEAPON..GENERIC (5..14) plus OF_INVENTORY
// and a valid parent handle. Everything else returns the input object. These
// tests pin that table with real prototype objects from the obj_harness.

#include <stdlib.h>

#include "game/anim.h"
#include "game/descriptions.h"
#include "game/feature.h"
#include "game/magictech.h"
#include "game/mt_item.h"
#include "game/obj.h"
#include "game/object_node.h"
#include "game/spell_rules.h"

#include "obj_harness.h"
#include "test_harness.h"

// `magictech_invocation_parent_get` is file-local to magictech.c and
// deliberately not exported in magictech.h. Linking the real object gives us
// the symbol; declaring it here keeps the test dependency explicit.
extern int64_t magictech_invocation_parent_get(int64_t obj);

static int64_t make_proto(int type)
{
    return obj_harness_create_proto(type);
}

static void set_inventory_item_state(int64_t item_obj, int64_t parent_obj)
{
    int flags = obj_field_int32_get(item_obj, OBJ_F_FLAGS);

    obj_field_int32_set(item_obj, OBJ_F_FLAGS, flags | OF_INVENTORY);
    obj_field_handle_set(item_obj, OBJ_F_ITEM_PARENT, parent_obj);
}

static void set_inventory_flag(int64_t obj)
{
    int flags = obj_field_int32_get(obj, OBJ_F_FLAGS);

    obj_field_int32_set(obj, OBJ_F_FLAGS, flags | OF_INVENTORY);
}

TEST(null_parent_resolves_to_null)
{
    CHECK(obj_harness_init());

    CHECK(magictech_invocation_parent_get(OBJ_HANDLE_NULL) == OBJ_HANDLE_NULL);
}

TEST(every_item_type_resolves_to_parent_when_in_inventory)
{
    // The declared range is OBJ_TYPE_WEAPON..OBJ_TYPE_GENERIC (5..14). Both
    // ends are the boundary a mod-added item is most likely to touch.
    static const int item_types[] = {
        OBJ_TYPE_WEAPON,
        OBJ_TYPE_AMMO,
        OBJ_TYPE_ARMOR,
        OBJ_TYPE_GOLD,
        OBJ_TYPE_FOOD,
        OBJ_TYPE_SCROLL,
        OBJ_TYPE_KEY,
        OBJ_TYPE_KEY_RING,
        OBJ_TYPE_WRITTEN,
        OBJ_TYPE_GENERIC,
    };
    int64_t parent_obj;
    int i;

    CHECK(obj_harness_init());

    parent_obj = make_proto(OBJ_TYPE_NPC);
    CHECK(parent_obj != OBJ_HANDLE_NULL);

    for (i = 0; i < (int)(sizeof(item_types) / sizeof(item_types[0])); i++) {
        int64_t item_obj = make_proto(item_types[i]);

        CHECK(item_obj != OBJ_HANDLE_NULL);
        set_inventory_item_state(item_obj, parent_obj);

        CHECK_INT(magictech_invocation_parent_get(item_obj), parent_obj);

        obj_harness_destroy(item_obj);
    }

    obj_harness_destroy(parent_obj);
}

TEST(item_without_inventory_flag_resolves_to_itself)
{
    // OF_INVENTORY is the other half of the condition. A freshly created item
    // does not have it, which is the "created objects directly" trap: CE must
    // return the item itself, not read an unset parent field.
    static const int item_types[] = {
        OBJ_TYPE_WEAPON,
        OBJ_TYPE_ARMOR,
        OBJ_TYPE_GENERIC,
    };
    int64_t parent_obj;
    int i;

    CHECK(obj_harness_init());

    parent_obj = make_proto(OBJ_TYPE_NPC);
    CHECK(parent_obj != OBJ_HANDLE_NULL);

    for (i = 0; i < (int)(sizeof(item_types) / sizeof(item_types[0])); i++) {
        int64_t item_obj = make_proto(item_types[i]);

        CHECK(item_obj != OBJ_HANDLE_NULL);
        // Parent field deliberately set: the flag, not the field, must gate
        // the lookup.
        obj_field_handle_set(item_obj, OBJ_F_ITEM_PARENT, parent_obj);

        CHECK(magictech_invocation_parent_get(item_obj) == item_obj);

        obj_harness_destroy(item_obj);
    }

    obj_harness_destroy(parent_obj);
}

TEST(critters_never_resolve_to_an_item_parent)
{
    // The original checks PC and NPC explicitly even though the range check
    // already excludes them. Pin both.
    static const int critter_types[] = { OBJ_TYPE_PC, OBJ_TYPE_NPC };
    int64_t other_obj;
    int i;

    CHECK(obj_harness_init());

    other_obj = make_proto(OBJ_TYPE_NPC);
    CHECK(other_obj != OBJ_HANDLE_NULL);

    for (i = 0; i < (int)(sizeof(critter_types) / sizeof(critter_types[0])); i++) {
        int64_t critter_obj = make_proto(critter_types[i]);

        CHECK(critter_obj != OBJ_HANDLE_NULL);
        set_inventory_flag(critter_obj);

        CHECK(magictech_invocation_parent_get(critter_obj) == critter_obj);

        obj_harness_destroy(critter_obj);
    }

    obj_harness_destroy(other_obj);
}

TEST(non_item_types_resolve_to_themselves)
{
    // The other side of the range: below WEAPON and above GENERIC. A mod item
    // with a bad type must not be proxied to another object.
    // MONSTER/UNIQUE_NPC are deliberately absent: `obj_create_proto` asserts
    // on those types (no per-type field table), so the object harness cannot
    // instantiate them. WALL/PORTAL/CONTAINER/SCENERY/PROJECTILE cover the
    // below-range half and TRAP covers the above-range half of the decision.
    static const int non_item_types[] = {
        OBJ_TYPE_WALL,
        OBJ_TYPE_PORTAL,
        OBJ_TYPE_CONTAINER,
        OBJ_TYPE_SCENERY,
        OBJ_TYPE_PROJECTILE,
        OBJ_TYPE_TRAP,
    };
    int64_t other_obj;
    int i;

    CHECK(obj_harness_init());

    other_obj = make_proto(OBJ_TYPE_NPC);
    CHECK(other_obj != OBJ_HANDLE_NULL);

    for (i = 0; i < (int)(sizeof(non_item_types) / sizeof(non_item_types[0])); i++) {
        int64_t obj = make_proto(non_item_types[i]);

        CHECK(obj != OBJ_HANDLE_NULL);
        set_inventory_flag(obj);

        CHECK(magictech_invocation_parent_get(obj) == obj);

        obj_harness_destroy(obj);
    }

    obj_harness_destroy(other_obj);
}

// Card HW1: the 513th spell run is refused. The original quits the game when
// every one of its 512 ids is in use (0x45576A `push 1; call exit`).
// `magictech_id_new_lock` is static, reachable only through the GNU link's
// globalized objects, so the case is built where they are (not Apple clang).
#if ARCANUM_TESTS_GNU_LINK
extern bool magictech_id_new_lock(MagicTechRunInfo** run_info_ptr);

#define TEST_MAGICTECH_RUNS 512

extern int combat_turn_based_active;
extern ObjectNode* combat_whos_turn_node;
extern int combat_action_points;
extern bool test_obj_find_move_off;
void proto_init_properties(int64_t obj, int description);

// Stock pays for both item spells at step 4 of the friendly spell goal.
// Test that step with the AP remaining after an attack, not a preview.
static int after_spell(int points)
{
    AnimRunInfo anim = { 0 };
    anim.params[0].obj = combat_whos_turn_node->obj;
    anim.cur_stack_data = &anim.goals[0];
    anim.cur_stack_data->params[AGDATA_SPELL_DATA].data = 0;
    combat_action_points = points;
    CHECK(anim_goal_nodes[AG_THROW_SPELL_FRIENDLY]->subnodes[3].func(&anim));
    return combat_action_points;
}

TEST(only_the_launchers_own_blast_is_part_of_the_shot)
{
    MagicTechInfo* saved_spells = magictech_spells;
    MagicTechRunInfo* saved_runs = magictech_run_info;
    MagicTechInfo spells[MT_SPELL_COUNT] = { 0 };
    MagicTechRunInfo run = { 0 };
    MagicTechInfo* hit = &spells[SPELL_LAUNCHER_HIT];
    MagicTechInfo* blast = &spells[SPELL_BLAST_LAUNCHER];
    MagicTechComponentInfo cast = { 0 };
    ObjectNode turn = { 0 };
    int64_t prototype = make_proto(OBJ_TYPE_WEAPON);
    int64_t launcher;

    CHECK(!feature_default(FEATURE_GRENADE_LAUNCHER_BLAST));
    obj_assign_perm_id_a(prototype, BP_GRENADE_LAUNCHER + 20);
    proto_init_properties(prototype, BP_GRENADE_LAUNCHER);
    test_obj_find_move_off = true;
    obj_create_inst(prototype, 1, &launcher);
    test_obj_find_move_off = false;
    turn.obj = make_proto(OBJ_TYPE_NPC);
    combat_whos_turn_node = &turn;
    combat_turn_based_active = true;
    magictech_run_info = &run;
    magictech_spells = spells;
    hit->target_params[MAGICTECH_ACTION_BEGIN].tgt = TGT_OBJECT | TGT_OBJ_NO_INVULNERABLE;
    hit->item_triggers = MT_ITEM_TRIG_PARENT_DMGS_OPPONENT_W_ITEM | MT_ITEM_TRIG_TARGET_ATTACKER;
    cast.type = MTC_CAST;
    cast.item_triggers = hit->item_triggers;
    cast.data.cast.spell = SPELL_BLAST_LAUNCHER;
    hit->components[MAGICTECH_ACTION_BEGIN].cnt = 1;
    hit->components[MAGICTECH_ACTION_BEGIN].entries = &cast;
    blast->flags = MAGICTECH_HAVE_DAMAGE;
    blast->target_params[MAGICTECH_ACTION_BEGIN].tgt = TGT_OBJ_RADIUS;
    blast->target_params[MAGICTECH_ACTION_BEGIN].radius = 2;
    run.spell = obj_field_int32_get(launcher, OBJ_F_ITEM_SPELL_1);
    CHECK_INT(run.spell, SPELL_LAUNCHER_HIT);
    run.source_obj.obj = launcher;
    run.source_obj.type = OBJ_TYPE_WEAPON;
    run.trigger = MT_ITEM_TRIG_PARENT_DMGS_OPPONENT_W_ITEM;
    feature_override(FEATURE_GRENADE_LAUNCHER_BLAST, false);
    CHECK_INT(after_spell(11), 7);
    feature_override(FEATURE_GRENADE_LAUNCHER_BLAST, true);
    CHECK_INT(after_spell(11), 11);
    CHECK_INT(after_spell(4), 4);

    blast->target_params[MAGICTECH_ACTION_BEGIN].radius = 0;
    CHECK_INT(after_spell(11), 7);
    blast->target_params[MAGICTECH_ACTION_BEGIN].radius = 2;
    hit->target_params[MAGICTECH_ACTION_BEGIN].tgt |= TGT_OBJ_RADIUS;
    CHECK_INT(after_spell(11), 7);
    hit->target_params[MAGICTECH_ACTION_BEGIN].tgt &= ~TGT_OBJ_RADIUS;
    cast.data.cast.spell = SPELL_BLAST_EXPLOSIVE;
    CHECK_INT(after_spell(11), 7);
    cast.data.cast.spell = SPELL_BLAST_LAUNCHER;
    run.trigger = MT_ITEM_TRIG_ITEM_USED;
    CHECK_INT(after_spell(11), 7);
    run.trigger = MT_ITEM_TRIG_PARENT_DMGS_OPPONENT_W_ITEM;
    obj_assign_perm_id_a(prototype, BP_ARCANE_BOW + 20);
    CHECK_INT(after_spell(11), 7);

    run.source_obj.obj = OBJ_HANDLE_NULL;
    run.trigger = 0;
    run.spell = SPELL_BLAST_LAUNCHER;
    CHECK_INT(after_spell(11), 7);
    run.flags = MAGICTECH_RUN_CE_LAUNCHER_BLAST;
    CHECK_INT(after_spell(11), 11);
    CHECK_INT(after_spell(4), 4);
    feature_override(FEATURE_GRENADE_LAUNCHER_BLAST, false);
    CHECK_INT(after_spell(11), 7);

    feature_clear_overrides();
    magictech_run_info = saved_runs;
    magictech_spells = saved_spells;
    combat_action_points = 0;
    combat_whos_turn_node = NULL;
    combat_turn_based_active = false;
    obj_harness_destroy(turn.obj);
    obj_harness_destroy(launcher);
    obj_harness_destroy(prototype);
}

TEST(a_full_spell_pool_refuses_the_run_instead_of_quitting)
{
    MagicTechRunInfo* saved = magictech_run_info;
    MagicTechRunInfo* pool = (MagicTechRunInfo*)calloc(TEST_MAGICTECH_RUNS, sizeof(*pool));
    MagicTechRunInfo* run_info = pool;
    int index;

    for (index = 0; index < TEST_MAGICTECH_RUNS; index++) {
        pool[index].id = index;
    }
    magictech_run_info = pool;

    CHECK(!magictech_id_new_lock(&run_info));
    CHECK(run_info == NULL);

    pool[300].id = -1;
    CHECK(magictech_id_new_lock(&run_info));
    CHECK(run_info == &(pool[300]));
    CHECK_INT(pool[300].id, 300);

    magictech_run_info = saved;
    free(pool);
}
#endif

void test_magitech_suite(void)
{
#if ARCANUM_TESTS_GNU_LINK
    RUN(a_full_spell_pool_refuses_the_run_instead_of_quitting);
    RUN(only_the_launchers_own_blast_is_part_of_the_shot);
#endif
    RUN(null_parent_resolves_to_null);
    RUN(every_item_type_resolves_to_parent_when_in_inventory);
    RUN(item_without_inventory_flag_resolves_to_itself);
    RUN(critters_never_resolve_to_an_item_parent);
    RUN(non_item_types_resolve_to_themselves);

    obj_harness_exit();
}
