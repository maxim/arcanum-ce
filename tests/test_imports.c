// Exercise the original goal programs and object fields. Only stand in for
// the missing map, graphics and inventory layout while a fixture is active.
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "game/ai.h"
#include "game/anim_private.h"
#include "game/anim.h"
#include "game/combat.h"
#include "game/critter.h"
#include "game/feature.h"
#include "game/descriptions.h"
#include "game/obj_pool.h"
#include "game/obj_id.h"
#include "ui/called_shot.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "game/item.h"
#include "game/player.h"
#include "game/proto.h"
#include "game/random.h"
#include "game/skill.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/object_node.h"
#include "game/target.h"
#include "game/location.h"
#include "game/path.h"
#include "game/script.h"
#include "game/spell.h"
#include "game/name.h"
#include "game/stat.h"
#include "game/timeevent.h"
#include "obj_harness.h"
#include "test_harness.h"

extern ObjectNode* combat_whos_turn_node;
extern int combat_turn_based_active;
extern int combat_action_points;
extern bool test_obj_find_move_off;

static int64_t actor;
static int64_t nearby;

void __real_object_list_vicinity(int64_t obj, unsigned int flags, ObjectList* list);
void __wrap_object_list_vicinity(int64_t obj, unsigned int flags, ObjectList* list)
{
    if (!actor || obj != actor) {
        __real_object_list_vicinity(obj, flags, list);
        return;
    }
    object_list_followers(nearby ? nearby : actor, list);
    if (nearby) {
        list->head = object_node_create();
        list->head->obj = nearby;
        list->head->next = NULL;
    }
}

bool __real_ai_is_fighting(int64_t obj);
bool __wrap_ai_is_fighting(int64_t obj)
{
    return (nearby && obj == nearby) || __real_ai_is_fighting(obj);
}

static int64_t living(int type)
{
    int64_t obj = obj_harness_create_proto(type);
    obj_field_int32_set(obj, OBJ_F_HP_PTS, 10);
    obj_field_int32_set(obj, OBJ_F_CRITTER_FATIGUE_PTS, 10);
    CHECK(critter_is_active(obj));
    return obj;
}

TEST(a_dead_target_and_our_own_follower_do_not_lock_combat)
{
    actor = living(OBJ_TYPE_PC);
    int64_t enemy = living(OBJ_TYPE_NPC);
    obj_field_int32_set(actor, OBJ_F_CRITTER_FLAGS, OCF_COMBAT_MODE_ACTIVE);
    int high = anim_run_info_high_water;
    AnimRunInfo* run = &anim_run_info[0];
    AnimRunInfo saved = *run;
    memset(run, 0, sizeof(*run));
    anim_run_info_high_water = 1;
    run->flags = 1;
    run->anim_obj = actor;
    run->goals[0].type = AG_ATTEMPT_ATTACK;
    run->goals[0].params[AGDATA_TARGET_OBJ].obj = enemy;
    CHECK(!combat_can_exit_combat_mode(actor));
    obj_field_int32_set(enemy, OBJ_F_HP_DAMAGE, 32000);
    CHECK(critter_is_dead(enemy));
    CHECK(combat_can_exit_combat_mode(actor));
    *run = saved;
    anim_run_info_high_water = high;

    nearby = living(OBJ_TYPE_NPC);
    obj_field_handle_set(nearby, OBJ_F_NPC_COMBAT_FOCUS, actor);
    CHECK(!combat_can_exit_combat_mode(actor));
    obj_arrayfield_obj_set(actor, OBJ_F_CRITTER_FOLLOWER_IDX, 0, nearby);
    CHECK(combat_can_exit_combat_mode(actor));
    obj_harness_destroy(nearby);
    nearby = 0;
    obj_harness_destroy(enemy);
    obj_harness_destroy(actor);
    actor = 0;
}

void __real_object_set_current_aid(int64_t obj, tig_art_id_t aid);
void __wrap_object_set_current_aid(int64_t obj, tig_art_id_t aid)
{
    extern int64_t raised_off_map; // test_campaign_fixes.c
    if (raised_off_map && raised_off_map == obj) return;
    if (!actor || actor != obj) __real_object_set_current_aid(obj, aid);
}

void __real_object_set_offset(int64_t obj, int x, int y);
void __wrap_object_set_offset(int64_t obj, int x, int y)
{
    if (!actor || actor != obj) __real_object_set_offset(obj, x, y);
}

int __real_item_find_free_inv_loc_for_insertion(int64_t item, int64_t owner);
int __wrap_item_find_free_inv_loc_for_insertion(int64_t item, int64_t owner)
{
    return actor && actor == owner ? 0 : __real_item_find_free_inv_loc_for_insertion(item, owner);
}

static int64_t dagger;
static int64_t vetoed;
static int removals;
static int scripts;

bool __real_object_script_execute(int64_t source, int64_t obj, int64_t target, int event, int arg);
bool __wrap_object_script_execute(int64_t source, int64_t obj, int64_t target, int event, int arg)
{
    if (vetoed && obj == vetoed && event == SAP_THROW) {
        scripts++;
        return false;
    }
    return __real_object_script_execute(source, obj, target, event, arg);
}

void __real_item_remove(int64_t item);
void __wrap_item_remove(int64_t item)
{
    if (vetoed && item == vetoed) removals++;
    else __real_item_remove(item);
}

void __real_object_drop(int64_t item, int64_t loc);
void __wrap_object_drop(int64_t item, int64_t loc)
{
    if (dagger && item == dagger) {
        // Do the inventory part of the drop without inserting it in a sector.
        obj_field_int32_set(item, OBJ_F_FLAGS, obj_field_int32_get(item, OBJ_F_FLAGS) & ~OF_INVENTORY);
        return;
    }
    if (!vetoed || item != vetoed) __real_object_drop(item, loc);
}

bool __real_item_transfer(int64_t item, int64_t owner);
bool __wrap_item_transfer(int64_t item, int64_t owner)
{
    return (vetoed && item == vetoed) || __real_item_transfer(item, owner);
}

