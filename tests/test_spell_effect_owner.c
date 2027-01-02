// `spell effect owner`: whose spell effect a search finds. The same spell on
// two characters gives both the same picture and spell run, so only the owner
// tells their animations apart. The effects here are started, looked up and
// removed by the engine's own `animfx_add`, `anim_eye_candy_is_active` and
// `animfx_remove`, with real animation slots.

#include <stdlib.h>
#include <string.h>

#include "game/anim.h"
#include "game/anim_private.h"
#include "game/animfx.h"
#include "game/feature.h"
#include "game/obj.h"
#include "game/object.h"

#include "obj_harness.h"
#include "test_harness.h"

// test_imports.c: every picture exists, without the game's archives.
extern bool test_all_art_exists;
extern bool test_obj_find_move_off;
// Globalized out of object.c (tests/CMakeLists.txt).
extern IsoInvalidateRectFunc* object_iso_invalidate_rect;

enum {
    SPELL = 7,
    OTHER_SPELL = 8,
    SHIELD = 0,
    SPARKS = 1,
    LAST_SLOT = ANIM_RUN_INFO_COUNT - 1,
};

static AnimFxListEntry entries[2];
static AnimFxList effects;
static AnimRunInfo* saved_slots;
static int saved_high_water;
static int saved_allocated;
static int saved_active;
static IsoInvalidateRectFunc* saved_invalidate_rect;
static int64_t prototype;
static int64_t first;
static int64_t second;

static void invalidate_nothing(TigRect* rect)
{
    (void)rect;
}

static void clear_slots(void)
{
    for (int slot = 0; slot < ANIM_RUN_INFO_COUNT; slot++) {
        memset(&anim_run_info[slot], 0, sizeof(anim_run_info[slot]));
        anim_id_init(&anim_run_info[slot].id);
        anim_run_info[slot].current_goal = -1;
    }
    anim_run_info_high_water = 0;
    animNumActiveGoals = 0;
}

static bool set_up(void)
{
    saved_slots = malloc(sizeof(anim_run_info));
    if (saved_slots == NULL) {
        return false;
    }
    memcpy(saved_slots, anim_run_info, sizeof(anim_run_info));
    saved_high_water = anim_run_info_high_water;
    saved_allocated = anim_num_allocated_run_indices;
    saved_active = animNumActiveGoals;
    saved_invalidate_rect = object_iso_invalidate_rect;
    object_iso_invalidate_rect = invalidate_nothing;

    // Overlay cleanup writes transient render flags. Only instances have
    // storage for those fields; never animate the prototype itself.
    prototype = obj_harness_create_proto(OBJ_TYPE_NPC);
    test_obj_find_move_off = true;
    obj_create_inst(prototype, 1, &first);
    obj_create_inst(prototype, 1, &second);
    test_obj_find_move_off = false;

    animfx_list_init(&effects);
    effects.entries = entries;
    effects.num_effects = 2;
    for (int fx = 0; fx < 2; fx++) {
        memset(&entries[fx], 0, sizeof(entries[fx]));
        CHECK_INT(tig_art_eye_candy_id_create(20 + fx, 0, 0, 0, 0, 0, 4, &entries[fx].eye_candy_art_id), TIG_OK);
        entries[fx].flags = ANIMFX_LIST_ENTRY_FOREGROUND_OVERLAY | ANIMFX_LIST_ENTRY_ANIMATES | ANIMFX_LIST_ENTRY_LOOPS;
        entries[fx].sound = -1;
        entries[fx].light_art_id = TIG_ART_ID_INVALID;
    }
    test_all_art_exists = true;
    clear_slots();
    return first != OBJ_HANDLE_NULL && second != OBJ_HANDLE_NULL;
}

static void tear_down(void)
{
    // Ends what is left, and the time events with it.
    for (int slot = 0; slot < ANIM_RUN_INFO_COUNT; slot++) {
        if ((anim_run_info[slot].flags & 0x1) != 0) {
            anim_interrupt(&anim_run_info[slot].id, PRIORITY_HIGHEST);
        }
    }
    test_all_art_exists = false;
    feature_clear_overrides();
    memcpy(anim_run_info, saved_slots, sizeof(anim_run_info));
    free(saved_slots);
    anim_run_info_high_water = saved_high_water;
    anim_num_allocated_run_indices = saved_allocated;
    animNumActiveGoals = saved_active;
    object_iso_invalidate_rect = saved_invalidate_rect;
    obj_harness_destroy(first);
    obj_harness_destroy(second);
    obj_harness_destroy(prototype);
}

