// `grenade caution`: whether an NPC throws a grenade with itself or a friend
// in the blast. The decision is the engine's own `ai_use_grenade`. There is no
// map here, so the critters around the target come from `bystander`, and the
// throw stops where its animation would start.

#include "game/ai.h"
#include "game/critter.h"
#include "game/descriptions.h"
#include "game/feature.h"
#include "game/item.h"
#include "game/location.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/obj_flags.h"
#include "game/object.h"
#include "game/object_node.h"
#include "game/skill.h"

#include "obj_harness.h"
#include "test_harness.h"

extern bool magictech_initialized;
extern bool test_obj_find_move_off;
void proto_init_properties(int64_t obj, int description);

bool ai_use_grenade(int64_t thrower, int64_t target, int64_t distance);

enum {
    NO_SPELL = 10000,
    // What the original looks up for an item without a spell.
    NO_SPELL_MASKED = NO_SPELL & 0xFF,
    EXPLOSIVE = 175,
    STUN = 179,
};

static int64_t thrower;
static int64_t target;
static int64_t bystander;
static int64_t grenade;
static int throws;

void __real_object_list_rect(LocRect* rect, unsigned int flags, ObjectList* objects);
void __wrap_object_list_rect(LocRect* rect, unsigned int flags, ObjectList* objects)
{
    if (thrower == OBJ_HANDLE_NULL) {
        __real_object_list_rect(rect, flags, objects);
        return;
    }

    // The thrower has none: an empty list, counted as the engine does.
    object_list_followers(thrower, objects);
    int64_t critters[] = { target, bystander };
    for (int i = 0; i < 2; i++) {
        if (critters[i] == OBJ_HANDLE_NULL) {
            continue;
        }
        int type = obj_field_int32_get(critters[i], OBJ_F_TYPE);
        int64_t loc = obj_field_int64_get(critters[i], OBJ_F_LOCATION);
        int64_t x = LOCATION_GET_X(loc);
        int64_t y = LOCATION_GET_Y(loc);
        if ((flags & (type == OBJ_TYPE_PC ? OBJ_TM_PC : OBJ_TM_NPC)) != 0
            && x >= rect->x1 && x <= rect->x2 && y >= rect->y1 && y <= rect->y2) {
            ObjectNode* node = object_node_create();
            node->obj = critters[i];
            node->next = objects->head;
            objects->head = node;
        }
    }
}

int __real_path_make_straight(int64_t from, int64_t to, int8_t* rotations);
int __wrap_path_make_straight(int64_t from, int64_t to, int8_t* rotations)
{
    // No steps to check, so nothing in the way.
    return thrower != OBJ_HANDLE_NULL ? 0 : __real_path_make_straight(from, to, rotations);
}

bool __real_anim_goal_throw_item(int64_t obj, int64_t item, int64_t loc);
bool __wrap_anim_goal_throw_item(int64_t obj, int64_t item, int64_t loc)
{
    if (thrower == OBJ_HANDLE_NULL) {
        return __real_anim_goal_throw_item(obj, item, loc);
    }
    CHECK(obj == thrower);
    CHECK(item == grenade);
    CHECK(loc == obj_field_int64_get(target, OBJ_F_LOCATION));
    throws++;
    return true;
}

static void place(int64_t obj, int x, int y)
{
    test_obj_find_move_off = true;
    obj_field_int64_set(obj, OBJ_F_LOCATION, LOCATION_MAKE(100 + x, 100 + y));
    test_obj_find_move_off = false;
}

static int64_t critter(int type, int faction)
{
    int64_t obj = obj_harness_create_proto(type);

    obj_field_int32_set(obj, OBJ_F_HP_PTS, 10);
    if (type == OBJ_TYPE_NPC) {
        obj_field_int32_set(obj, OBJ_F_NPC_FLAGS, 0);
        obj_field_int32_set(obj, OBJ_F_NPC_FACTION, faction);
    }
    place(obj, 0, 0);
    return obj;
}

static bool throws_from(int distance)
{
    throws = 0;
    obj_field_int32_set(thrower, OBJ_F_NPC_FLAGS, ONF_CHECK_GRENADE);
    place(thrower, distance, 0);
    bool thrown = ai_use_grenade(thrower, target, distance);
    CHECK_INT(throws, thrown ? 1 : 0);
    // Either way it has made up its mind.
    CHECK((obj_field_int32_get(thrower, OBJ_F_NPC_FLAGS) & ONF_CHECK_GRENADE) == 0);
    return thrown;
}

static bool throws_near(int64_t obj, int x, int y)
{
    bystander = obj;
    place(bystander, x, y);
    bool thrown = throws_from(10);
    bystander = OBJ_HANDLE_NULL;
    return thrown;
}

static MagicTechInfo* saved_spells;
static bool saved_initialized;

static void begin(void)
{
    static MagicTechInfo spells[MT_SPELL_COUNT];

    CHECK(obj_harness_init());
    saved_spells = magictech_spells;
    saved_initialized = magictech_initialized;
    spells[EXPLOSIVE].target_params[0].radius = 2;
    spells[STUN].target_params[0].radius = 3;
    // Any value but 0, to tell this spell from none.
    spells[NO_SPELL_MASKED].target_params[0].radius = 5;
    magictech_spells = spells;
    magictech_initialized = true;

    grenade = obj_harness_create_proto(OBJ_TYPE_GENERIC);
    proto_init_properties(grenade, BP_EXPLOSIVE_GRENADE);
}

static void arm(int64_t obj)
{
    thrower = obj;
    obj_arrayfield_int32_set(obj, OBJ_F_CRITTER_BASIC_SKILL_IDX, BASIC_SKILL_THROWING, 1);
    obj_field_int32_set(obj, OBJ_F_CRITTER_INVENTORY_NUM, 1);
    obj_arrayfield_obj_set(obj, OBJ_F_CRITTER_INVENTORY_LIST_IDX, 0, grenade);
}