TEST(a_cancelled_throw_returns_one_item_without_spending_ap)
{
    feature_override(FEATURE_UAP_FIXES, true);
    feature_override(FEATURE_EXERTION, true);
    AnimGoalNode* goal = anim_goal_nodes[AG_THROW_ITEM];
    for (int i = 0; i < 2; i++) {
        actor = living(i ? OBJ_TYPE_NPC : OBJ_TYPE_PC);
        int64_t item = obj_harness_create_proto(OBJ_TYPE_WEAPON);
        obj_field_int32_set(item, OBJ_F_FLAGS, OF_INVENTORY);
        obj_field_handle_set(item, OBJ_F_ITEM_PARENT, actor);
        obj_field_int32_set(item, OBJ_F_ITEM_INV_LOCATION, -1);
        AnimRunInfo run = { 0 };
        run.anim_obj = actor;
        run.params[0].obj = actor;
        run.cur_stack_data = run.goals;
        run.goals[0].type = AG_THROW_ITEM;
        run.goals[0].params[AGDATA_SCRATCH_OBJ].obj = item;
        ObjectNode node = { 0 };
        node.obj = actor;
        combat_whos_turn_node = &node;
        combat_turn_based_active = true;
        combat_action_points = 10;
        goal->subnodes[8].func(&run);
        CHECK_INT(combat_action_points, 10);
        // `anim_throw_item` was paid as it let go, so the end is free.
        run.goals[0].params[AGDATA_SCRATCH_OBJ].obj = OBJ_HANDLE_NULL;
        goal->subnodes[8].func(&run);
        CHECK_INT(combat_action_points, 10);
        run.goals[0].params[AGDATA_SCRATCH_OBJ].obj = item;
        run.params[1].obj = item;
        run.goals[0].params[AGDATA_TARGET_TILE].loc = 1;
        vetoed = item;
        scripts = removals = 0;
        combat_action_points = 0;
        CHECK(!goal->subnodes[6].func(&run));
        CHECK(run.goals[0].params[AGDATA_SCRATCH_OBJ].obj == item);
        CHECK_INT(scripts, 0);
        combat_action_points = 10;
        run.goals[0].params[AGDATA_SCRATCH_OBJ].obj = item;
        run.goals[0].params[AGDATA_TARGET_OBJ].obj = -1;
        CHECK(!goal->subnodes[6].func(&run));
        CHECK_INT(scripts, 0);
        run.goals[0].params[AGDATA_TARGET_OBJ].obj = OBJ_HANDLE_NULL;
        CHECK(!goal->subnodes[6].func(&run));
        CHECK(run.goals[0].params[AGDATA_SCRATCH_OBJ].obj == item);
        CHECK_INT(removals, 0);
        CHECK_INT(scripts, 1);
        CHECK_INT(combat_action_points, 10);
        vetoed = 0;
        run.goals[0].params[AGDATA_SCRATCH_OBJ].obj = item;
        combat_turn_based_active = false;
        combat_whos_turn_node = NULL;
        combat_action_points = 0;
        obj_field_int32_set(actor, OBJ_F_CRITTER_FLAGS, OCF_STUNNED);
        CHECK(!anim_goal_throw_item_at_obj(actor, item, OBJ_HANDLE_NULL, 0));
        CHECK_INT(obj_field_int32_get(actor, OBJ_F_CRITTER_INVENTORY_NUM), 1);
        CHECK(!anim_goal_throw_item(actor, item, 1));
        CHECK_INT(obj_field_int32_get(actor, OBJ_F_CRITTER_INVENTORY_NUM), 1);
        goal->subnodes[14].func(&run);
        CHECK_INT(obj_field_int32_get(actor, OBJ_F_CRITTER_INVENTORY_NUM), 1);
        goal->subnodes[14].func(&run);
        CHECK_INT(obj_field_int32_get(actor, OBJ_F_CRITTER_INVENTORY_NUM), 1);
        obj_harness_destroy(item);
        obj_harness_destroy(actor);
        actor = 0;
    }
    feature_clear_overrides();
}

// The player starts at the combat click, the AI at the attack order. Run
// the resulting goal through the real throw and attack roll. Stand in for
// the scheduler and the map, stopping at the projectile's flight goal.
extern CombatCallbacks combat_callbacks;
void proto_init_properties(int64_t obj, int description);

static AnimRunInfo throw_run;
static int64_t opponent;
static int64_t previous_pc;
static CombatCallbackFC previous_ap_display;
static MagicTechRunInfo* previous_spells;
static int64_t flight_target;
static int64_t flight_tile;
static int flights;

static int64_t test_throw_projectile;
void test_combat_throw_environment(int64_t projectile);

bool __real_anim_goal_add(AnimGoalData* goal, AnimID* id);
bool __wrap_anim_goal_add(AnimGoalData* goal, AnimID* id)
{
    if (!dagger || goal->params[AGDATA_SELF_OBJ].obj != actor) {
        return __real_anim_goal_add(goal, id);
    }
    CHECK_INT(goal->type, AG_THROW_ITEM);
    CHECK(throw_run.cur_stack_data == NULL);
    throw_run.anim_obj = actor;
    throw_run.goals[0] = *goal;
    throw_run.cur_stack_data = throw_run.goals;
    throw_run.params[0] = goal->params[AGDATA_SELF_OBJ];
    throw_run.params[1] = goal->params[AGDATA_SCRATCH_OBJ];
    return true;
}

bool __real_anim_goal_projectile(int64_t source, int64_t missile, tig_art_id_t art, int x, int y, int64_t target, int64_t loc, int64_t item);
bool __wrap_anim_goal_projectile(int64_t source, int64_t missile, tig_art_id_t art, int x, int y, int64_t target, int64_t loc, int64_t item)
{
    if (!dagger || source != actor) {
        return __real_anim_goal_projectile(source, missile, art, x, y, target, loc, item);
    }
    CHECK_INT(item, dagger);
    CHECK_INT(missile, test_throw_projectile);
    CHECK_INT(obj_field_handle_get(missile, OBJ_F_PROJECTILE_PARENT_WEAPON), dagger);
    flight_target = target;
    flight_tile = loc;
    flights++;
    return true;
}

// Full daylight, with nothing in the way.
uint8_t __real_light_level_at(int64_t loc, int x, int y);
uint8_t __wrap_light_level_at(int64_t loc, int x, int y)
{
    return dagger ? 255 : __real_light_level_at(loc, x, y);
}

int __real_ai_line_of_fire_cost(int64_t obj, int64_t loc, int64_t* block);
int __wrap_ai_line_of_fire_cost(int64_t obj, int64_t loc, int64_t* block)
{
    if (!dagger || obj != actor) {
        return __real_ai_line_of_fire_cost(obj, loc, block);
    }
    if (block != NULL) {
        *block = OBJ_HANDLE_NULL;
    }
    return 0;
}

void __real_object_flags_set(int64_t obj, unsigned int flags);
void __wrap_object_flags_set(int64_t obj, unsigned int flags)
{
    if (dagger && obj == dagger) {
        obj_field_int32_set(obj, OBJ_F_FLAGS, obj_field_int32_get(obj, OBJ_F_FLAGS) | flags);
        return;
    }
    __real_object_flags_set(obj, flags);
}

static void no_ap_display(int ap)
{
    (void)ap;
}

static void equip_dagger(int type, int ap)
{
    static ObjectNode turn;
    // Removing a weapon checks every active spell for an item source.
    previous_spells = magictech_run_info;
    magictech_run_info = calloc(512, sizeof(*magictech_run_info));
    previous_pc = player_get_local_pc_obj();
    previous_ap_display = combat_callbacks.field_C;
    combat_callbacks.field_C = no_ap_display;
    feature_override(FEATURE_THROWN_WEAPON_TARGET, true);
    feature_override(FEATURE_UAP_FIXES, true);
    actor = living(type);
    opponent = living(type == OBJ_TYPE_NPC ? OBJ_TYPE_PC : OBJ_TYPE_NPC);
    player_pc_obj_set(type == OBJ_TYPE_NPC ? opponent : actor);
    obj_field_int32_set(actor, OBJ_F_CRITTER_FLAGS, OCF_COMBAT_MODE_ACTIVE);
    stat_base_set(actor, STAT_DEXTERITY, 18);
    stat_base_set(actor, STAT_PERCEPTION, 18);
    basic_skill_points_set(actor, BASIC_SKILL_THROWING, 5);
    test_obj_find_move_off = true;
    obj_field_int64_set(actor, OBJ_F_LOCATION, LOCATION_MAKE(96, 99));
    obj_field_int64_set(opponent, OBJ_F_LOCATION, LOCATION_MAKE(100, 100));
    test_obj_find_move_off = false;

    test_throw_projectile = obj_harness_create_proto(OBJ_TYPE_PROJECTILE);
    test_combat_throw_environment(test_throw_projectile);
    dagger = obj_harness_create_proto(OBJ_TYPE_WEAPON);
    proto_init_properties(dagger, BP_THROWING_DAGGER);
    obj_field_int32_set(dagger, OBJ_F_FLAGS, OF_INVENTORY);
    obj_field_handle_set(dagger, OBJ_F_ITEM_PARENT, actor);
    obj_field_int32_set(dagger, OBJ_F_ITEM_INV_LOCATION, ITEM_INV_LOC_WEAPON);
    obj_arrayfield_obj_set(actor, OBJ_F_CRITTER_INVENTORY_LIST_IDX, 0, dagger);
    obj_field_int32_set(actor, OBJ_F_CRITTER_INVENTORY_NUM, 1);
    CHECK_INT(item_wield_get(actor, ITEM_INV_LOC_WEAPON), dagger);
    turn.obj = actor;
    combat_whos_turn_node = &turn;
    combat_turn_based_active = true;
    combat_action_points = ap;
    memset(&throw_run, 0, sizeof(throw_run));
    flights = 0;
}

