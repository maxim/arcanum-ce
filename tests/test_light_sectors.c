// Flip, from Renaissance 8dfc5fe2: exercise the real sector lists, object
// handles and tile projection with test_save_slot's in-memory sector loader.
#include "game/light.h"
#include "game/location.h"
#include "game/object.h"
#include "game/roof.h"
#include "game/sector.h"
#include "obj_harness.h"
#include "test_harness.h"

extern IsoInvalidateRectFunc* light_iso_window_invalidate_rect;
extern void light_anchor_xy(int64_t sx, int64_t sy, int64_t* x, int64_t* y);
extern unsigned int sector_cache_size;
extern unsigned int sector_cache_capacity;
extern bool (*sector_save_func)(Sector*);
extern bool test_obj_find_move_off;

static void check_map_edge(void)
{
    int64_t limit_x, limit_y, x, y;
    location_limits_get(&limit_x, &limit_y);
    location_limits_set(16, 16);

    // Inside tile (0,0), use its actual top left, not a rounded sample point.
    light_anchor_xy(1, 1, &x, &y);
    CHECK_INT(x, -40);
    CHECK_INT(y, 0);
    light_anchor_xy(101, 1, &x, &y);
    CHECK_INT(x, 80);
    CHECK_INT(y, 0);
    light_anchor_xy(-81, -21, &x, &y);
    CHECK_INT(x, -120);
    CHECK_INT(y, -40);

    // With roofs enabled even a failed lookup used to try to load a tile.
    roof_toggle();
    CHECK(!roof_is_covered_xy(101, 1, false));
    CHECK(!roof_is_covered_xy(-81, -21, true));
    CHECK_INT(sector_cache_size, 0);
    roof_toggle();
    location_limits_set(limit_x, limit_y);
}

static int64_t owner;

static void ignore_redraw(TigRect* rect)
{
    (void)rect;
}

static bool destroy_during_sector_walk(Sector* sector)
{
    Sector* locked;
    light_destroy_for_obj(owner);
    // A nested cleanup must not lift the outer walk's lock guard.
    bool acquired = sector_lock(sector->id, &locked);
    CHECK(!acquired);
    if (acquired) {
        sector_unlock(sector->id);
    }
    return false;
}

static void check_object_lights(Sector* first)
{
    int64_t here = sector_loc_from_id(first->id);
    int64_t there = sector_loc_from_id(first->id + 1);
    int64_t proto = obj_harness_create_proto(OBJ_TYPE_GENERIC);
    Sector* second;
    Light* torch = CALLOC(1, sizeof(*torch));
    Light* overlay = CALLOC(1, sizeof(*overlay));
    Light other;

    test_obj_find_move_off = true;
    obj_create_inst(proto, here, &owner);
    test_obj_find_move_off = false;
    torch->obj = owner;
    torch->loc = here;
    torch->flags = LF_00000020; // No animation or art files in the fixture.
    *overlay = *torch;
    other = *torch;
    obj_field_int32_set(owner, OBJ_F_RENDER_FLAGS, ORF_80000000);
    obj_field_ptr_set(owner, OBJ_F_LIGHT_HANDLE, torch);
    sector_light_list_add(&first->lights, torch);

    // Neither direction may force the missing sector into the cache.
    light_move_for_obj(owner, there, 3, 4);
    CHECK(first->lights.head == NULL);
    CHECK_INT(torch->loc, there);
    CHECK_INT(torch->offset_x, 3);
    CHECK(!sector_loaded(first->id + 1));
    light_move_for_obj(owner, here, 0, 0);
    CHECK(first->lights.head && first->lights.head->data == torch && !first->lights.head->next);
    CHECK(!sector_loaded(first->id + 1));

    if (sector_lock(first->id + 1, &second)) {
        light_move_for_obj(owner, there, 0, 0);
        CHECK(first->lights.head == NULL);
        CHECK(second->lights.head && second->lights.head->data == torch && !second->lights.head->next);

        // Recreate stale and duplicate entries for both kinds of object light.
        obj_arrayfield_ptr_set(owner, OBJ_F_OVERLAY_LIGHT_HANDLES, 2, overlay);
        sector_light_list_add(&first->lights, torch);
        sector_light_list_add(&first->lights, overlay);
        sector_light_list_add(&second->lights, &other);
        sector_light_list_add(&second->lights, torch);
        sector_light_list_add(&second->lights, overlay);
        sector_enumerate(destroy_during_sector_walk);
        CHECK(obj_field_ptr_get(owner, OBJ_F_LIGHT_HANDLE) == NULL);
        CHECK(obj_arrayfield_ptr_get(owner, OBJ_F_OVERLAY_LIGHT_HANDLES, 2) == NULL);
        CHECK(first->lights.head == NULL);
        CHECK(second->lights.head && second->lights.head->data == &other && !second->lights.head->next);
        CHECK(sector_light_list_remove(&second->lights, &other));
        CHECK(sector_unlock(second->id));
    } else {
        CHECK(false);
        light_destroy_for_obj(owner);
        light_deallocate(overlay);
    }
    obj_harness_destroy(owner);
    obj_harness_destroy(proto);
}

