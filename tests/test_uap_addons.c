// The original Educator and the corrected Master Educator rule.
// The other three - the level cap, no XP per hit, no combat music - are each
// a switch at one or two sites, exercised in scripted runs.

#include "game/background.h"
#include "game/skill.h"

#include "test_harness.h"

static int levels_of(int educator, int follower, bool uap, int* levels)
{
    return background_educate_levels(educator, follower, uap, levels, TRAINING_COUNT + 1);
}

TEST(the_original_trains_followers_to_one_below_the_educator)
{
    int levels[TRAINING_COUNT + 1];

    // A Master (3) trains an untrained follower (0) through 1 and 2.
    CHECK_INT(levels_of(TRAINING_MASTER, TRAINING_NONE, false, levels), 2);
    CHECK_INT(levels[0], TRAINING_APPRENTICE);
    CHECK_INT(levels[1], TRAINING_EXPERT);
    // An Expert raises an untrained follower to Apprentice only.
    CHECK_INT(levels_of(TRAINING_EXPERT, TRAINING_NONE, false, levels), 1);
    CHECK_INT(levels[0], TRAINING_APPRENTICE);
    // Nothing at Apprentice or below, nor for a follower already one below.
    CHECK_INT(levels_of(TRAINING_APPRENTICE, TRAINING_NONE, false, levels), 0);
    CHECK_INT(levels_of(TRAINING_MASTER, TRAINING_EXPERT, false, levels), 0);
    CHECK_INT(levels_of(TRAINING_MASTER, TRAINING_MASTER, false, levels), 0);
}

TEST(uap_master_educator_teaches_each_missing_level)
{
    int levels[TRAINING_COUNT + 1];

    CHECK_INT(levels_of(TRAINING_MASTER, TRAINING_EXPERT, true, levels), 1);
    CHECK_INT(levels[0], TRAINING_MASTER);
    CHECK_INT(levels_of(TRAINING_APPRENTICE, TRAINING_NONE, true, levels), 1);
    CHECK_INT(levels[0], TRAINING_APPRENTICE);
    CHECK_INT(levels_of(TRAINING_MASTER, TRAINING_NONE, true, levels), 3);
    CHECK_INT(levels[0], TRAINING_APPRENTICE);
    CHECK_INT(levels[1], TRAINING_EXPERT);
    CHECK_INT(levels[2], TRAINING_MASTER);
    CHECK_INT(levels_of(TRAINING_EXPERT, TRAINING_EXPERT, true, levels), 0);
    CHECK_INT(levels_of(TRAINING_NONE, TRAINING_NONE, true, levels), 0);
    CHECK_INT(levels_of(TRAINING_APPRENTICE, TRAINING_MASTER, true, levels), 0);
}

void test_uap_addons_suite(void)
{
    RUN(the_original_trains_followers_to_one_below_the_educator);
    RUN(uap_master_educator_teaches_each_missing_level);
}
