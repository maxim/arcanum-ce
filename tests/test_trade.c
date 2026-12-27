#include "test_harness.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/critter.h"
#include "game/descriptions.h"
#include "game/item.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/obj_id.h"
#include "game/obj_pool.h"
#include "game/object.h"
#include "game/player.h"
#include "game/proto.h"
#include "game/skill.h"
#include "game/stat.h"
#include "obj_harness.h"
#include "ui/inven_ui.h"
#include "ui/schematic_ui.h"
#include "ui/skill_ui.h"

#include "game/mp_utils.h"

#define MOVES_THERE 0x1
#define IS_DROPPED 0x2

static void mark_as_carried(int64_t item_obj)
{
    obj_field_int32_set(item_obj, OBJ_F_FLAGS, obj_field_int32_get(item_obj, OBJ_F_FLAGS) | OF_INVENTORY);
}

// The things of these tests lie nowhere, so there's nothing to take them from.
static bool without_world;

void __real_object_pickup(int64_t obj, int64_t parent_obj);
void __wrap_object_pickup(int64_t obj, int64_t parent_obj)
{
    if (without_world) {
        mark_as_carried(obj);
    } else {
        __real_object_pickup(obj, parent_obj);
    }
}

// The game's texts aren't loaded.
char* __real_item_effect_get(int num);
char* __wrap_item_effect_get(int num)
{
    return without_world ? NULL : __real_item_effect_get(num);
}

void __real_object_examine(int64_t obj, int64_t pc_obj, char* buffer);
void __wrap_object_examine(int64_t obj, int64_t pc_obj, char* buffer)
{
    if (without_world) {
        strcpy(buffer, "Thing");
    } else {
        __real_object_examine(obj, pc_obj, buffer);
    }
}

// Things take one square of the pack, or two by two with this picture.
#define BIG_PICTURE 77

int __real_tig_art_frame_data(tig_art_id_t art_id, TigArtFrameData* data);
int __wrap_tig_art_frame_data(tig_art_id_t art_id, TigArtFrameData* data)
{
    if (!without_world) {
        return __real_tig_art_frame_data(art_id, data);
    }

    memset(data, 0, sizeof(*data));
    data->width = art_id == BIG_PICTURE ? 64 : 32;
    data->height = data->width;
    return TIG_OK;
}

// No spell is running, but whoever loses a thing is looked up among them.
static MagicTechRunInfo* spells_before;

static int64_t hero_obj;
static int64_t merchant_obj;
static int64_t thing_obj;

// A hero and a merchant with a purse each, and one thing between them.
static int64_t purse(int64_t owner_obj, int quantity)
{
    int64_t gold_obj = obj_harness_create_proto(OBJ_TYPE_GOLD);

    obj_field_int32_set(gold_obj, OBJ_F_GOLD_QUANTITY, quantity);
    obj_field_handle_set(gold_obj, OBJ_F_ITEM_PARENT, owner_obj);
    mark_as_carried(gold_obj);
    obj_field_handle_set(owner_obj, OBJ_F_CRITTER_GOLD, gold_obj);

    return gold_obj;
}

static void begin(int hero_gold, int merchant_gold)
{
    CHECK(obj_harness_init());
    without_world = true;
    spells_before = magictech_run_info;
    magictech_run_info = calloc(512, sizeof(*magictech_run_info));
    hero_obj = obj_harness_create_proto(OBJ_TYPE_PC);
    merchant_obj = obj_harness_create_proto(OBJ_TYPE_NPC);
    thing_obj = obj_harness_create_proto(OBJ_TYPE_GENERIC);
    mark_as_carried(thing_obj);
    purse(hero_obj, hero_gold);
    purse(merchant_obj, merchant_gold);

}

static void end(void)
{
    without_world = false;
    free(magictech_run_info);
    magictech_run_info = spells_before;
    obj_harness_destroy(thing_obj);
    obj_harness_destroy(hero_obj);
    obj_harness_destroy(merchant_obj);
}

static void hand_over(int64_t item_obj, int64_t from_obj, int64_t to_obj, int quantity, int cost, int flags)
{
    Packet81* packet = CALLOC(1, sizeof(*packet));
    packet->type = 81;
    packet->field_8 = flags;
    packet->field_10 = obj_get_id(item_obj);
    packet->field_28 = obj_get_id(from_obj);
    packet->field_40 = obj_get_id(to_obj);
    packet->field_5C = cost;
    packet->field_60 = quantity;
    packet->field_70 = obj_get_id(merchant_obj);
    packet->field_88 = obj_get_id(merchant_obj);
    packet->field_A0 = obj_get_id(hero_obj);
    inven_ui_process_transfer_packet(packet);
}

static int64_t owner_of(int64_t item_obj)
{
    int64_t owner_obj = OBJ_HANDLE_NULL;

    item_parent(item_obj, &owner_obj);
    return owner_obj;
}

TEST(a_thing_that_is_not_paid_for_goes_back_to_its_place)
{
    // Less than the price.
    begin(3, 5);
    item_insert(thing_obj, hero_obj, 24);
    hand_over(thing_obj, hero_obj, merchant_obj, 1, 10, MOVES_THERE);
    CHECK(owner_of(thing_obj) == hero_obj);
    CHECK_INT(item_inventory_location_get(thing_obj), 24);
    CHECK_INT(item_gold_get(hero_obj), 3);
    CHECK_INT(item_gold_get(merchant_obj), 5);

    // What can be paid.
    hand_over(thing_obj, hero_obj, merchant_obj, 1, 4, MOVES_THERE);
    CHECK(owner_of(thing_obj) == merchant_obj);
    CHECK_INT(item_gold_get(hero_obj), 7);
    CHECK_INT(item_gold_get(merchant_obj), 1);
    end();
}

void test_trade_suite(void)
{
    RUN(a_thing_that_is_not_paid_for_goes_back_to_its_place);
}