static void finish_throw(void)
{
    combat_whos_turn_node = NULL;
    combat_turn_based_active = false;
    combat_action_points = 0;
    free(magictech_run_info);
    magictech_run_info = previous_spells;
    combat_callbacks.field_C = previous_ap_display;
    player_pc_obj_set(previous_pc);
    test_combat_throw_environment(OBJ_HANDLE_NULL);
    obj_harness_destroy(test_throw_projectile);
    obj_harness_destroy(dagger);
    obj_harness_destroy(opponent);
    obj_harness_destroy(actor);
    actor = opponent = dagger = test_throw_projectile = OBJ_HANDLE_NULL;
    called_shot_reset();
    feature_clear_overrides();
}

static void click_opponent(void)
{
    TargetDescriptor target = { .obj = opponent };
    intgame_perform_action_on_target(&target);
}

static void release_dagger(int64_t target, int aim, int remaining, bool hit)
{
    AnimGoalNode* goal = anim_goal_nodes[AG_THROW_ITEM];
    CHECK(throw_run.cur_stack_data != NULL);
    if (throw_run.cur_stack_data == NULL) {
        return;
    }
    int64_t owner;
    CHECK_INT(throw_run.cur_stack_data->params[AGDATA_TARGET_OBJ].obj, target);
    CHECK_INT(throw_run.params[1].obj, dagger);
    CHECK(item_parent(dagger, &owner) && owner == actor);
    CHECK_INT(item_inventory_location_get(dagger), -1);
    CHECK_INT(obj_field_int32_get(actor, OBJ_F_CRITTER_INVENTORY_NUM), 0);

    // Same roll hits with five points in Throwing, misses untrained.
    unsigned int state = random_state_get();
    random_seed(41);
    CHECK(goal->subnodes[6].func(&throw_run));
    random_seed(state);
    CHECK_INT(flights, 1);
    CHECK(!item_parent(dagger, NULL));
    CHECK_INT(flight_target, hit ? target : OBJ_HANDLE_NULL);
    CHECK_INT(flight_tile == obj_field_int64_get(opponent, OBJ_F_LOCATION), hit);
    int flags = obj_field_int32_get(test_throw_projectile, OBJ_F_PROJECTILE_FLAGS_COMBAT);
    CHECK_INT((flags & CF_HIT) != 0, hit);
    CHECK_INT((flags & CF_AIM) != 0, aim != HIT_LOC_TORSO);
    if (aim != HIT_LOC_TORSO) {
        CHECK_INT(obj_field_int32_get(test_throw_projectile, OBJ_F_PROJECTILE_HIT_LOC), aim);
    }
    CHECK_INT(throw_run.cur_stack_data->params[AGDATA_SCRATCH_OBJ].obj, OBJ_HANDLE_NULL);
    CHECK_INT(combat_action_points, remaining);
    // Neither a second charge at the end nor a duplicate in the pack.
    goal->subnodes[8].func(&throw_run);
    goal->subnodes[14].func(&throw_run);
    CHECK_INT(combat_action_points, remaining);
    CHECK_INT(obj_field_int32_get(actor, OBJ_F_CRITTER_INVENTORY_NUM), 0);
}

static void check_wielded_throw(int type, bool uap, int cost)
{
    for (int enabled = 0; enabled <= 1; enabled++) {
        for (int turns = 0; turns <= 1; turns++) {
            equip_dagger(type, 10);
            feature_override(FEATURE_THROWN_WEAPON_TARGET, enabled);
            feature_override(FEATURE_UAP_FIXES, uap);
            combat_turn_based_active = turns;
            if (type == OBJ_TYPE_NPC) {
                CHECK(anim_goal_attack(actor, opponent));
            } else {
                click_opponent();
            }
            CHECK_INT(combat_action_points, 10);
            release_dagger(enabled ? opponent : OBJ_HANDLE_NULL, HIT_LOC_TORSO, turns ? 10 - cost : 10, true);
            finish_throw();
        }
    }
}

TEST(wielded_throws_keep_the_opponent_only_when_enabled)
{
    CHECK(!feature_default(FEATURE_THROWN_WEAPON_TARGET));
    check_wielded_throw(OBJ_TYPE_PC, false, 0);
    check_wielded_throw(OBJ_TYPE_NPC, false, 2);
    check_wielded_throw(OBJ_TYPE_PC, true, 4);
    check_wielded_throw(OBJ_TYPE_NPC, true, 4);
}

static void check_attack_preview(int chance, int cost)
{
    unsigned int flags;
    CHECK_INT(intgame_combat_target_chance(actor, opponent, &flags), chance);
    intgame_target_interact(actor, opponent);
    CHECK_INT(combat_required_action_points_get(), cost);
    CHECK_INT(combat_action_points, 10);
    CHECK_INT(item_wield_get(actor, ITEM_INV_LOC_WEAPON), dagger);
}

TEST(wielded_throw_preview_matches_release)
{
    int previous_cost = combat_required_action_points_get();
    int64_t x, y;
    location_limits_get(&x, &y);
    location_limits_set(200, 200);
    for (int uap = 0; uap <= 1; uap++) {
        for (int aimed = 0; aimed <= 1; aimed++) {
            equip_dagger(OBJ_TYPE_PC, 10);
            basic_skill_points_set(actor, BASIC_SKILL_THROWING, 2);
            feature_override(FEATURE_UAP_FIXES, uap);
            feature_override(FEATURE_CALLED_SHOT_UI, true);
            feature_override(FEATURE_CALLED_SHOT_THROWS, aimed);
            called_shot_select(HIT_LOC_HEAD);

            // Melee starts at 37, Throwing at 121. The observer recorded
            // 30 for light and another 50 only on the aimed throw.
            feature_override(FEATURE_THROWN_WEAPON_TARGET, false);
            check_attack_preview(7, 5);
            feature_override(FEATURE_THROWN_WEAPON_TARGET, true);
            check_attack_preview(aimed ? 41 : 91, uap ? 4 : 0);

            // Seed 41 rolls 18 unaimed and 81 aimed (no random location).
            int cost = combat_required_action_points_get();
            click_opponent();
            release_dagger(opponent, aimed ? HIT_LOC_HEAD : HIT_LOC_TORSO, 10 - cost, !aimed);
            combat_check_action_points(actor, previous_cost);
            finish_throw();
        }
    }
    location_limits_set(x, y);
}

