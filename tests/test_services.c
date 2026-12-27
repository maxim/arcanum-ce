#include "game/item.h"
#include "game/obj.h"
#include "game/skill.h"

#include "obj_harness.h"
#include "test_harness.h"

static int64_t purse(int64_t owner_obj, int quantity)
{
    int64_t gold_obj = obj_harness_create_proto(OBJ_TYPE_GOLD);

    obj_field_int32_set(gold_obj, OBJ_F_GOLD_QUANTITY, quantity);
    obj_field_handle_set(gold_obj, OBJ_F_ITEM_PARENT, owner_obj);
    obj_field_int32_set(gold_obj, OBJ_F_FLAGS, OF_INVENTORY);
    obj_field_handle_set(owner_obj, OBJ_F_CRITTER_GOLD, gold_obj);

    return gold_obj;
}

TEST(a_service_is_done_on_things_that_can_not_be_handed_over)
{
    int64_t hero_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    int64_t merchant_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    int64_t thing_obj = obj_harness_create_proto(OBJ_TYPE_GENERIC);
    int64_t payment = purse(hero_obj, 10);
    int64_t till = purse(merchant_obj, 5);

    obj_field_int32_set(thing_obj, OBJ_F_ITEM_FLAGS, OIF_NO_DROP);
    obj_field_int32_set(thing_obj, OBJ_F_ITEM_MAGIC_TECH_COMPLEXITY, 50);
    CHECK_INT(item_check_remove(thing_obj), ITEM_CANNOT_NOT_DROPPABLE);

    // Paid first, or there's none.
    CHECK(!item_perform_identify_service(thing_obj, merchant_obj, hero_obj, 11));
    CHECK(!skill_perform_repair_service(thing_obj, merchant_obj, hero_obj, 11));
    CHECK(!item_is_identified(thing_obj));
    CHECK_INT(item_gold_get(hero_obj), 10);

    CHECK(item_perform_identify_service(thing_obj, merchant_obj, hero_obj, 7));
    CHECK(item_is_identified(thing_obj));
    CHECK_INT(item_gold_get(hero_obj), 3);
    CHECK_INT(item_gold_get(merchant_obj), 12);
    obj_harness_destroy(till);
    obj_harness_destroy(payment);
    obj_harness_destroy(thing_obj);
    obj_harness_destroy(merchant_obj);
    obj_harness_destroy(hero_obj);
}

void test_services_suite(void)
{
    RUN(a_service_is_done_on_things_that_can_not_be_handed_over);
}
