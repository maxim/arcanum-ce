#include <limits.h>

#include "game/descriptions.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/obj_id.h"
#include "game/obj_pool.h"

#include "obj_harness.h"
#include "test_harness.h"

extern bool test_obj_find_move_off;
void test_fail_stack_creation(bool fail);

TEST(chests_find_existing_stacks_and_repeated_splits_conserve_the_total)
{
    CHECK(obj_harness_init());
    int64_t pc = obj_harness_create_proto(OBJ_TYPE_PC);
    int64_t chest = obj_harness_create_proto(OBJ_TYPE_CONTAINER);
    int64_t rounds = obj_harness_create_proto(OBJ_TYPE_AMMO);
    obj_field_handle_set(pc, OBJ_F_CRITTER_BULLETS, rounds);
    obj_field_int32_set(rounds, OBJ_F_AMMO_QUANTITY, 40);
    int64_t proto = obj_harness_create_proto(OBJ_TYPE_AMMO);
    int64_t gold = obj_harness_create_proto(OBJ_TYPE_GOLD);
    ObjectID bullet_id = objid_create_a(BP_BULLET + 20);
    ObjectID gold_id = objid_create_a(BP_GOLD + 20);
    obj_pool_perm_oid_set(bullet_id, proto);
    obj_pool_perm_oid_set(gold_id, gold);
    int64_t stored, coins;
    test_obj_find_move_off = true;
    obj_create_inst(proto, 1, &stored);
    obj_create_inst(gold, 1, &coins);
    test_obj_find_move_off = false;
    obj_field_int32_set(stored, OBJ_F_AMMO_QUANTITY, 60);
    obj_arrayfield_obj_set(chest, OBJ_F_CONTAINER_INVENTORY_LIST_IDX, 0, stored);
    obj_arrayfield_obj_set(chest, OBJ_F_CONTAINER_INVENTORY_LIST_IDX, 1, coins);
    obj_field_int32_set(chest, OBJ_F_CONTAINER_INVENTORY_NUM, 2);
    int bullet = TIG_ART_AMMO_TYPE_BULLET;
    obj_field_int32_set(coins, OBJ_F_GOLD_QUANTITY, 37);
    CHECK_INT(item_gold_get(chest), 37);
    CHECK_INT(item_ammo_quantity_get(chest, bullet), 60);
    if (item_ammo_quantity_get(chest, bullet) == 60) {
        for (int i = 0; i < 30; i++) {
            CHECK(item_ammo_transfer(pc, chest, 20, bullet, rounds));
            CHECK(item_ammo_transfer(chest, pc, 20, bullet, stored));
            CHECK_INT(item_ammo_quantity_get(chest, bullet), 60);
            CHECK_INT(item_ammo_quantity_get(pc, bullet), 40);
        }
    }
    int64_t empty = obj_harness_create_proto(OBJ_TYPE_NPC);
    test_fail_stack_creation(true);
    CHECK(!item_ammo_transfer(pc, empty, 1, bullet, rounds));
    test_fail_stack_creation(false);
    CHECK_INT(item_ammo_quantity_get(pc, bullet), 40);
    CHECK(!item_ammo_transfer(empty, pc, 5, bullet, OBJ_HANDLE_NULL));
    CHECK(!item_ammo_transfer(0, pc, -1, bullet, OBJ_HANDLE_NULL));
    CHECK_INT(item_ammo_quantity_get(pc, bullet), 40);
    obj_field_int32_set(rounds, OBJ_F_AMMO_QUANTITY, INT_MAX);
    CHECK(!item_ammo_transfer(chest, pc, 1, bullet, stored));
    CHECK_INT(item_ammo_quantity_get(pc, bullet), INT_MAX);
    CHECK_INT(obj_field_int32_get(stored, OBJ_F_AMMO_QUANTITY), 60);
    obj_pool_perm_oid_remove(gold_id);
    obj_pool_perm_oid_remove(bullet_id);
    obj_harness_destroy(empty);
    obj_harness_destroy(stored);
    obj_harness_destroy(coins);
    obj_harness_destroy(proto);
    obj_harness_destroy(gold);
    obj_harness_destroy(rounds);
    obj_harness_destroy(chest);
    obj_harness_destroy(pc);
}

void test_chest_suite(void)
{
    RUN(chests_find_existing_stacks_and_repeated_splits_conserve_the_total);
}
