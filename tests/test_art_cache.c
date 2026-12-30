// Exercise the cache and the software blitter without game data or a window.
#include "tig/art.h"
#include "tig/file.h"
#include "tig/palette.h"
#include "tig/video.h"

#include "test_harness.h"

#define REPO "./arcanum_test_art_cache"
#define BADART REPO "/art/badart.art"
#define MOUSE REPO "/art/mouse.art"

static void write_art_of(const char* path, int frames)
{
    // One rotation, one palette, up to three raw frames. The frames on either
    // side make a read past the middle frame visible even without ASan.
    const uint32_t header[33] = { TIG_ART_0x01, 10, 8, 1, 0, 0, 0, 0, frames };
    static const uint32_t palette[256] = { 0, 1, 2, 3, 4, 5 };
    static const uint32_t frame[7] = { 2, 2, 4 };
    static const uint8_t pixels[] = { 5, 5, 5, 5, 1, 2, 3, 4, 5, 5, 5, 5 };
    FILE* stream = fopen(path, "wb");
    int i;

    CHECK(stream != NULL);
    if (stream == NULL) {
        return;
    }
    CHECK_INT(fwrite(header, sizeof(header), 1, stream), 1);
    CHECK_INT(fwrite(palette, sizeof(palette), 1, stream), 1);
    for (i = 0; i < frames; i++) {
        CHECK_INT(fwrite(frame, sizeof(frame), 1, stream), 1);
    }
    CHECK_INT(fwrite(pixels, 4 * frames, 1, stream), 1);
    CHECK_INT(fclose(stream), 0);
}

static void write_art(const char* path)
{
    write_art_of(path, 3);
}

TEST(missing_art_is_cached_by_the_requested_path)
{
    tig_art_id_t mouse;
    tig_art_id_t button;

    write_art(BADART);
    CHECK_INT(tig_art_misc_id_create(TIG_ART_SYSTEM_MOUSE, 0, &mouse), TIG_OK);
    CHECK_INT(tig_art_misc_id_create(TIG_ART_SYSTEM_BUTTON, 0, &button), TIG_OK);
    CHECK_INT(tig_art_touch(mouse), TIG_OK);
    CHECK_INT(tig_art_touch(button), TIG_OK);

    // Alternate keys to exercise the sorted lookup, not just the last hit.
    // Another load of the stand-in would now fail.
    CHECK_INT(remove(BADART), 0);
    CHECK_INT(tig_art_touch(mouse), TIG_OK);
    CHECK_INT(tig_art_touch(button), TIG_OK);
    tig_art_flush();
    CHECK_INT(tig_art_touch(mouse), TIG_ERR_IO);
}

static void check_blit(TigArtBlitInfo* blit, int a, int b, int c, int d)
{
    TigVideoBuffer* dst = blit->dst_video_buffer;
    TigVideoBufferData data;
    uint32_t* row;

    CHECK_INT(tig_video_buffer_fill(dst, NULL, 0), TIG_OK);
    CHECK_INT(tig_art_blit(blit), TIG_OK);
    CHECK_INT(tig_video_buffer_lock(dst), TIG_OK);
    CHECK_INT(tig_video_buffer_data(dst, &data), TIG_OK);
    row = (uint32_t*)data.pixels;
    CHECK_INT(row[0] & 0xFFFFFF, a);
    CHECK_INT(row[1] & 0xFFFFFF, b);
    row = (uint32_t*)((uint8_t*)data.pixels + data.pitch);
    CHECK_INT(row[0] & 0xFFFFFF, c);
    CHECK_INT(row[1] & 0xFFFFFF, d);
    tig_video_buffer_unlock(dst);
}

TEST(stretched_art_stops_at_the_frame_edge_after_clipping)
{
    TigVideoBufferCreateInfo info = { 0 };
    TigArtBlitInfo blit = { 0 };
    TigRect src = { 0, 0, 2, 2 };
    TigRect dst = { -1, -1, 3, 3 };

    write_art(MOUSE);
    CHECK_INT(tig_art_misc_id_create(TIG_ART_SYSTEM_MOUSE, 0, &blit.art_id), TIG_OK);
    blit.art_id = tig_art_id_frame_set(blit.art_id, 1);
    CHECK_INT(tig_art_id_frame_get(blit.art_id), 1);
    blit.src_rect = &src;
    blit.dst_rect = &dst;
    info.width = info.height = 2;
    int rc = tig_video_buffer_create(&info, &blit.dst_video_buffer);
    CHECK_INT(rc, TIG_OK);
    if (rc == TIG_OK) {
        // #343 rounds the starting index to 1. The next step adds 2/3
        // to 0.5 and reaches index 2, outside this 2x2 frame.
        check_blit(&blit, 4, 0, 0, 0);
        blit.flags = TIG_ART_BLT_FLIP_X;
        check_blit(&blit, 3, 0, 0, 0);

        // A mirrored row starts at the opposite edge of the full frame.
        dst = (TigRect){ 0, -2, 2, 4 };
        blit.flags = TIG_ART_BLT_FLIP_Y;
        check_blit(&blit, 1, 2, 1, 2);

        // Clipping the right and bottom to one pixel rounds the visible
        // source span to zero, but the first sample is still in bounds.
        dst = (TigRect){ 1, 1, 5, 5 };
        blit.flags = 0;
        check_blit(&blit, 0, 0, 0, 1);
        tig_video_buffer_destroy(blit.dst_video_buffer);
    }
    remove(MOUSE);
}

// A mod can replace an art by one with fewer frames, while a save still names a later one.
TEST(an_id_that_names_a_missing_frame_shows_the_first)
{
    TigArtFrameData data;
    tig_art_id_t art_id;
    uint8_t pixels[4] = { 0 };

    write_art_of(MOUSE, 3);
    CHECK_INT(tig_art_misc_id_create(TIG_ART_SYSTEM_MOUSE, 0, &art_id), TIG_OK);
    art_id = tig_art_id_frame_set(art_id, 2);
    CHECK_INT(tig_art_id_frame_get(art_id), 2);
    tig_art_flush();
    write_art_of(MOUSE, 1);

    CHECK_INT(tig_art_frame_data(art_id, &data), TIG_OK);
    CHECK_INT(data.width, 2);
    CHECK_INT(data.height, 2);
    CHECK_INT(tig_art_pixels_copy(art_id, pixels, 2), TIG_OK);
    CHECK_INT(pixels[0], 5);
    CHECK_INT(pixels[3], 5);
    tig_art_flush();
    remove(MOUSE);
}

void test_art_cache_suite(void)
{
    TigInitInfo init = { 0 };
    init.bpp = 32;
    tig_color_set_rgba_settings(0xFF0000, 0xFF00, 0xFF, 0xFF000000);
    tig_palette_init(&init);
    tig_art_init(&init);
    tig_file_mkdir(REPO);
    tig_file_mkdir(REPO "/art");
    tig_file_repository_add(REPO);

    RUN(missing_art_is_cached_by_the_requested_path);
    RUN(stretched_art_stops_at_the_frame_edge_after_clipping);
    RUN(an_id_that_names_a_missing_frame_shows_the_first);

    tig_art_exit();
    tig_palette_exit();
    tig_file_repository_remove(REPO);
    remove(REPO "/art");
    remove(REPO);
}
