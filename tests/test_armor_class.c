// `armor class once`. The original applies effects to the armor class and then
// adds the bonus from dexterity, which already has them (0x43D903, 0x43D90E).

#include <stdio.h>
#include <string.h>

#include "game/effect.h"
#include "game/feature.h"
#include "game/item.h"
#include "game/obj.h"
#include "game/object.h"
#include "game/script.h"
#include "game/stat.h"

#include "obj_harness.h"
#include "test_harness.h"

// As in rules/effect.mes: Shield of Protection, the Sword of Defense, and the
// two kinds of curses.
#define SHIELD 63
#define DEFENSE 128
#define HEXED 295
#define HEXED_PERCENT 322

// Not in the game.
#define AT_MOST_40 399

static int64_t hero;
static int64_t armor;
static int64_t shield;

static bool load_effects(const char* contents)
{
    FILE* stream = fopen("rules/effect.mes", "wb");
    if (stream == NULL) return false;
    fputs(contents, stream);
    fclose(stream);

    GameInitInfo init_info = { 0 };
    effect_exit();
    return effect_init(&init_info);
}

static void give(int effect, int cause, int count)
{
    while (count-- > 0) {
        int idx = obj_arrayfield_length_get(hero, OBJ_F_CRITTER_EFFECTS_IDX);
        obj_arrayfield_uint32_set(hero, OBJ_F_CRITTER_EFFECTS_IDX, idx, effect);
        obj_arrayfield_uint32_set(hero, OBJ_F_CRITTER_EFFECT_CAUSE_IDX, idx, cause);
    }
}

static int64_t wear(int slot, int ac)
{
    int64_t item = obj_harness_create_proto(OBJ_TYPE_ARMOR);
    obj_field_int32_set(item, OBJ_F_ARMOR_AC_ADJ, ac);
    // By its slot field, as the harness has no art to wear it in.
    item_insert(item, hero, -1);
    obj_field_int32_set(item, OBJ_F_ITEM_INV_LOCATION, slot);
    return item;
}

// A hero with armor 9 and dexterity 14: 13, as in the game.
static bool begin(void)
{
    CHECK(obj_harness_init());
    CHECK(load_effects("{63}{ac +1}\n{128}{ac +1}\n{295}{ac -1}\n{322}{ac -5%}\n{399}{ac max 40}\n"));
    hero = obj_harness_create_proto(OBJ_TYPE_PC);
    CHECK(hero != OBJ_HANDLE_NULL);
    if (hero == OBJ_HANDLE_NULL) return false;
    obj_field_int32_set(hero, OBJ_F_AC, 0);
    obj_arrayfield_int32_set(hero, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_DEXTERITY, 14);
    obj_arrayfield_int32_set(hero, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_ALIGNMENT, -1000);
    armor = wear(ITEM_INV_LOC_ARMOR, 9);
    shield = wear(ITEM_INV_LOC_SHIELD, 0);
    feature_override(FEATURE_ARMOR_CLASS_ONCE, true);
    return true;
}

static void end(void)
{
    feature_clear_overrides();
    obj_harness_destroy(shield);
    obj_harness_destroy(armor);
    obj_harness_destroy(hero);
}

static void check_ac(int once, int twice)
{
    CHECK_INT(object_get_ac(hero, false), once);
    feature_override(FEATURE_ARMOR_CLASS_ONCE, false);
    CHECK_INT(object_get_ac(hero, false), twice);
    feature_override(FEATURE_ARMOR_CLASS_ONCE, true);
}

TEST(magic_changes_armor_class_once)
{
    CHECK(!feature_default(FEATURE_ARMOR_CLASS_ONCE));
    if (!begin()) return;
    check_ac(13, 13);

    give(DEFENSE, EFFECT_CAUSE_ITEM, 15);
    check_ac(28, 43);
    // The bonus on the character sheet was right all along.
    CHECK_INT(stat_level_get(hero, STAT_AC_ADJUSTMENT), 19);

    give(SHIELD, EFFECT_CAUSE_SPELL, 10);
    check_ac(38, 63);
    end();
}