TEST(only_removable_default_throws_get_the_throw_preview)
{
    int previous_cost = combat_required_action_points_get();
    equip_dagger(OBJ_TYPE_PC, 10);
    obj_field_int32_set(dagger, OBJ_F_ITEM_FLAGS, OIF_NO_DROP);
    check_attack_preview(7, 5);
    obj_field_int32_set(dagger, OBJ_F_ITEM_FLAGS, 0);
    int flags = obj_field_int32_get(dagger, OBJ_F_WEAPON_FLAGS);
    obj_field_int32_set(dagger, OBJ_F_WEAPON_FLAGS, flags & ~OWF_DEFAULT_THROWS);
    check_attack_preview(7, 5);

    // The click throws a matching spare first. Give it enough weight to
    // put the target out of throwing range for that dagger alone.
    obj_field_int32_set(dagger, OBJ_F_WEAPON_FLAGS, flags);
    int64_t spare = obj_harness_create_proto(OBJ_TYPE_WEAPON);
    proto_init_properties(spare, BP_THROWING_DAGGER);
    obj_field_int32_set(spare, OBJ_F_ITEM_WEIGHT, 10000);
    obj_arrayfield_obj_set(actor, OBJ_F_CRITTER_INVENTORY_LIST_IDX, 1, spare);
    obj_field_int32_set(actor, OBJ_F_CRITTER_INVENTORY_NUM, 2);
    CHECK_INT(item_find_first_matching_prototype(actor, dagger), spare);
    unsigned int penalties;
    CHECK_INT(intgame_combat_target_chance(actor, opponent, &penalties), 0);
    CHECK((penalties & SKILL_INVOCATION_PENALTY_RANGE) != 0);
    obj_harness_destroy(spare);
    combat_check_action_points(actor, previous_cost);
    finish_throw();
}

TEST(explicit_throw_commands_do_not_need_wielded_targeting)
{
    for (int enabled = 0; enabled <= 1; enabled++) {
        equip_dagger(OBJ_TYPE_PC, 10);
        feature_override(FEATURE_THROWN_WEAPON_TARGET, enabled);
        item_remove(dagger);
        CHECK(anim_goal_throw_item(actor, dagger, obj_field_int64_get(opponent, OBJ_F_LOCATION)));
        release_dagger(OBJ_HANDLE_NULL, HIT_LOC_TORSO, 6, true);
        finish_throw();

        equip_dagger(OBJ_TYPE_PC, 10);
        feature_override(FEATURE_THROWN_WEAPON_TARGET, enabled);
        item_remove(dagger);
        CHECK(anim_goal_throw_item_at_obj(actor, dagger, opponent, HIT_LOC_HEAD));
        release_dagger(opponent, HIT_LOC_HEAD, 6, true);
        finish_throw();
    }
}

TEST(a_wielded_throw_commits_aim_independently_of_targeting)
{
    for (int enabled = 0; enabled <= 1; enabled++) {
        for (int aimed = 0; aimed <= 1; aimed++) {
            equip_dagger(OBJ_TYPE_PC, 4);
            feature_override(FEATURE_THROWN_WEAPON_TARGET, enabled);
            feature_override(FEATURE_CALLED_SHOT_UI, true);
            feature_override(FEATURE_CALLED_SHOT_THROWS, aimed);
            called_shot_select(HIT_LOC_HEAD);
            click_opponent();
            called_shot_select(HIT_LOC_LEG);
            release_dagger(enabled ? opponent : OBJ_HANDLE_NULL, aimed ? HIT_LOC_HEAD : HIT_LOC_TORSO, 0, true);
            finish_throw();
        }
    }
}

TEST(a_missed_dagger_scatters_but_still_costs_ap)
{
    int64_t x, y;
    location_limits_get(&x, &y);
    location_limits_set(200, 200);
    equip_dagger(OBJ_TYPE_PC, 10);
    basic_skill_points_set(actor, BASIC_SKILL_THROWING, 0);
    click_opponent();
    release_dagger(opponent, HIT_LOC_TORSO, 6, false);
    finish_throw();
    location_limits_set(x, y);
}

TEST(an_unaffordable_attack_leaves_the_dagger_equipped)
{
    for (int uap = 0; uap <= 1; uap++) {
        int cost = uap ? 4 : 2;
        // The legacy tile throw doesn't check affordability up front.
        equip_dagger(OBJ_TYPE_NPC, cost - 1);
        feature_override(FEATURE_UAP_FIXES, uap);
        feature_override(FEATURE_THROWN_WEAPON_TARGET, false);
        CHECK(anim_goal_attack(actor, opponent));
        CHECK_INT(item_wield_get(actor, ITEM_INV_LOC_WEAPON), OBJ_HANDLE_NULL);
        finish_throw();

        equip_dagger(OBJ_TYPE_NPC, cost - 1);
        feature_override(FEATURE_UAP_FIXES, uap);
        CHECK(!combat_can_pay_action_points(actor, cost));
        CHECK(!anim_goal_attack(actor, opponent));
        CHECK(throw_run.cur_stack_data == NULL);
        CHECK_INT(item_wield_get(actor, ITEM_INV_LOC_WEAPON), dagger);
        CHECK_INT(combat_action_points, cost - 1);
        finish_throw();

        equip_dagger(OBJ_TYPE_NPC, cost);
        feature_override(FEATURE_UAP_FIXES, uap);
        CHECK(anim_goal_attack(actor, opponent));
        release_dagger(opponent, HIT_LOC_TORSO, 0, true);
        finish_throw();
    }

    // The attack order is also used for a player, not just for AI.
    equip_dagger(OBJ_TYPE_PC, 0);
    CHECK(!anim_goal_attack(actor, opponent));
    CHECK_INT(item_wield_get(actor, ITEM_INV_LOC_WEAPON), dagger);
    finish_throw();

    // The PC can overreach. A healthy player can still start the throw.
    equip_dagger(OBJ_TYPE_PC, 3);
    click_opponent();
    CHECK(throw_run.cur_stack_data != NULL);
    finish_throw();

    equip_dagger(OBJ_TYPE_PC, 3);
    // One fatigue point left: the player's usual overreach isn't available.
    obj_field_int32_set(actor, OBJ_F_CRITTER_FATIGUE_DAMAGE, critter_fatigue_max(actor) - 1);
    click_opponent();
    CHECK(throw_run.cur_stack_data == NULL);
    CHECK_INT(item_wield_get(actor, ITEM_INV_LOC_WEAPON), dagger);
    CHECK_INT(combat_action_points, 3);
    finish_throw();
}

// Reaching SAP_THROW means combat_throw already accepted the release. Veto
// there to observe even an unpaid legacy throw without advancing the turn.
static void spend_before_release(bool reaches_script)
{
    AnimGoalNode* goal = anim_goal_nodes[AG_THROW_ITEM];
    CHECK(throw_run.cur_stack_data != NULL);
    if (throw_run.cur_stack_data == NULL) {
        return;
    }
    CHECK(combat_consume_action_points(actor, 4));
    CHECK_INT(combat_action_points, 0);
    scripts = 0;
    vetoed = dagger;
    CHECK(!goal->subnodes[6].func(&throw_run));
    vetoed = OBJ_HANDLE_NULL;
    CHECK_INT(scripts, reaches_script);
    CHECK_INT(flights, 0);
    goal->subnodes[14].func(&throw_run);
    CHECK_INT(item_inventory_find_in_location(actor, 0), dagger);
    CHECK_INT(obj_field_int32_get(actor, OBJ_F_CRITTER_INVENTORY_NUM), 1);
}

