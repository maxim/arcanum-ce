// What makes crowds cheaper must not change any answer: here, bits counted
// without the table.

#include "game/obj_private.h"

#include "obj_harness.h"
#include "test_harness.h"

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

void test_crowd_suite(void)
{
    RUN(bits_are_counted_up_to_the_last_one_asked_for);
}