TEST(curses_count_once_too)
{
    if (!begin()) return;
    give(HEXED, EFFECT_CAUSE_ITEM, 5);
    check_ac(8, 3);
    end();

    // A share of the whole was never doubled, only rounded twice.
    if (!begin()) return;
    give(HEXED_PERCENT, EFFECT_CAUSE_ITEM, 1);
    check_ac(12, 11);
    give(HEXED_PERCENT, EFFECT_CAUSE_ITEM, 3);
    check_ac(10, 10);
    end();
}

TEST(armor_class_stays_within_its_limits)
{
    if (!begin()) return;
    give(SHIELD, EFFECT_CAUSE_SPELL, 90);
    check_ac(95, 95);
    end();

    if (!begin()) return;
    give(HEXED, EFFECT_CAUSE_ITEM, 20);
    check_ac(0, 0);
    end();
}

// UAP's Shadow Shield gives 25 for the 50 it promises.
TEST(the_shadow_shield_keeps_its_promise)
{
    if (!begin()) return;
    Script wield_on = { { 0, 0 }, 30304 };
    obj_arrayfield_script_set(shield, OBJ_F_SCRIPTS_IDX, SAP_WIELD_ON, &wield_on);
    script_local_counter_set(shield, SAP_WIELD_ON, 0, 25);
    give(SHIELD, EFFECT_CAUSE_ITEM, 25);
    check_ac(63, 63);
    CHECK_INT(stat_level_get(hero, STAT_AC_ADJUSTMENT), 54);

    // The spell uses the same effect, but doesn't halve it. When it ends, the
    // game takes off whichever come first: the shield's.
    give(SHIELD, EFFECT_CAUSE_SPELL, 10);
    check_ac(73, 83);
    for (int i = 0; i < 10; i++) effect_remove_one_typed(hero, SHIELD);
    check_ac(63, 63);

    // Limits and shares apply to the whole of it.
    give(AT_MOST_40, EFFECT_CAUSE_ITEM, 1);
    CHECK_INT(object_get_ac(hero, false), 40);
    effect_remove_all_typed(hero, AT_MOST_40);
    give(HEXED_PERCENT, EFFECT_CAUSE_ITEM, 1);
    check_ac(61, 61);
    effect_remove_all_typed(hero, HEXED_PERCENT);

    // Any other shield with this effect.
    wield_on.num = 30174;
    obj_arrayfield_script_set(shield, OBJ_F_SCRIPTS_IDX, SAP_WIELD_ON, &wield_on);
    script_local_counter_set(shield, SAP_WIELD_ON, 0, 25);
    check_ac(38, 63);
    end();
}

// The script adds nothing for a good wearer, but keeps its count from before.
TEST(the_shadow_shield_does_nothing_for_the_good)
{
    if (!begin()) return;
    Script wield_on = { { 0, 0 }, 30304 };
    obj_arrayfield_script_set(shield, OBJ_F_SCRIPTS_IDX, SAP_WIELD_ON, &wield_on);
    script_local_counter_set(shield, SAP_WIELD_ON, 0, 25);
    obj_arrayfield_int32_set(hero, OBJ_F_CRITTER_STAT_BASE_IDX, STAT_ALIGNMENT, 1000);
    check_ac(13, 13);
    give(SHIELD, EFFECT_CAUSE_SPELL, 10);
    check_ac(23, 33);
    end();
}

TEST(restore_the_effect_fixture)
{
    CHECK(load_effects("{1}{unused - see obj_harness.c}\n"));
}

void test_armor_class_suite(void)
{
    RUN(magic_changes_armor_class_once);
    RUN(curses_count_once_too);
    RUN(armor_class_stays_within_its_limits);
    RUN(the_shadow_shield_keeps_its_promise);
    RUN(the_shadow_shield_does_nothing_for_the_good);
    RUN(restore_the_effect_fixture);
}