TEST(only_restored_wielded_throws_recheck_payment_at_release)
{
    for (int enabled = 0; enabled <= 1; enabled++) {
        equip_dagger(OBJ_TYPE_PC, 4);
        feature_override(FEATURE_THROWN_WEAPON_TARGET, enabled);
        click_opponent();
        spend_before_release(!enabled);
        finish_throw();

        equip_dagger(OBJ_TYPE_NPC, 4);
        feature_override(FEATURE_THROWN_WEAPON_TARGET, enabled);
        CHECK(anim_goal_attack(actor, opponent));
        spend_before_release(!enabled);
        finish_throw();
    }

    // A direct throw, even of the same weapon at the same opponent, is
    // not a wielded attack.
    equip_dagger(OBJ_TYPE_PC, 4);
    item_remove(dagger);
    CHECK(anim_goal_throw_item_at_obj(actor, dagger, opponent, HIT_LOC_TORSO));
    spend_before_release(true);
    finish_throw();

    equip_dagger(OBJ_TYPE_PC, 4);
    item_remove(dagger);
    CHECK(anim_goal_throw_item(actor, dagger, obj_field_int64_get(opponent, OBJ_F_LOCATION)));
    spend_before_release(true);
    finish_throw();
}

TEST(a_concurrent_overlay_does_not_hide_a_throw_from_the_next_click)
{
    static AnimRunInfo saved[2];
    int high_water = anim_run_info_high_water;
    int allocated = anim_num_allocated_run_indices;
    int active = animNumActiveGoals;
    memcpy(saved, anim_run_info, sizeof(saved));
    equip_dagger(OBJ_TYPE_PC, 4);
    combat_turn_based_active = false;

    // An earlier visual and a non-concurrent throw on the same actor.
    memset(anim_run_info, 0, sizeof(saved));
    anim_run_info_high_water = 2;
    anim_num_allocated_run_indices = 2;
    animNumActiveGoals = 1;
    for (int i = 0; i < 2; i++) {
        AnimRunInfo* run = &anim_run_info[i];
        run->id.slot_num = i;
        run->id.unique_id = 100 + i;
        run->flags = 1;
        run->anim_obj = actor;
        CHECK(anim_goal_data_init_no_interrupt(run->goals, actor, i ? AG_THROW_ITEM : AG_EYE_CANDY));
    }
    // The first click has taken a spare from the pack. A second click
    // would select the equipped dagger and replace that pending goal.
    int64_t spare = obj_harness_create_proto(OBJ_TYPE_WEAPON);
    proto_init_properties(spare, BP_THROWING_DAGGER);
    obj_field_int32_set(spare, OBJ_F_FLAGS, OF_INVENTORY);
    obj_field_handle_set(spare, OBJ_F_ITEM_PARENT, actor);
    obj_field_int32_set(spare, OBJ_F_ITEM_INV_LOCATION, -1);
    anim_run_info[1].goals[0].params[AGDATA_TARGET_OBJ].obj = opponent;
    anim_run_info[1].goals[0].params[AGDATA_SCRATCH_OBJ].obj = spare;

    // Count attempts without actually removing the equipped dagger.
    removals = 0;
    vetoed = dagger;
    click_opponent();
    CHECK_INT(removals, 0);
    CHECK(throw_run.cur_stack_data == NULL);
    CHECK_INT(anim_run_info[1].goals[0].params[AGDATA_SCRATCH_OBJ].obj, spare);
    feature_override(FEATURE_THROWN_WEAPON_TARGET, false);
    click_opponent();
    CHECK_INT(removals, 1);
    vetoed = OBJ_HANDLE_NULL;

    memcpy(anim_run_info, saved, sizeof(saved));
    anim_run_info_high_water = high_water;
    anim_num_allocated_run_indices = allocated;
    animNumActiveGoals = active;
    obj_harness_destroy(spare);
    finish_throw();
}

TEST(a_lost_opponent_returns_the_dagger_without_a_charge)
{
    equip_dagger(OBJ_TYPE_PC, 10);
    click_opponent();
    AnimGoalNode* goal = anim_goal_nodes[AG_THROW_ITEM];
    CHECK(throw_run.cur_stack_data != NULL);
    if (throw_run.cur_stack_data != NULL) {
        obj_field_int32_set(opponent, OBJ_F_FLAGS, OF_OFF);
        CHECK(!goal->subnodes[6].func(&throw_run));
        CHECK_INT(flights, 0);
        goal->subnodes[14].func(&throw_run);
        CHECK_INT(obj_field_int32_get(actor, OBJ_F_CRITTER_INVENTORY_NUM), 1);
        CHECK_INT(item_inventory_find_in_location(actor, 0), dagger);
        CHECK_INT(combat_action_points, 10);
    }
    finish_throw();
}

TEST(an_empty_ammo_stack_is_not_an_ingredient)
{
    int64_t pc = living(OBJ_TYPE_PC);
    int64_t proto = obj_harness_create_proto(OBJ_TYPE_AMMO);
    int64_t item;
    test_obj_find_move_off = true;
    obj_create_inst(proto, 1, &item);
    test_obj_find_move_off = false;
    obj_arrayfield_obj_set(pc, OBJ_F_CRITTER_INVENTORY_LIST_IDX, 0, item);
    obj_field_int32_set(pc, OBJ_F_CRITTER_INVENTORY_NUM, 1);
    obj_field_int32_set(item, OBJ_F_AMMO_QUANTITY, 1);
    CHECK(item_find_by_proto(pc, proto, 7) == item);
    obj_field_int32_set(item, OBJ_F_AMMO_QUANTITY, 0);
    CHECK(item_find_by_proto(pc, proto, 7) == OBJ_HANDLE_NULL);
    CHECK(item_find_by_proto(pc, proto, 0) == item);
    obj_harness_destroy(item);
    obj_harness_destroy(proto);
    obj_harness_destroy(pc);
}

TEST(dismissing_a_stale_familiar_keeps_the_last_companion)
{
    actor = living(OBJ_TYPE_PC);
    int64_t follower = living(OBJ_TYPE_NPC);
    int64_t familiar = living(OBJ_TYPE_NPC);
    obj_arrayfield_obj_set(actor, OBJ_F_CRITTER_FOLLOWER_IDX, 0, follower);
    critter_leader_set(familiar, actor);
    obj_field_int32_set(familiar, OBJ_F_NPC_FLAGS, ONF_FAMILIAR);
    CHECK(critter_disband(familiar, true));
    CHECK_INT(obj_arrayfield_length_get(actor, OBJ_F_CRITTER_FOLLOWER_IDX), 1);
    CHECK(obj_arrayfield_handle_get(actor, OBJ_F_CRITTER_FOLLOWER_IDX, 0) == follower);
    obj_harness_destroy(familiar);
    obj_harness_destroy(follower);
    obj_harness_destroy(actor);
    actor = 0;
}

