#include "game/obj.h"
#include "ui/intgame.h"
#include "ui/inven_ui.h"

#include "obj_harness.h"
#include "test_harness.h"

extern int64_t inven_ui_drag_source_obj;
extern int64_t inven_ui_pending_item_obj;
void inven_ui_transfer_item(int64_t item, int64_t target, int slot, int flags);

// Shared with test_item_ui.c while exercising targeting without a window.
IntgameMode* test_intgame_mode;

IntgameMode __real_intgame_mode_get(void);
IntgameMode __wrap_intgame_mode_get(void)
{
    return test_intgame_mode != NULL ? *test_intgame_mode : __real_intgame_mode_get();
}
bool __real_intgame_mode_set(IntgameMode value);
bool __wrap_intgame_mode_set(IntgameMode value)
{
    if (test_intgame_mode == NULL) return __real_intgame_mode_set(value);
    *test_intgame_mode = value;
    return true;
}
void __real_intgame_refresh_cursor(void);
void __wrap_intgame_refresh_cursor(void)
{
    if (test_intgame_mode == NULL) __real_intgame_refresh_cursor();
}
void __real_iso_interface_window_set(RotatingWindowType type);
void __wrap_iso_interface_window_set(RotatingWindowType type)
{
    if (test_intgame_mode == NULL) __real_iso_interface_window_set(type);
}

TEST(a_second_transfer_cannot_replace_the_stack_awaiting_confirmation)
{
    CHECK(obj_harness_init());
    int64_t pc = obj_harness_create_proto(OBJ_TYPE_PC);
    int64_t chest = obj_harness_create_proto(OBJ_TYPE_CONTAINER);
    int64_t held = obj_harness_create_proto(OBJ_TYPE_GOLD);
    int64_t stored = obj_harness_create_proto(OBJ_TYPE_GOLD);
    obj_field_int32_set(held, OBJ_F_GOLD_QUANTITY, 40);
    obj_field_int32_set(stored, OBJ_F_GOLD_QUANTITY, 60);
    IntgameMode mode = INTGAME_MODE_LOOT;
    test_intgame_mode = &mode;
    inven_ui_drag_source_obj = pc;
    inven_ui_transfer_item(held, chest, 0, 0);
    CHECK_INT(mode, INTGAME_MODE_QUANTITY);
    CHECK(inven_ui_pending_item_obj_get() == held);
    inven_ui_drag_source_obj = chest;
    inven_ui_transfer_item(stored, pc, 0, 0);
    CHECK(inven_ui_pending_item_obj_get() == held);
    test_intgame_mode = NULL;
    inven_ui_drag_source_obj = inven_ui_pending_item_obj = 0;
    obj_harness_destroy(stored);
    obj_harness_destroy(held);
    obj_harness_destroy(chest);
    obj_harness_destroy(pc);
}

void test_quantity_prompt_suite(void)
{
    RUN(a_second_transfer_cannot_replace_the_stack_awaiting_confirmation);
}
