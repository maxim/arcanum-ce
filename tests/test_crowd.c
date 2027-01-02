// What makes crowds cheaper must not change any answer: bits counted without
// the table, and effects read at once.

#include <stdio.h>
#include <string.h>

#include "game/effect.h"
#include "game/obj.h"
#include "game/obj_private.h"
#include "game/object.h"
#include "game/stat.h"

#include "obj_harness.h"
#include "test_harness.h"

#define HEALTHIER 52
#define HEALTHIEST 53

static int64_t kind;
static int64_t npc;

static bool begin(void)
{
    FILE* stream;
    GameInitInfo init_info = { 0 };

    CHECK(obj_harness_init());
    stream = fopen("rules/effect.mes", "wb");
    CHECK(stream != NULL);
    if (stream == NULL) return false;
    fputs("{52}{maxhps +7}\n{53}{maxhps +11}\n", stream);
    fclose(stream);
    effect_exit();
    CHECK(effect_init(&init_info));

    kind = obj_harness_create_proto(OBJ_TYPE_NPC);
    CHECK(kind != OBJ_HANDLE_NULL);
    for (int stat = STAT_STRENGTH; stat <= STAT_CHARISMA; stat++) {
        obj_arrayfield_int32_set(kind, OBJ_F_CRITTER_STAT_BASE_IDX, stat, 8);
    }
    obj_create_inst(kind, 1, &npc);
    return npc != OBJ_HANDLE_NULL;
}

static void end(void)
{
    obj_harness_destroy(npc);
    obj_harness_destroy(kind);
}

static void give(int effect)
{
    int idx = obj_arrayfield_length_get(npc, OBJ_F_CRITTER_EFFECTS_IDX);
    obj_arrayfield_uint32_set(npc, OBJ_F_CRITTER_EFFECTS_IDX, idx, effect);
    obj_arrayfield_uint32_set(npc, OBJ_F_CRITTER_EFFECT_CAUSE_IDX, idx, EFFECT_CAUSE_ITEM);
}

TEST(bits_are_counted_up_to_the_last_one_asked_for)
{
    static const unsigned int values[] = { 0, 1, 0x80000000, 0xFFFFFFFF, 0xA5A5A5A5, 0x00010000, 0x7FFF8001 };

    CHECK(obj_harness_init());
    for (size_t index = 0; index < SDL_arraysize(values); index++) {
        int expected = 0;
        for (int n = 0; n <= 32; n++) {
            CHECK_INT(bitset_count_bits((int)values[index], n), expected);
            if (n < 32) expected += values[index] >> n & 1;
        }
    }
}

TEST(reading_an_array_at_once_gives_the_same_values)
{
    unsigned int values[80];

    if (!begin()) return;
    CHECK_INT(obj_arrayfield_uint32_get_all(npc, OBJ_F_CRITTER_EFFECTS_IDX, values, 80), 0);

    for (int index = 0; index < 70; index++) give(100 + index * 3);
    memset(values, 0xEE, sizeof(values));
    CHECK_INT(obj_arrayfield_uint32_get_all(npc, OBJ_F_CRITTER_EFFECTS_IDX, values, 64), 70);
    for (int index = 0; index < 64; index++) CHECK_INT(values[index], 100 + index * 3);
    CHECK_INT(values[64], 0xEEEEEEEE);
    end();
}

TEST(a_missing_element_reads_as_zero)
{
    unsigned int values[4] = { 9, 9, 9, 9 };

    if (!begin()) return;
    obj_arrayfield_uint32_set(npc, OBJ_F_CRITTER_EFFECTS_IDX, 0, 5);
    obj_arrayfield_uint32_set(npc, OBJ_F_CRITTER_EFFECTS_IDX, 2, 7);
    obj_arrayfield_uint32_set(npc, OBJ_F_CRITTER_EFFECTS_IDX, 3, 8);
    int cnt = obj_arrayfield_uint32_get_all(npc, OBJ_F_CRITTER_EFFECTS_IDX, values, 4);
    CHECK_INT(cnt, obj_arrayfield_length_get(npc, OBJ_F_CRITTER_EFFECTS_IDX));
    for (int index = 0; index < cnt; index++) {
        CHECK_INT(values[index], obj_arrayfield_uint32_get(npc, OBJ_F_CRITTER_EFFECTS_IDX, index));
    }
    end();
}

TEST(an_array_of_another_width_is_not_copied)
{
    unsigned int values[2] = { 9, 9 };
    Script script = { 0 };

    if (!begin()) return;
    script.num = 1;
    obj_arrayfield_script_set(npc, OBJ_F_SCRIPTS_IDX, 0, &script);
    CHECK_INT(obj_arrayfield_length_get(npc, OBJ_F_SCRIPTS_IDX), 1);
    CHECK_INT(obj_arrayfield_uint32_get_all(npc, OBJ_F_SCRIPTS_IDX, values, 2), 0);
    CHECK_INT(values[0], 9);
    end();
}

TEST(effects_past_the_first_64_still_count)
{
    if (!begin()) return;
    int before = object_hp_max(npc);
    for (int index = 0; index < 64; index++) give(HEALTHIER);
    for (int index = 64; index < 70; index++) give(HEALTHIEST);
    CHECK_INT(object_hp_max(npc), before + 64 * 7 + 6 * 11);
    end();
}

void test_crowd_suite(void)
{
    RUN(bits_are_counted_up_to_the_last_one_asked_for);
    RUN(reading_an_array_at_once_gives_the_same_values);
    RUN(a_missing_element_reads_as_zero);
    RUN(an_array_of_another_width_is_not_copied);
    RUN(effects_past_the_first_64_still_count);
}
