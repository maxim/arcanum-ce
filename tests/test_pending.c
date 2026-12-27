#include "game/item.h"
#include "game/obj.h"
#include "ui/inven_ui.h"

#include "obj_harness.h"
#include "test_harness.h"

extern int64_t inven_ui_pending_item_obj;
extern int64_t inven_ui_pending_source_obj;
extern int64_t inven_ui_pending_target_obj;
extern int inven_ui_pending_inventory_location;
extern int inven_ui_pending_cost;
extern int inven_ui_pending_flags;

#define MOVES_THERE 0x1

static void mark_as_carried(int64_t item_obj)
{
    obj_field_int32_set(item_obj, OBJ_F_FLAGS, obj_field_int32_get(item_obj, OBJ_F_FLAGS) | OF_INVENTORY);
}

static int64_t purse(int64_t owner_obj, int quantity)
{
    int64_t gold_obj = obj_harness_create_proto(OBJ_TYPE_GOLD);

    obj_field_int32_set(gold_obj, OBJ_F_GOLD_QUANTITY, quantity);
    obj_field_handle_set(gold_obj, OBJ_F_ITEM_PARENT, owner_obj);
    mark_as_carried(gold_obj);
    obj_field_handle_set(owner_obj, OBJ_F_CRITTER_GOLD, gold_obj);

    return gold_obj;
}

static void hand_over(int64_t item_obj, int64_t from_obj, int64_t to_obj, int quantity, int cost, int flags)
{
    inven_ui_pending_item_obj = item_obj;
    inven_ui_pending_source_obj = from_obj;
    inven_ui_pending_target_obj = to_obj;
    inven_ui_pending_inventory_location = 0;
    inven_ui_pending_cost = cost;
    inven_ui_pending_flags = flags;
    inven_ui_send_transfer_packet(quantity);
}

TEST(what_is_gone_by_the_time_of_the_answer_does_not_change_hands)
{
    int64_t gold_obj;

    int64_t hero_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    int64_t merchant_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    purse(hero_obj, 40);
    purse(merchant_obj, 5);
    gold_obj = obj_field_handle_get(hero_obj, OBJ_F_CRITTER_GOLD);
    hand_over(gold_obj, hero_obj, merchant_obj, 30, 0, MOVES_THERE);
    CHECK_INT(item_gold_get(hero_obj), 10);
    CHECK_INT(item_gold_get(merchant_obj), 35);

    // Fewer are left than were asked about.
    hand_over(gold_obj, hero_obj, merchant_obj, 30, 0, MOVES_THERE);
    CHECK_INT(item_gold_get(hero_obj), 10);
    CHECK_INT(item_gold_get(merchant_obj), 35);

    // Somebody else has it now.
    obj_field_handle_set(gold_obj, OBJ_F_ITEM_PARENT, merchant_obj);
    hand_over(gold_obj, hero_obj, merchant_obj, 5, 0, MOVES_THERE);
    CHECK_INT(item_gold_get(gold_obj), 10);
    CHECK_INT(item_gold_get(merchant_obj), 35);
    inven_ui_pending_item_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_source_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_target_obj = OBJ_HANDLE_NULL;
    inven_ui_pending_flags = 0;
    obj_harness_destroy(hero_obj);
    obj_harness_destroy(merchant_obj);
}

void test_pending_suite(void)
{
    RUN(what_is_gone_by_the_time_of_the_answer_does_not_change_hands);
}