// What a spell does to a character it reaches. Takes the lowest free slot.
static bool cast(int64_t obj, int fx, int spell)
{
    AnimFxNode node;

    animfx_node_init(&effects, &node, obj, spell, fx);
    node.animate = true;
    node.flags = ANIMFX_PLAY_CHECK_ALREADY;
    return animfx_add(&node);
}

static bool shielded(int64_t obj)
{
    return anim_eye_candy_is_active(obj, entries[SHIELD].eye_candy_art_id, SPELL);
}

// Whether the slot runs an effect on `obj`, asked without a search.
static bool runs(int slot, int64_t obj)
{
    return (anim_run_info[slot].flags & 0x1) != 0 && anim_run_info[slot].anim_obj == obj;
}

static void move_slot(int from, int to)
{
    anim_run_info[to] = anim_run_info[from];
    anim_run_info[to].id.slot_num = to;
    anim_run_info[to].cur_stack_data = &anim_run_info[to].goals[0];
    memset(&anim_run_info[from], 0, sizeof(anim_run_info[from]));
    anim_id_init(&anim_run_info[from].id);
    anim_run_info[from].current_goal = -1;
    anim_run_info_note_used(to);
}

TEST(spell_effect_owner_is_off_unless_asked_for)
{
    FeatureId id;

    CHECK(feature_find("spell effect owner", &id));
    CHECK_INT(id, FEATURE_SPELL_EFFECT_OWNER);
    CHECK(!feature_default(FEATURE_SPELL_EFFECT_OWNER));
}

TEST(the_second_character_gets_the_effect_too)
{
    for (int on = 0; on <= 1; on++) {
        CHECK(set_up());
        feature_override(FEATURE_SPELL_EFFECT_OWNER, on);

        CHECK(cast(first, SHIELD, SPELL));
        CHECK(shielded(first));
        // The original takes the first one's effect for the second's.
        CHECK_INT(shielded(second), !on);
        CHECK_INT(cast(second, SHIELD, SPELL), on);
        CHECK(runs(0, first));
        CHECK_INT(runs(1, second), on);

        // Once it has the effect, it does not get another.
        if (on) {
            CHECK(shielded(second));
            CHECK(!cast(second, SHIELD, SPELL));
            CHECK(!runs(2, second));
        }
        tear_down();
    }
}

TEST(removing_an_effect_leaves_the_other_characters_alone)
{
    for (int on = 0; on <= 1; on++) {
        CHECK(set_up());
        feature_override(FEATURE_SPELL_EFFECT_OWNER, true);
        CHECK(cast(first, SHIELD, SPELL));
        CHECK(cast(second, SHIELD, SPELL));
        feature_override(FEATURE_SPELL_EFFECT_OWNER, on);

        // The original removes the first one's.
        animfx_remove(&effects, second, SHIELD, SPELL);
        CHECK_INT(runs(0, first), on);
        CHECK_INT(runs(1, second), !on);

        // The overlay goes with the animation. Nothing is left to remove.
        if (on) {
            CHECK(!shielded(second));
            animfx_remove(&effects, second, SHIELD, SPELL);
            CHECK(runs(0, first));
            animfx_remove(&effects, first, SHIELD, SPELL);
            CHECK(!runs(0, first));
            CHECK(!shielded(first));
        }
        tear_down();
    }
}

TEST(the_search_stays_with_its_owner_past_another_spell)
{
    for (int on = 0; on <= 1; on++) {
        CHECK(set_up());
        feature_override(FEATURE_SPELL_EFFECT_OWNER, true);
        CHECK(cast(second, SPARKS, OTHER_SPELL));
        CHECK(cast(first, SHIELD, SPELL));
        CHECK(cast(second, SHIELD, SPELL));
        feature_override(FEATURE_SPELL_EFFECT_OWNER, on);

        animfx_remove(&effects, second, SHIELD, SPELL);
        CHECK(runs(0, second));
        CHECK_INT(runs(1, first), on);
        CHECK_INT(runs(2, second), !on);
        tear_down();
    }
}

TEST(an_effect_that_ended_or_is_ending_is_not_found)
{
    for (int on = 0; on <= 1; on++) {
        CHECK(set_up());
        feature_override(FEATURE_SPELL_EFFECT_OWNER, on);
        CHECK(cast(first, SHIELD, SPELL));

        // Interrupted from within its own step, it waits for that to finish.
        anim_run_info[0].flags |= 0x2;
        CHECK_INT(shielded(first), !on);
        // A slot not in use, whose old contents are still there.
        anim_run_info[0].flags = 0;
        CHECK_INT(shielded(first), !on);
        // Running, without a goal.
        anim_run_info[0].flags = 0x1;
        anim_run_info[0].current_goal = -1;
        CHECK_INT(shielded(first), !on);

        anim_run_info[0].current_goal = 0;
        CHECK(shielded(first));
        // A slot properly given back is not found either way.
        animfx_remove(&effects, first, SHIELD, SPELL);
        CHECK(!runs(0, first));
        CHECK(!shielded(first));
        tear_down();
    }
}