static void end(void)
{
    if (thrower != OBJ_HANDLE_NULL) {
        obj_field_int32_set(thrower, OBJ_F_CRITTER_INVENTORY_NUM, 0);
    }
    thrower = target = bystander = OBJ_HANDLE_NULL;
    obj_harness_destroy(grenade);
    grenade = OBJ_HANDLE_NULL;
    magictech_initialized = saved_initialized;
    magictech_spells = saved_spells;
    feature_clear_overrides();
}

TEST(grenade_caution_is_off_unless_asked_for)
{
    FeatureId id;

    CHECK(feature_find("grenade caution", &id));
    CHECK_INT(id, FEATURE_GRENADE_CAUTION);
    CHECK(!feature_default(FEATURE_GRENADE_CAUTION));
}

TEST(grenade_caution_reads_the_radius_of_the_spell)
{
    begin();
    CHECK_INT(obj_field_int32_get(grenade, OBJ_F_ITEM_SPELL_1), EXPLOSIVE);

    for (int on = 0; on <= 1; on++) {
        feature_override(FEATURE_GRENADE_CAUTION, on);
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, EXPLOSIVE);
        CHECK_INT(item_weapon_aoe_radius(grenade), on ? 2 : 0);
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, STUN);
        CHECK_INT(item_weapon_aoe_radius(grenade), on ? 3 : 0);
        // The original takes the radius of an unrelated spell here.
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, NO_SPELL);
        CHECK_INT(item_weapon_aoe_radius(grenade), on ? 0 : 5);
        // A malformed item must not index past the spell table.
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, MT_SPELL_COUNT);
        CHECK_INT(item_weapon_aoe_radius(grenade), 0);
        // Nor turn a corrupt ID into a real spell by dropping the high bits.
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, EXPLOSIVE + 256);
        CHECK_INT(item_weapon_aoe_radius(grenade), 0);
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, EXPLOSIVE - 256);
        CHECK_INT(item_weapon_aoe_radius(grenade), 0);
    }

    end();
}

TEST(an_enemy_keeps_itself_and_its_friends_out_of_the_blast)
{
    begin();
    int64_t enemy = critter(OBJ_TYPE_NPC, 2);
    int64_t friend = critter(OBJ_TYPE_NPC, 2);
    int64_t stranger = critter(OBJ_TYPE_NPC, 3);
    int64_t pc = critter(OBJ_TYPE_PC, 0);
    arm(enemy);
    target = pc;

    for (int on = 0; on <= 1; on++) {
        feature_override(FEATURE_GRENADE_CAUTION, on);
        CHECK_INT(throws_from(1), !on);
        CHECK_INT(throws_from(2), !on);
        CHECK(throws_from(3));

        CHECK_INT(throws_near(friend, 0, 1), !on);
        CHECK_INT(throws_near(friend, -2, 0), !on);
        CHECK_INT(throws_near(friend, 2, 2), !on);
        CHECK(throws_near(friend, 0, 3));
        CHECK(throws_near(friend, -3, 2));
        CHECK(throws_near(stranger, 0, 1));

        // A wider blast, and an item with none.
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, STUN);
        CHECK_INT(throws_near(friend, 0, 3), !on);
        CHECK(throws_near(friend, 0, 4));
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, NO_SPELL);
        CHECK_INT(throws_near(friend, 0, 1), on);
        obj_field_int32_set(grenade, OBJ_F_ITEM_SPELL_1, EXPLOSIVE);
    }

    obj_field_int32_set(friend, OBJ_F_HP_DAMAGE, 32000);
    CHECK(critter_is_dead(friend));
    CHECK(throws_near(friend, 0, 1));

    end();
    obj_harness_destroy(pc);
    obj_harness_destroy(stranger);
    obj_harness_destroy(friend);
    obj_harness_destroy(enemy);
}

TEST(a_follower_counts_the_player_only_when_blasts_hurt_the_party)
{
    begin();
    int64_t pc = critter(OBJ_TYPE_PC, 0);
    int64_t follower = critter(OBJ_TYPE_NPC, 1);
    int64_t other = critter(OBJ_TYPE_NPC, 1);
    int64_t enemy = critter(OBJ_TYPE_NPC, 2);
    critter_leader_set(follower, pc);
    critter_leader_set(other, pc);
    arm(follower);
    target = enemy;

    for (int on = 0; on <= 1; on++) {
        for (int blasts = 0; blasts <= 1; blasts++) {
            feature_override(FEATURE_GRENADE_CAUTION, on);
            feature_override(FEATURE_GRENADE_BLASTS, blasts);
            CHECK_INT(throws_near(pc, 0, 1), !(on && blasts));
            CHECK_INT(throws_near(pc, 0, 2), !(on && blasts));
            CHECK(throws_near(pc, 0, 3));
            // Another follower counts even when the blast would spare them.
            CHECK_INT(throws_near(other, 0, 2), !on);
            CHECK(throws_near(other, 0, 3));
        }
    }

    end();
    critter_leader_set(other, OBJ_HANDLE_NULL);
    critter_leader_set(follower, OBJ_HANDLE_NULL);
    obj_harness_destroy(enemy);
    obj_harness_destroy(other);
    obj_harness_destroy(follower);
    obj_harness_destroy(pc);
}

void test_grenade_caution_suite(void)
{
    RUN(grenade_caution_is_off_unless_asked_for);
    RUN(grenade_caution_reads_the_radius_of_the_spell);
    RUN(an_enemy_keeps_itself_and_its_friends_out_of_the_blast);
    RUN(a_follower_counts_the_player_only_when_blasts_hurt_the_party);
}
