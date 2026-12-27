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
#include "ui/intgame.h"
#include "ui/inven_ui.h"
#include "game/item.h"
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

void test_imports_suite(void)
{
    RUN(a_dead_target_and_our_own_follower_do_not_lock_combat);
}