TEST(the_search_reaches_the_last_slot_and_stops_there)
{
    AnimID id;

    CHECK(set_up());
    feature_override(FEATURE_SPELL_EFFECT_OWNER, true);
    CHECK(cast(second, SHIELD, SPELL));
    move_slot(0, LAST_SLOT);
    CHECK(cast(first, SHIELD, SPELL));

    CHECK(anim_find_first_of_type(second, AG_EYE_CANDY, &id));
    CHECK_INT(id.slot_num, LAST_SLOT);
    CHECK(!anim_find_next_of_type(second, AG_EYE_CANDY, &id));
    CHECK(anim_find_first_of_type(first, AG_EYE_CANDY, &id));
    CHECK_INT(id.slot_num, 0);
    CHECK(!anim_find_next_of_type(first, AG_EYE_CANDY, &id));

    animfx_remove(&effects, second, SHIELD, SPELL);
    CHECK(!runs(LAST_SLOT, second));
    CHECK(runs(0, first));
    tear_down();
}

// Looking for a different spell must stop even with the original search.
TEST(a_missing_effect_does_not_read_past_the_last_slot)
{
    for (int on = 0; on <= 1; on++) {
        AnimID id;

        CHECK(set_up());
        feature_override(FEATURE_SPELL_EFFECT_OWNER, on);
        CHECK(cast(first, SPARKS, OTHER_SPELL));
        move_slot(0, LAST_SLOT);

        CHECK(anim_find_first_of_type(first, AG_EYE_CANDY, &id));
        CHECK_INT(id.slot_num, LAST_SLOT);
        CHECK(!shielded(first));
        animfx_remove(&effects, first, SHIELD, SPELL);
        CHECK(!anim_find_next_of_type(first, AG_EYE_CANDY, &id));
        CHECK_INT(id.slot_num, LAST_SLOT);
        CHECK(runs(LAST_SLOT, first));
        tear_down();
    }
}

// The same either way.

TEST(one_character_alone_is_unchanged)
{
    for (int on = 0; on <= 1; on++) {
        CHECK(set_up());
        feature_override(FEATURE_SPELL_EFFECT_OWNER, on);
        CHECK(!shielded(first));
        CHECK(cast(first, SPARKS, OTHER_SPELL));
        CHECK(!shielded(first));
        CHECK(cast(first, SHIELD, SPELL));
        CHECK(shielded(first));
        CHECK(!cast(first, SHIELD, SPELL));
        // The same picture from another spell, and another from the same.
        CHECK(!anim_eye_candy_is_active(first, entries[SHIELD].eye_candy_art_id, OTHER_SPELL));
        CHECK(!anim_eye_candy_is_active(first, entries[SPARKS].eye_candy_art_id, SPELL));
        CHECK(!shielded(OBJ_HANDLE_NULL));
        animfx_remove(&effects, OBJ_HANDLE_NULL, SHIELD, SPELL);

        animfx_remove(&effects, first, SHIELD, SPELL);
        CHECK(runs(0, first));
        CHECK(!runs(1, first));
        tear_down();
    }
}

TEST(other_animations_are_searched_as_before)
{
    for (int on = 0; on <= 1; on++) {
        AnimID id;

        CHECK(set_up());
        feature_override(FEATURE_SPELL_EFFECT_OWNER, on);
        CHECK(cast(first, SHIELD, SPELL));
        anim_run_info[0].goals[0].type = AG_FLOATING;
        CHECK(anim_find_first_of_type(second, AG_FLOATING, &id));
        CHECK_INT(id.slot_num, 0);
        // Without an id the original asks for the owner already.
        CHECK(!anim_find_next_of_type(second, AG_FLOATING, NULL));
        anim_run_info[0].goals[0].type = AG_EYE_CANDY;
        CHECK(!anim_find_next_of_type(second, AG_EYE_CANDY, NULL));
        tear_down();
    }
}

void test_spell_effect_owner_suite(void)
{
    RUN(spell_effect_owner_is_off_unless_asked_for);
    RUN(the_second_character_gets_the_effect_too);
    RUN(removing_an_effect_leaves_the_other_characters_alone);
    RUN(the_search_stays_with_its_owner_past_another_spell);
    RUN(an_effect_that_ended_or_is_ending_is_not_found);
    RUN(the_search_reaches_the_last_slot_and_stops_there);
    RUN(a_missing_effect_does_not_read_past_the_last_slot);
    RUN(one_character_alone_is_unchanged);
    RUN(other_animations_are_searched_as_before);
}
