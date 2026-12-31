#include "game/anim.h"
#include "game/descriptions.h"
#include "game/item.h"
#include "game/location.h"
#include "game/magictech.h"
#include "game/obj.h"
#include "game/player.h"
#include "game/spell.h"
#include "ui/intgame.h"
#include "ui/item_ui.h"

#include "obj_harness.h"
#include "test_harness.h"

extern bool magictech_initialized;
extern bool test_obj_find_move_off;
extern IntgameMode* test_intgame_mode;
void proto_init_properties(int64_t obj, int description);

// Let the actual targeting code decide. Stop where the engine would consume
// the item or queue a goal, neither of which is safe without a loaded map.
typedef enum Dispatch {
    CANCEL,
    USE,
    APPROACH,
} Dispatch;

static int64_t active_item;
static int64_t dispatched_target;
static Dispatch dispatch;

static void record(Dispatch action, int64_t actor, int64_t item, int64_t target)
{
    CHECK_INT(actor, player_get_local_pc_obj());
    CHECK_INT(item, active_item);
    CHECK_INT(dispatch, CANCEL);
    dispatch = action;
    dispatched_target = target;
}

void __real_item_use_on_obj(int64_t actor, int64_t item, int64_t target);
void __wrap_item_use_on_obj(int64_t actor, int64_t item, int64_t target)
{
    if (active_item == OBJ_HANDLE_NULL) {
        __real_item_use_on_obj(actor, item, target);
        return;
    }
    record(USE, actor, item, target);
}

bool __real_anim_goal_use_item_on_obj(int64_t actor, int64_t target, int64_t item, unsigned int flags);
bool __wrap_anim_goal_use_item_on_obj(int64_t actor, int64_t target, int64_t item, unsigned int flags)
{
    if (active_item == OBJ_HANDLE_NULL) {
        return __real_anim_goal_use_item_on_obj(actor, target, item, flags);
    }
    record(APPROACH, actor, item, target);
    return true;
}

static Dispatch apply(int64_t item, int64_t target, SDL_Keymod shift)
{
    IntgameMode mode = INTGAME_MODE_MAIN;
    test_intgame_mode = &mode;
    active_item = item;
    dispatch = CANCEL;

    // Shift at activation means self-use. Shift pressed later modifies a click.
    bool self = target == player_get_local_pc_obj();
    SDL_SetModState(self ? shift : SDL_KMOD_NONE);
    item_ui_activate(player_get_local_pc_obj(), item);
    if (!self) {
        CHECK_INT(mode, INTGAME_MODE_ITEM);
        TargetDescriptor td;
        target_descriptor_set_obj(&td, target);
        SDL_SetModState(shift);
        item_ui_apply(&td);
    }
    CHECK_INT(mode, INTGAME_MODE_MAIN);
    if (dispatch != CANCEL) {
        CHECK_INT(dispatched_target, target);
    }
    active_item = OBJ_HANDLE_NULL;
    test_intgame_mode = NULL;
    return dispatch;
}

static void place(int64_t obj, int distance)
{
    test_obj_find_move_off = true;
    obj_field_int64_set(obj, OBJ_F_LOCATION, LOCATION_MAKE(100 + distance, 100));
    test_obj_find_move_off = false;
}