TEST(a_separated_follower_is_hidden_until_its_map_returns)
{
    int64_t pc_proto = living(OBJ_TYPE_PC);
    int64_t proto = living(OBJ_TYPE_NPC);
    int64_t pc, follower;
    test_obj_find_move_off = true;
    obj_create_inst(pc_proto, 1, &pc);
    obj_create_inst(proto, 1, &follower);
    test_obj_find_move_off = false;
    ObjectID id = obj_get_id(follower);
    obj_arrayfield_obj_set(pc, OBJ_F_CRITTER_FOLLOWER_IDX, 0, follower);
    obj_save_preprocess(pc);
    obj_pool_perm_oid_set(id, OBJ_HANDLE_NULL);
    obj_load_postprocess(pc);
    ObjectList list;
    object_list_followers(pc, &list);
    CHECK(list.head == NULL);
    object_list_destroy(&list);
    obj_save_preprocess(pc);
    obj_load_postprocess(pc);
    obj_pool_perm_oid_set(id, follower);
    CHECK(obj_arrayfield_handle_get(pc, OBJ_F_CRITTER_FOLLOWER_IDX, 0) == follower);
    // Removing the previous member must also move a still-unresolved ID.
    int64_t other = living(OBJ_TYPE_NPC);
    critter_leader_set(other, pc);
    obj_arrayfield_obj_set(pc, OBJ_F_CRITTER_FOLLOWER_IDX, 0, other);
    obj_arrayfield_obj_set(pc, OBJ_F_CRITTER_FOLLOWER_IDX, 1, follower);
    obj_save_preprocess(pc);
    obj_pool_perm_oid_set(id, OBJ_HANDLE_NULL);
    obj_load_postprocess(pc);
    actor = pc;
    CHECK(critter_disband(other, true));
    actor = 0;
    obj_pool_perm_oid_set(id, follower);
    CHECK_INT(obj_arrayfield_length_get(pc, OBJ_F_CRITTER_FOLLOWER_IDX), 1);
    CHECK(obj_arrayfield_handle_get(pc, OBJ_F_CRITTER_FOLLOWER_IDX, 0) == follower);
    obj_harness_destroy(other);
    obj_harness_destroy(follower);
    obj_harness_destroy(proto);
    obj_harness_destroy(pc);
    obj_harness_destroy(pc_proto);
}

static int64_t trap;
static int64_t tile;
bool anim_check_next_step(AnimRunInfo* run, int64_t obj, int64_t loc);

static int64_t standing;

// What lies or stands on `tile`, and nothing anywhere else.
bool test_trap_tile(int64_t loc, ObjectList* list)
{
    if (!trap && !standing) return false;
    object_list_followers(actor, list);
    if (loc == tile) {
        list->head = object_node_create();
        list->head->obj = trap ? trap : standing;
        list->head->next = NULL;
    }
    return true;
}

// Observe the map query without loading a sector. The projectile still
// occupies the tile it is leaving; the animation supplies the next one.
static int64_t arrow;
static int cover_checks;

int __real_object_calc_traversal_cost(int64_t obj, int64_t loc, int rot, unsigned int flags,
    int64_t* block, int* type, bool* window);
int __wrap_object_calc_traversal_cost(int64_t obj, int64_t loc, int rot, unsigned int flags,
    int64_t* block, int* type, bool* window)
{
    if (!arrow || obj != arrow) {
        return __real_object_calc_traversal_cost(obj, loc, rot, flags, block, type, window);
    }
    cover_checks++;
    CHECK_INT(loc, obj_field_int64_get(arrow, OBJ_F_LOCATION));
    CHECK_INT(rot, location_rot(tile, location_make(106, 100)));
    CHECK_INT(flags, OBJ_TRAVERSAL_PORTAL_BLOCKS | OBJ_TRAVERSAL_IGNORE_CRITTERS | OBJ_TRAVERSAL_PROJECTILE);
    *block = OBJ_HANDLE_NULL;
    return 0;
}

TEST(a_missed_arrow_checks_cover_from_its_current_tile)
{
    unsigned int saved_seed = random_state_get();
    int64_t target = living(OBJ_TYPE_NPC);
    int64_t bow = obj_harness_create_proto(OBJ_TYPE_WEAPON);
    int64_t aim = location_make(104, 100);
    actor = living(OBJ_TYPE_PC);
    standing = living(OBJ_TYPE_NPC);
    tile = location_make(105, 100);
    arrow = obj_harness_create_proto(OBJ_TYPE_PROJECTILE);
    proto_init_properties(bow, BP_BOW);
    obj_field_handle_set(arrow, OBJ_F_PROJECTILE_PARENT_WEAPON, bow);
    obj_field_int32_set(arrow, OBJ_F_PROJECTILE_FLAGS_COMBAT, CF_RANGED);

    // A living bystander one tile beyond the target gets the usual
    // one-in-three roll. Seed 1 rolls 2, so the arrow continues.
    random_seed(1);
    CHECK_INT(random_between(1, 3), 2);
    unsigned int after_roll = random_state_get();
    random_seed(1);
    cover_checks = 0;
    test_obj_find_move_off = true;
    obj_field_int64_set(arrow, OBJ_F_LOCATION, aim);
    combat_projectile_arrive(actor, target, aim, arrow, 4, tile, OBJ_HANDLE_NULL);
    CHECK_INT(cover_checks, 0);
    obj_field_int64_set(arrow, OBJ_F_LOCATION, tile);
    combat_projectile_arrive(actor, target, aim, arrow, 5, location_make(106, 100), OBJ_HANDLE_NULL);
    CHECK_INT(cover_checks, 1);
    CHECK_INT(random_state_get(), after_roll);
    test_obj_find_move_off = false;

    obj_harness_destroy(arrow);
    arrow = OBJ_HANDLE_NULL;
    obj_harness_destroy(bow);
    obj_harness_destroy(target);
    obj_harness_destroy(standing);
    obj_harness_destroy(actor);
    actor = standing = OBJ_HANDLE_NULL;
    random_seed(saved_seed);
}

TEST(the_party_stops_before_a_known_trap_even_on_a_fallback_path)
{
    int64_t x, y;
    location_limits_get(&x, &y);
    location_limits_set(100, 100);
    actor = living(OBJ_TYPE_PC);
    int64_t follower = living(OBJ_TYPE_NPC);
    critter_leader_set(follower, actor);
    trap = obj_harness_create_proto(OBJ_TYPE_TRAP);
    int8_t steps[64];
    int64_t start = location_make(50, 50);
    CHECK(location_in_dir(start, 3, &tile));
    PathCreateInfo path = { actor, start, tile, 64, steps, PATH_FLAG_0x0040 | PATH_FLAG_0x0020, 0 };
    CHECK_INT(path_make(&path), 1); // the trap is still hidden
    obj_field_int32_set(trap, OBJ_F_FLAGS, OF_TRAP_SPOTTED);
    AnimRunInfo run = { 0 };
    run.path.max = 2;
    run.path.rotations[0] = 3;
    feature_override(FEATURE_TRAP_SPOTTING, false);
    for (int i = 0; i < 2; i++) {
        path.obj = i ? follower : actor;
        CHECK(anim_check_next_step(&run, path.obj, start));
        path.flags = PATH_FLAG_0x0040 | PATH_FLAG_0x0020;
        CHECK_INT(path_make(&path), 0);
        path.flags = PATH_FLAG_0x0040;
        CHECK_INT(path_make(&path), 0); // A* cannot buy its way through
        int64_t beyond;
        CHECK(location_in_dir(tile, 3, &beyond));
        path.to = beyond;
        CHECK(path_make(&path) > 0);
        CHECK(steps[0] != 3);
        path.to = tile;
    }
    feature_clear_overrides();
    obj_harness_destroy(trap);
    trap = 0;
    obj_harness_destroy(follower);
    obj_harness_destroy(actor);
    actor = 0;
    location_limits_set(x, y);
}

bool anim_next_step_blocked(AnimRunInfo* run);
bool anim_set_path_flags(PathCreateInfo* path, bool a2);
bool anim_tile_is_taken(int64_t obj, int64_t loc);