// Public in ai.c, declared in no header.
extern bool ai_cross_loaded_ground(int64_t from, int64_t to);

// Asking may not load anything, and the tiles beside a line count too.
static void check_cross_loaded_ground(Sector* first)
{
    int64_t here = sector_loc_from_id(first->id);
    int64_t x = LOCATION_GET_X(here);
    int64_t y = LOCATION_GET_Y(here);

    CHECK(ai_cross_loaded_ground(LOCATION_MAKE(x + 1, y + 1), LOCATION_MAKE(x + 62, y + 62)));
    CHECK(ai_cross_loaded_ground(LOCATION_MAKE(x + 62, y + 1), LOCATION_MAKE(x + 1, y + 62)));
    CHECK(!ai_cross_loaded_ground(LOCATION_MAKE(x + 30, y + 30), LOCATION_MAKE(x + 63, y + 30)));
    CHECK(!ai_cross_loaded_ground(LOCATION_MAKE(x + 90, y + 30), LOCATION_MAKE(x + 30, y + 30)));
    CHECK(!ai_cross_loaded_ground(LOCATION_MAKE(x + 30, y + 30), LOCATION_MAKE(x + 30, y + 90)));
    CHECK(!ai_cross_loaded_ground(LOCATION_MAKE(x + 30, y), LOCATION_MAKE(x + 30, y + 30)));
    CHECK(ai_cross_loaded_ground(LOCATION_MAKE(x + 90, y), LOCATION_MAKE(x + 90, y)));
    CHECK(!sector_loaded(first->id + 1));
}

static bool accept_sector_write(Sector* sector)
{
    (void)sector;
    return true;
}

// Ground that was crossed stays in memory longer, as after a real line.
static void check_crossing_keeps_ground(void)
{
    int64_t ids[] = { 1, 2, 3, 4 };
    int64_t here = sector_loc_from_id(ids[0]);
    unsigned int capacity = sector_cache_capacity;
    bool (*save)(Sector*) = sector_save_func;
    Sector* sector;

    CHECK_INT(sector_cache_size, 2);
    sector_cache_capacity = 3;
    sector_save_func = accept_sector_write;
    for (int index = 0; index < 4; index++) {
        // By now the first one is the oldest. Without crossing it would go.
        if (index == 3) {
            CHECK(ai_cross_loaded_ground(here + LOCATION_MAKE(30, 30), here + LOCATION_MAKE(40, 40)));
            // No line, so this one may not count as used.
            int64_t alone = sector_loc_from_id(ids[1]);
            CHECK(ai_cross_loaded_ground(alone, alone));
        }
        CHECK(sector_lock(ids[index], &sector));
        CHECK(sector_unlock(ids[index]));
    }
    CHECK(sector_loaded(ids[0]));
    CHECK(!sector_loaded(ids[1]));
    CHECK(sector_loaded(ids[2]));
    sector_save_func = save;
    sector_cache_capacity = capacity;
}

// Run before the fixture shrinks its cache to one sector for eviction tests.
void check_light_sectors(void)
{
    Sector* first;
    IsoInvalidateRectFunc* saved = light_iso_window_invalidate_rect;
    check_map_edge();
    bool ready = obj_harness_init();
    CHECK(ready);
    if (!ready) {
        return;
    }
    light_iso_window_invalidate_rect = ignore_redraw;
    if (sector_lock(1, &first)) {
        check_cross_loaded_ground(first);
        check_object_lights(first);
        CHECK(sector_unlock(1));
        check_crossing_keeps_ground();
    } else {
        CHECK(false);
    }
    light_iso_window_invalidate_rect = saved;
    object_flush();
    sector_reset();
    sector_block_list_node_pool_exit();
    obj_harness_exit();
}