TEST(item_targeting_respects_range_inventory_and_shift)
{
    CHECK(obj_harness_init());
    SDL_Keymod mods = SDL_GetModState();
    uint64_t targets = target_flags_get();
    MagicTechInfo* saved = magictech_spells;
    bool initialized = magictech_initialized;
    // Only the targeting fields of the stock spell list are needed.
    enum { HEALING_SALVE = 150, HALLUCINITE = 165 };
    static MagicTechInfo spells[MT_SPELL_COUNT];
    spells[HEALING_SALVE].range = 2;
    spells[HEALING_SALVE].target_params[0].tgt = TGT_OBJECT | TGT_OBJ_T_CRITTER | TGT_OBJ_DAMAGED;
    spells[HALLUCINITE].range = 2;
    spells[HALLUCINITE].target_params[0].tgt = TGT_OBJECT | TGT_OBJ_T_CRITTER;
    spells[SPELL_DIVINE_MAGICK].range = 99;
    spells[SPELL_DIVINE_MAGICK].target_params[0].tgt = TGT_OBJECT | TGT_OBJ_INVEN;
    magictech_spells = spells;
    magictech_initialized = true;

    int64_t previous_pc = player_get_local_pc_obj();
    int64_t pc = obj_harness_create_proto(OBJ_TYPE_PC);
    int64_t npc = obj_harness_create_proto(OBJ_TYPE_NPC);
    int64_t salve = obj_harness_create_proto(OBJ_TYPE_FOOD);
    int64_t drug = obj_harness_create_proto(OBJ_TYPE_FOOD);
    int64_t scroll = obj_harness_create_proto(OBJ_TYPE_SCROLL);
    int64_t sword = obj_harness_create_proto(OBJ_TYPE_WEAPON);
    int64_t bandages = obj_harness_create_proto(OBJ_TYPE_GENERIC);
    proto_init_properties(salve, BP_HEALING_SALVE);
    proto_init_properties(drug, BP_HALLUCINITE);
    proto_init_properties(scroll, BP_SCROLL_OF_DIVINE_MAGIC);
    proto_init_properties(sword, BP_ENCHANTED_SWORD);
    proto_init_properties(bandages, BP_BANDAGES);
    obj_field_int32_set(pc, OBJ_F_HP_PTS, 10);
    obj_field_int32_set(pc, OBJ_F_CRITTER_FATIGUE_PTS, 10);
    player_pc_obj_set(pc);
    place(pc, 0);

    place(npc, 2);
    CHECK_INT(apply(salve, npc, SDL_KMOD_NONE), USE);
    CHECK_INT(apply(salve, npc, SDL_KMOD_LSHIFT), USE);
    CHECK_INT(apply(salve, npc, SDL_KMOD_RSHIFT), USE);
    place(npc, 3);
    CHECK_INT(apply(salve, npc, SDL_KMOD_NONE), APPROACH);
    CHECK_INT(apply(salve, npc, SDL_KMOD_LSHIFT), CANCEL);
    CHECK_INT(apply(salve, npc, SDL_KMOD_RSHIFT), CANCEL);
    CHECK_INT(apply(drug, npc, SDL_KMOD_RSHIFT), CANCEL);
    CHECK_INT(apply(salve, pc, SDL_KMOD_LSHIFT), USE);
    CHECK_INT(apply(salve, pc, SDL_KMOD_RSHIFT), USE);

    // Same sword, same stale pickup coordinates, now in the player's pack.
    place(sword, 110);
    CHECK_INT(apply(scroll, sword, SDL_KMOD_NONE), APPROACH);
    obj_field_int32_set(sword, OBJ_F_FLAGS, obj_field_int32_get(sword, OBJ_F_FLAGS) | OF_INVENTORY);
    obj_field_handle_set(sword, OBJ_F_ITEM_PARENT, pc);
    int64_t parent;
    CHECK(item_parent(sword, &parent) && parent == pc);
    CHECK_INT(apply(scroll, sword, SDL_KMOD_NONE), USE);

    // No spell, a magical item without stored mana, and a range prohibition
    // even at the spell's boundary.
    CHECK_INT(apply(bandages, npc, SDL_KMOD_NONE), USE);
    obj_field_int32_set(bandages, OBJ_F_ITEM_FLAGS, OIF_NO_RANGED_USE);
    CHECK_INT(apply(bandages, npc, SDL_KMOD_NONE), APPROACH);
    obj_field_int32_set(salve, OBJ_F_ITEM_SPELL_MANA_STORE, 0);
    obj_field_int32_set(salve, OBJ_F_ITEM_FLAGS, OIF_IS_MAGICAL);
    CHECK_INT(apply(salve, npc, SDL_KMOD_NONE), APPROACH);
    place(npc, 2);
    CHECK_INT(apply(salve, npc, SDL_KMOD_NONE), USE);
    obj_field_int32_set(salve, OBJ_F_ITEM_FLAGS, OIF_IS_MAGICAL | OIF_NO_RANGED_USE);
    CHECK_INT(apply(salve, npc, SDL_KMOD_NONE), APPROACH);

    player_pc_obj_set(previous_pc);
    obj_harness_destroy(bandages);
    obj_harness_destroy(sword);
    obj_harness_destroy(scroll);
    obj_harness_destroy(drug);
    obj_harness_destroy(salve);
    obj_harness_destroy(npc);
    obj_harness_destroy(pc);
    magictech_initialized = initialized;
    magictech_spells = saved;
    target_flags_set(targets);
    SDL_SetModState(mods);
}

void test_item_ui_suite(void)
{
    RUN(item_targeting_respects_range_inventory_and_shift);
}