// Two enemies who walk up in the same turn used to end it on one tile.
TEST(nobody_ends_a_turn_where_somebody_else_stands)
{
    int64_t x, y;
    location_limits_get(&x, &y);
    location_limits_set(100, 100);
    actor = living(OBJ_TYPE_NPC);
    standing = living(OBJ_TYPE_NPC);
    int turns = combat_turn_based_active;
    int64_t start = location_make(50, 50);
    int64_t goal, corner, beyond;
    CHECK(location_in_dir(start, 4, &goal));
    CHECK(location_in_dir(start, 5, &corner));
    CHECK(location_in_dir(corner, 4, &beyond));

    tile = goal;
    combat_turn_based_active = true;
    CHECK(!combat_critter_is_combat_mode_active(actor)); // as when an enemy walks up
    CHECK(anim_tile_is_taken(actor, goal));
    CHECK(!anim_tile_is_taken(actor, corner));
    CHECK(!anim_tile_is_taken(standing, goal)); // nobody is in their own way
    // Their way has to lead around the others too, or they'd try the same step forever.
    PathCreateInfo way = { .obj = actor };
    CHECK(!combat_turn_based_critter_can_fastforward(actor));
    CHECK(anim_set_path_flags(&way, true));
    CHECK_INT(way.flags & PATH_FLAG_0x0010, 0);
    combat_turn_based_active = false;
    CHECK(anim_set_path_flags(&way, true));
    CHECK_INT(way.flags & PATH_FLAG_0x0010, PATH_FLAG_0x0010);
    CHECK(!anim_tile_is_taken(actor, goal)); // in real time they pass through each other
    combat_turn_based_active = true;

    // The last step, straight ahead. Whoever stands behind the corner that it crosses
    // isn't in the way, and stopping there would leave two of them on the corner.
    AnimRunInfo run = { 0 };
    run.params[0].obj = actor;
    run.cur_stack_data = &run.goals[0];
    run.path.max = 1;
    run.path.rotations[0] = 4;
    run.extra_target_tile = goal;
    test_obj_find_move_off = true;
    tile = beyond;
    obj_field_int64_set(actor, OBJ_F_LOCATION, corner);
    CHECK(!anim_next_step_blocked(&run));
    tile = goal;
    obj_field_int64_set(actor, OBJ_F_LOCATION, start);
    CHECK(anim_next_step_blocked(&run));
    test_obj_find_move_off = false;

    obj_field_int32_set(standing, OBJ_F_HP_DAMAGE, 32000);
    CHECK(critter_is_dead(standing));
    CHECK(!anim_tile_is_taken(actor, goal));

    combat_turn_based_active = turns;
    obj_harness_destroy(standing);
    standing = 0;
    obj_harness_destroy(actor);
    actor = 0;
    location_limits_set(x, y);
}

extern bool magictech_initialized;

TEST(mastery_quotes_the_fatigue_that_the_spell_charges)
{
    int64_t pc = living(OBJ_TYPE_PC);
    MagicTechInfo* saved = magictech_spells;
    bool initialized = magictech_initialized;
    MagicTechInfo table[2] = { 0 };
    magictech_spells = table;
    magictech_initialized = true;
    obj_arrayfield_uint32_set(pc, OBJ_F_CRITTER_SPELL_TECH_IDX, SPELL_MASTERY_IDX, 0);
    for (int dwarf = 0; dwarf <= 1; dwarf++) {
        stat_base_set(pc, STAT_RACE, dwarf ? RACE_DWARF : RACE_HUMAN);
        for (int cost = 1; cost <= 10; cost++) {
            table[1].cost = cost;
            int expected = ((cost + 1) / 2) * (dwarf ? 2 : 1);
            CHECK_INT(magictech_spell_fatigue_cost(pc, 1), expected);
            CHECK_INT(spell_cast_cost(1, pc), expected);
        }
    }
    magictech_initialized = initialized;
    magictech_spells = saved;
    obj_harness_destroy(pc);
}

static bool armor_fixture;
// test_spell_effect_owner.c: effects without the game's pictures.
bool test_all_art_exists;
int __real_tig_art_exists(tig_art_id_t art);
int __wrap_tig_art_exists(tig_art_id_t art)
{
    if (test_all_art_exists) return TIG_OK;
    if (!armor_fixture) return __real_tig_art_exists(art);
    return tig_art_critter_id_armor_get(art) == TIG_ART_ARMOR_TYPE_PLATE_CLASSIC ? TIG_OK : TIG_ERR_INVALID_PARAM;
}

TEST(uap_uses_classic_plate_and_keeps_walking_shields)
{
    tig_art_id_t monster, unique, plate;
    int64_t npc = living(OBJ_TYPE_NPC);
    int64_t item = obj_harness_create_proto(OBJ_TYPE_ARMOR);
    CHECK_INT(tig_art_monster_id_create(1, 0, 1, 0, 0, TIG_ART_ANIM_WALK, 0, 0, &monster), TIG_OK);
    CHECK_INT(tig_art_unique_npc_id_create(1, 1, 0, 0, TIG_ART_ANIM_WALK, 0, 0, &unique), TIG_OK);
    CHECK_INT(tig_art_item_id_create(1, 0, 0, 0, TIG_ART_ARMOR_TYPE_PLATE, TIG_ART_ITEM_TYPE_ARMOR,
        TIG_ART_ARMOR_COVERAGE_TORSO, 0, &plate), TIG_OK);
    obj_field_int32_set(npc, OBJ_F_CURRENT_AID, monster);
    obj_field_int32_set(item, OBJ_F_ITEM_USE_AID_FRAGMENT, plate);
    obj_field_int32_set(item, OBJ_F_ITEM_INV_AID, plate);
    obj_field_int32_set(item, OBJ_F_ARMOR_FLAGS, OARF_SIZE_MEDIUM | OARF_SIZE_SMALL | OARF_SIZE_LARGE);
    armor_fixture = true;
    for (int enabled = 0; enabled <= 1; enabled++) {
        feature_override(FEATURE_UAP_FIXES, enabled);
        tig_art_uap_fixes_set(enabled);
        CHECK_INT(item_check_wield(item, ITEM_INV_LOC_ARMOR, npc) == ITEM_CANNOT_OK, enabled);
        CHECK_INT(tig_art_critter_id_shield_get(name_normalize_aid(monster)), enabled);
        CHECK_INT(tig_art_critter_id_shield_get(name_normalize_aid(unique)), enabled);
    }
    feature_clear_overrides();
    tig_art_uap_fixes_set(feature_enabled(FEATURE_UAP_FIXES));
    armor_fixture = false;
    obj_harness_destroy(item);
    obj_harness_destroy(npc);
}

static int talks;
void __real_ui_talk_to(int64_t pc, int64_t npc);
void __wrap_ui_talk_to(int64_t pc, int64_t npc)
{
    if (actor && actor == pc) talks++;
    else __real_ui_talk_to(pc, npc);
}

TEST(a_queued_conversation_stops_when_the_speaker_is_attacked)
{
    AnimRunInfo talk = { 0 };
    actor = living(OBJ_TYPE_PC);
    int64_t npc = living(OBJ_TYPE_NPC);
    talk.params[0].obj = actor;
    talk.params[1].obj = npc;
    talks = 0;
    AnimGoalNode* goal = anim_goal_nodes[AG_TALK];
    goal->subnodes[4].func(&talk);
    CHECK_INT(talks, 1);
    obj_field_int32_set(npc, OBJ_F_NPC_FLAGS, ONF_FIGHTING);
    obj_field_handle_set(npc, OBJ_F_NPC_COMBAT_FOCUS, actor);
    goal->subnodes[4].func(&talk);
    CHECK_INT(talks, 1);
    obj_field_int32_set(npc, OBJ_F_CRITTER_FLAGS, OCF_SURRENDERED);
    goal->subnodes[4].func(&talk);
    CHECK_INT(talks, 2);
    obj_harness_destroy(npc);
    obj_harness_destroy(actor);
    actor = 0;
}

static int64_t coin_proto_obj;

int64_t __real_proto_get_first_by_type(ObjectType type);
int64_t __wrap_proto_get_first_by_type(ObjectType type)
{
    return coin_proto_obj != OBJ_HANDLE_NULL ? coin_proto_obj : __real_proto_get_first_by_type(type);
}

// The original asked for the same gold again until it was gone.
TEST(a_shop_opens_though_its_gold_can_not_move)
{
    ObjectID gold_id = objid_create_a(BP_GOLD + 20);
    int64_t proto_obj;
    int64_t store_obj;
    int64_t coins_obj;
    extern bool test_obj_find_move_off;

    int64_t merchant_obj = living(OBJ_TYPE_NPC);
    int64_t hero_obj = living(OBJ_TYPE_PC);
    extern bool test_reject_object_creation;
    obj_field_handle_set(merchant_obj, OBJ_F_CRITTER_GOLD, OBJ_HANDLE_NULL);
    store_obj = obj_harness_create_proto(OBJ_TYPE_CONTAINER);
    proto_obj = obj_harness_create_proto(OBJ_TYPE_GOLD);
    obj_pool_perm_oid_set(gold_id, proto_obj);
    coin_proto_obj = proto_obj;
    test_obj_find_move_off = true;
    obj_create_inst(proto_obj, 1, &coins_obj);
    test_obj_find_move_off = false;
    obj_field_int32_set(coins_obj, OBJ_F_GOLD_QUANTITY, 37);
    obj_arrayfield_obj_set(store_obj, OBJ_F_CONTAINER_INVENTORY_LIST_IDX, 0, coins_obj);
    obj_field_int32_set(store_obj, OBJ_F_CONTAINER_INVENTORY_NUM, 1);
    obj_field_handle_set(merchant_obj, OBJ_F_NPC_SUBSTITUTE_INVENTORY, store_obj);

    test_reject_object_creation = true;
    CHECK(critter_substitute_inventory_get(merchant_obj) == store_obj);
    inven_ui_prepare_target(hero_obj, merchant_obj, INVEN_UI_MODE_BARTER);
    test_reject_object_creation = false;
    CHECK_INT(item_gold_get(coins_obj), 37);

    coin_proto_obj = OBJ_HANDLE_NULL;
    obj_pool_perm_oid_remove(gold_id);
    obj_harness_destroy(hero_obj);
    obj_harness_destroy(merchant_obj);
}

extern int64_t inven_ui_target_inventory_obj;
extern int64_t inven_ui_pending_item_obj;
extern int64_t inven_ui_pending_source_obj;
extern int64_t inven_ui_pending_target_obj;
extern int inven_ui_pending_inventory_location;
extern int inven_ui_pending_cost;
extern int inven_ui_pending_flags;

TEST(a_drop_that_fails_costs_nothing)
{
    extern bool test_reject_object_creation;
    int64_t pc = living(OBJ_TYPE_PC);
    int64_t gold = obj_harness_create_proto(OBJ_TYPE_GOLD);
    obj_field_int32_set(gold, OBJ_F_GOLD_QUANTITY, 40);
    obj_field_handle_set(pc, OBJ_F_CRITTER_GOLD, gold);
    obj_field_handle_set(gold, OBJ_F_ITEM_PARENT, pc);
    obj_field_int32_set(gold, OBJ_F_FLAGS, OF_INVENTORY);

    extern int64_t inven_ui_pc_obj;
    inven_ui_pc_obj = pc;
    inven_ui_pending_item_obj = gold;
    inven_ui_pending_source_obj = pc;
    inven_ui_pending_target_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_flags = 0x2; // Drop.
    inven_ui_pending_cost = 0;
    test_reject_object_creation = true;
    inven_ui_send_transfer_packet(15);
    test_reject_object_creation = false;
    CHECK_INT(item_gold_get(pc), 40);

    inven_ui_pc_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_item_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_source_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_flags = 0;
    obj_harness_destroy(gold);
    obj_harness_destroy(pc);
}

static DateTime due;
static int restocks;

static bool count_restock(TimeEvent* event)
{
    restocks++;
    if (event->params[0].object_value == actor) {
        CHECK(event->datetime.value == due.value);
    }
    return false;
}

TEST(revisiting_a_shop_keeps_its_restock_deadline)
{
    actor = obj_harness_create_proto(OBJ_TYPE_CONTAINER);
    int64_t other = obj_harness_create_proto(OBJ_TYPE_CONTAINER);
    obj_field_int32_set(actor, OBJ_F_CONTAINER_INVENTORY_SOURCE, 1);
    obj_field_int32_set(other, OBJ_F_CONTAINER_INVENTORY_SOURCE, 1);
    // The first shop is almost due. The second uses the same stock list.
    TimeEvent event = { .type = TIMEEVENT_TYPE_NPC_RESPAWN };
    event.params[0].object_value = actor;
    DateTime delay = { .milliseconds = 1000 };
    CHECK(timeevent_add_delay_at(&event, &delay, &due));
    item_inventory_respawn_schedule(actor);
    item_inventory_respawn_schedule(other);
    restocks = 0;
    timeevent_any(TIMEEVENT_TYPE_NPC_RESPAWN, count_restock);
    CHECK_INT(restocks, 2);
    timeevent_clear_all_typed(TIMEEVENT_TYPE_NPC_RESPAWN);
    obj_harness_destroy(other);
    obj_harness_destroy(actor);
    actor = 0;
}

void test_imports_suite(void)
{
    RUN(a_drop_that_fails_costs_nothing);
    RUN(a_shop_opens_though_its_gold_can_not_move);
    RUN(revisiting_a_shop_keeps_its_restock_deadline);
    RUN(a_queued_conversation_stops_when_the_speaker_is_attacked);
    RUN(uap_uses_classic_plate_and_keeps_walking_shields);
    RUN(mastery_quotes_the_fatigue_that_the_spell_charges);
    RUN(the_party_stops_before_a_known_trap_even_on_a_fallback_path);
    RUN(nobody_ends_a_turn_where_somebody_else_stands);
    RUN(a_separated_follower_is_hidden_until_its_map_returns);
    RUN(dismissing_a_stale_familiar_keeps_the_last_companion);
    RUN(an_empty_ammo_stack_is_not_an_ingredient);
    RUN(a_cancelled_throw_returns_one_item_without_spending_ap);
    RUN(wielded_throws_keep_the_opponent_only_when_enabled);
    RUN(wielded_throw_preview_matches_release);
    RUN(only_removable_default_throws_get_the_throw_preview);
    RUN(explicit_throw_commands_do_not_need_wielded_targeting);
    RUN(a_wielded_throw_commits_aim_independently_of_targeting);
    RUN(a_missed_dagger_scatters_but_still_costs_ap);
    RUN(a_missed_arrow_checks_cover_from_its_current_tile);
    RUN(an_unaffordable_attack_leaves_the_dagger_equipped);
    RUN(only_restored_wielded_throws_recheck_payment_at_release);
    RUN(a_concurrent_overlay_does_not_hide_a_throw_from_the_next_click);
    RUN(a_lost_opponent_returns_the_dagger_without_a_charge);
    RUN(a_dead_target_and_our_own_follower_do_not_lock_combat);
}
