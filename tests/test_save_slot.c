// R2: exercise the production four-file transaction, not a second model of it.
// Every fault/crash boundary is in real I/O. Archives are generated and loaded
// by TIG; metadata and thumbnail fixtures must agree with their generation.
#include "game/gamelib.h"
#include "game/save_transaction.h"

#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <utime.h>
#ifndef _WIN32
// The two kill cases fork a child and SIGKILL it at every I/O boundary; the
// Windows build of the suite (release 1, R6, under Wine) has neither, so it
// compiles them out and says so. The failure-injection halves still run.
#include <sys/wait.h>
#endif
#include <unistd.h>

#include "test_harness.h"
#include "tig/file.h"

#ifdef _WIN32
#define mkdir(path, mode) mkdir(path)
#endif

#define REPO "./arcanum_test_slot_repo"
#define TXN REPO "/Save/ce-save-transaction"
#define OLD_DATA "the previous save's complete data"
#define NEW_DATA "replacement data, deliberately a different length"

static int events;
static int fail_at;
static int kill_at;
static bool armed;
#ifdef __linux__
static const char* unreadable;
bool __real_tig_file_exists(const char*, TigFileInfo*);
bool __wrap_tig_file_exists(const char* path, TigFileInfo* info)
{
    if (unreadable && strstr(path, unreadable)) {
        errno = EIO;
        return false;
    }
    return __real_tig_file_exists(path, info);
}

DIR* __real_opendir(const char*);
DIR* __wrap_opendir(const char* path)
{
    if (unreadable && strcmp(unreadable, "directory") == 0) {
        errno = EIO;
        return NULL;
    }
    return __real_opendir(path);
}
#endif

static bool fail_publish;
static bool fail_restore;
static bool no_restore_space;
#ifdef __linux__
static int flushes;
static bool restoring_without_barrier;
#endif
static bool fail_cleanup;
static const char* fail_open;
static const char* fail_close;
static TigFile* close_target;
static int fake_bmp; // 0: real renderer, 1: successful fixture, 2: failure
static const char* slot_name = "Slot0001";
static const char* const ext[] = { "tfai", "tfaf", "bmp", "gsi" };

extern int __real_tig_file_rename(const char*, const char*);
extern int __real_tig_file_remove(const char*);
extern TigFile* __real_tig_file_fopen(const char*, const char*);
extern int __real_tig_file_fclose(TigFile*);
extern size_t __real_tig_file_fwrite(const void*, size_t, size_t, TigFile*);
extern int __real_tig_video_buffer_save_to_bmp(TigVideoBufferSaveToBmpInfo*);

static bool fault(void)
{
    if (!armed) {
        return false;
    }
    events++;
    return fail_at != 0 && events == fail_at;
}

static void crash(void)
{
#ifndef _WIN32
    if (armed && kill_at != 0 && events == kill_at) {
        kill(getpid(), SIGKILL);
        _exit(99);
    }
#endif
}

int __wrap_tig_file_rename(const char* src, const char* dst)
{
    int rc;
    if (fault()
        || (fail_publish && strstr(src, "new.tfaf") != NULL)
        || (fail_restore && strstr(src, "restore.tmp") != NULL)) {
        return 1;
    }
#ifdef __linux__
    if (armed && flushes == 0 && strstr(src, "restore.tmp")) restoring_without_barrier = true;
#endif
    rc = __real_tig_file_rename(src, dst);
    crash();
    return rc;
}

int __wrap_tig_file_remove(const char* path)
{
    int rc;
    if (fault() || (fail_cleanup && strstr(path, "old.tfaf") != NULL)) {
        return 1;
    }
    rc = __real_tig_file_remove(path);
    crash();
    return rc;
}

TigFile* __wrap_tig_file_fopen(const char* path, const char* mode)
{
    TigFile* stream;
    if (fault() || (fail_open != NULL && strstr(path, fail_open) != NULL)) {
        return NULL;
    }
    if (no_restore_space && strstr(path, "restore.tmp") != NULL) {
        errno = ENOSPC;
        return NULL;
    }
    stream = __real_tig_file_fopen(path, mode);
    if (fail_close != NULL && strchr(mode, 'w') != NULL && strstr(path, fail_close) != NULL) {
        close_target = stream;
    }
    crash();
    return stream;
}

int __wrap_tig_file_fclose(TigFile* stream)
{
    bool failed = fault() || (stream != NULL && stream == close_target);
    int rc = __real_tig_file_fclose(stream);
    if (stream == close_target) {
        close_target = NULL;
    }
    crash();
    return failed ? EOF : rc;
}

size_t __wrap_tig_file_fwrite(const void* data, size_t size, size_t count, TigFile* stream)
{
    size_t written;
    if (fault()) {
        return 0;
    }
    written = __real_tig_file_fwrite(data, size, count, stream);
    crash();
    return written;
}

int __wrap_tig_video_buffer_save_to_bmp(TigVideoBufferSaveToBmpInfo* info)
{
    TigFile* stream;
    bool ok;
    if (fake_bmp == 0) {
        return __real_tig_video_buffer_save_to_bmp(info);
    }
    if (fake_bmp == 2) {
        return TIG_ERR_IO;
    }
    stream = tig_file_fopen(info->path, "wb");
    if (stream == NULL) {
        return TIG_ERR_IO;
    }
    ok = tig_file_fwrite("fixture bmp", 11, 1, stream) == 1;
    if (tig_file_fclose(stream) != 0) {
        ok = false;
    }
    return ok ? TIG_OK : TIG_ERR_IO;
}

// Fixture cleanup deliberately uses libc, independent of the code under test.
static void erase(const char* path)
{
    DIR* dir = opendir(path);
    struct dirent* entry;
    char child[1024];
    if (dir == NULL) {
        unlink(path);
        return;
    }
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        erase(child);
    }
    closedir(dir);
    rmdir(path);
}

static void write_text(const char* path, const char* text)
{
    FILE* stream = fopen(path, "wb");
    CHECK(stream != NULL);
    if (stream != NULL) {
        CHECK(fputs(text, stream) >= 0);
        CHECK_INT(fclose(stream), 0);
    }
}

static void check_text(const char* path, const char* text)
{
    char buffer[256] = { 0 };
    FILE* stream = fopen(path, "rb");
    CHECK(stream != NULL);
    if (stream != NULL) {
        fread(buffer, 1, sizeof(buffer) - 1, stream);
        fclose(stream);
        CHECK_STR(buffer, text);
    }
}

static void reset_faults(void)
{
    armed = false;
    events = fail_at = kill_at = 0;
    no_restore_space = fail_publish = fail_restore = fail_cleanup = false;
    fail_open = fail_close = NULL;
    close_target = NULL;
    fake_bmp = 0;
}

static void begin(bool old_exists)
{
    char path[TIG_MAX_PATH];
    reset_faults();
    erase(REPO);
    mkdir(REPO, 0700);
    mkdir(REPO "/Save", 0700); // The real installation's capital S.
    mkdir(REPO "/source", 0700);
    mkdir(REPO "/unpacked", 0700);
    CHECK(tig_file_repository_add(REPO));
    if (old_exists) {
        write_text(REPO "/source/data.sav", OLD_DATA);
        snprintf(path, sizeof(path), "save\\%s", slot_name);
        CHECK(tig_file_archive(path, "source"));
        snprintf(path, sizeof(path), REPO "/Save/%s.bmp", slot_name);
        write_text(path, "old bmp");
        snprintf(path, sizeof(path), REPO "/Save/%sdescription.gsi", slot_name);
        write_text(path, "old metadata");
    }
    CHECK(save_transaction_begin());
    write_text(REPO "/source/data.sav", NEW_DATA);
    CHECK(tig_file_archive(SAVE_TRANSACTION_STAGE, "source"));
    write_text(TXN "/new.bmp", "new bmp");
    write_text(TXN "/new.gsi", "new metadata");
}

static void end(void)
{
    reset_faults();
    CHECK(tig_file_repository_remove(REPO));
    erase(REPO);
}

// Asserts archive LOADABILITY and both companion files, not just existence.
static void check_generation(bool is_new, bool old_exists)
{
    char path[TIG_MAX_PATH];
    int i;
    if (!is_new && !old_exists) {
        for (i = 0; i < 4; i++) {
            snprintf(path, sizeof(path), REPO "/Save/%s%s.%s", slot_name,
                i == 3 ? "description" : "", ext[i]);
            CHECK(access(path, F_OK) != 0);
        }
        return;
    }
    snprintf(path, sizeof(path), "save\\%s", slot_name);
    CHECK(tig_file_unarchive(path, "unpacked"));
    check_text(REPO "/unpacked/data.sav", is_new ? NEW_DATA : OLD_DATA);
    snprintf(path, sizeof(path), REPO "/Save/%s.bmp", slot_name);
    check_text(path, is_new ? "new bmp" : "old bmp");
    snprintf(path, sizeof(path), REPO "/Save/%sdescription.gsi", slot_name);
    check_text(path, is_new ? "new metadata" : "old metadata");
}

#include "game/sector.h"
#include "game/location.h"
#include "game/object.h"
#include "game/script.h"

extern void check_light_sectors(void);
extern void script_release_focus_objs(ScriptFocusObject type, ObjectList* objects);

static bool sector_fixture;
static int loads;
extern unsigned int sector_cache_capacity;
extern unsigned int sector_cache_size;
extern bool (*sector_save_func)(Sector*);
extern bool (*sector_load_func)(int64_t, Sector*);

bool __real_map_is_valid(void);
bool __wrap_map_is_valid(void)
{
    return sector_fixture || __real_map_is_valid();
}
static bool fake_sector_load(int64_t id, Sector* sector)
{
    loads++;
    return true;
}
static bool reject_sector_write(Sector* sector)
{
    return false;
}

TEST(sector_failures_retain_the_dirty_copy_for_retry)
{
    begin(false);
    GameInitInfo init = { 0 };
    Sector* sector;
    CHECK(sector_init(&init));
    sector_fixture = true;
    sector_map_name_set("source", "source");
    sector_block_set(1, true);
    fail_open = "map.sbf";
    CHECK(!sector_flush(1));
    fail_open = NULL;
    fail_close = "map.sbf";
    CHECK(!sector_flush(1));
    fail_close = NULL;
    CHECK(sector_flush(1));
    CHECK(tig_file_exists("source\\map.sbf", NULL));
    sector_block_init();

    sector_load_func = fake_sector_load;
    sector_save_func = reject_sector_write;
    check_light_sectors();
    loads = 0;
    unsigned int capacity = sector_cache_capacity;
    sector_cache_capacity = 1;
    // An empty portal search locks sector 1. If the script leaves it locked,
    // flush skips the failing writer and incorrectly reports a successful save.
    LocRect rect = { 64, 1, 65, 2 };
    ObjectList matches;
    object_list_rect(&rect, OBJ_TM_PORTAL, &matches);
    CHECK(matches.head == NULL);
    CHECK_INT(matches.num_sectors, 1);
    script_release_focus_objs(SFO_ANY_PORTAL_IN_VICINITY, &matches);
    if (sector_lock(2, &sector)) sector_unlock(2);
    CHECK_INT(loads, 1);
    CHECK(!sector_flush(0));
    CHECK_INT(sector_cache_size, 1);
    sector_cache_capacity = capacity;
    sector_fixture = false;
    sector_exit();
    end();
}

TEST(clean_commit_preserves_slot_names_and_loadable_archives)
{
    const char* names[] = { "Slot0001", "SlotAuto", "Slot0000" };
    unsigned int i;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        slot_name = names[i];
        begin(true);
        CHECK(save_transaction_commit(slot_name, "description"));
        CHECK(save_transaction_recover());
        check_generation(true, true);
        CHECK(access(TXN, F_OK) != 0);
        end();
    }
    slot_name = "Slot0001";
}

static void add_older_label(void)
{
    struct utimbuf older = { 1100000000, 1100000000 };
    write_text(REPO "/Save/Slot0001another.gsi", "stale metadata");
    CHECK_INT(utime(REPO "/Save/Slot0001another.gsi", &older), 0);
}

TEST(exact_slot_resolution_uses_the_newest_label_within_the_requested_slot)
{
    char name[64];

    begin(true);
    CHECK(gamelib_save_name_resolve("Slot0001", name, sizeof(name)));
    CHECK_STR(name, "Slot0001description");
    CHECK(gamelib_save_name_resolve("slot0001", name, sizeof(name)));
    CHECK_STR(name, "Slot0001description");
    CHECK(!gamelib_save_name_resolve("Slot0002", name, sizeof(name)));
    CHECK(!gamelib_save_name_resolve("Slot001", name, sizeof(name)));
    CHECK(!gamelib_save_name_resolve("Slot00x1", name, sizeof(name)));
    CHECK(!gamelib_save_name_resolve("Slot0001extra", name, sizeof(name)));
    CHECK(!gamelib_save_name_resolve("Slot0001", name, 8));

    add_older_label();
    CHECK(gamelib_save_name_resolve("Slot0001", name, sizeof(name)));
    CHECK_STR(name, "Slot0001description");
    CHECK_STR(gamelib_last_save_name(), "Slot0001description");
    GameSaveList list;
    gamelib_savelist_create(&list);
    CHECK_INT(list.count, 1);
    if (list.count) CHECK_STR(list.names[0], "Slot0001description");
    gamelib_savelist_destroy(&list);
    struct utimbuf same = { 1100000000, 1100000000 };
    CHECK_INT(utime(REPO "/Save/Slot0001description.gsi", &same), 0);
    CHECK(gamelib_save_name_resolve("Slot0001", name, sizeof(name)));
    CHECK_STR(name, "Slot0001another");
    end();

    slot_name = "SlotAuto";
    begin(true);
    CHECK(gamelib_save_name_resolve("SlotAuto", name, sizeof(name)));
    CHECK_STR(name, "SlotAutodescription");
    end();
    slot_name = "Slot0001";
}

TEST(a_deleted_save_is_gone_with_all_its_labels)
{
    begin(true);
    add_older_label();
    CHECK(save_transaction_delete("Slot0001description"));
    CHECK(access(REPO "/Save/Slot0001description.gsi", F_OK) != 0);
    CHECK(access(REPO "/Save/Slot0001another.gsi", F_OK) != 0);
    CHECK(access(REPO "/Save/Slot0001.tfaf", F_OK) != 0);
    CHECK(access(REPO "/Save/Slot0001.tfai", F_OK) != 0);
    CHECK(access(REPO "/Save/Slot0001.bmp", F_OK) != 0);
    CHECK(!save_transaction_delete("Slot"));
    end();

    // When a file can't be removed, the save stays as it was.
    begin(true);
    armed = true;
    fail_at = 1;
    CHECK(!save_transaction_delete("Slot0001description"));
    reset_faults();
    CHECK(save_transaction_recover());
    check_generation(false, true);
    end();
}


TEST(partial_cleanup_never_rolls_back_a_committed_generation)
{
    begin(true);
    fail_cleanup = true;
    CHECK(save_transaction_commit(slot_name, "description"));
    CHECK(access(TXN "/old.tfai", F_OK) != 0);
    CHECK(access(TXN "/old.tfaf", F_OK) == 0);
    CHECK(access(TXN "/settled", F_OK) == 0);
    CHECK(!save_transaction_recover());
    check_generation(true, true);
    fail_cleanup = false;
    CHECK(save_transaction_recover());
    CHECK(save_transaction_recover());
    check_generation(true, true);
    end();
}

TEST(failed_restore_retains_all_backups_and_blocks_readers)
{
    GameSaveList list;
    begin(true);
    fail_publish = true;
    fail_restore = true;
    CHECK(!save_transaction_commit(slot_name, "description"));
    CHECK(access(TXN "/pending", F_OK) == 0);
    CHECK(access(TXN "/old.tfai", F_OK) == 0);
    CHECK(access(TXN "/old.tfaf", F_OK) == 0);
    CHECK(!gamelib_slot_recover());
    gamelib_savelist_create(&list);
    CHECK_INT(list.count, 0);
    CHECK(!gamelib_load(slot_name)); // Must return before touching game state.
    reset_faults();
    CHECK(save_transaction_recover());
    check_generation(false, true);
    end();
}

TEST(metadata_and_thumbnail_failures_do_not_touch_the_old_slot)
{
    GameSaveInfo info = { 0 };
    int kind;
    strcpy(info.name, "Slot0001");
    strcpy(info.description, "description");
    strcpy(info.module_name, "Arcanum");
    strcpy(info.pc_name, "Player");
    // The fourth kind writes through /dev/full, which Windows has not.
#ifndef _WIN32
    for (kind = 0; kind < 4; kind++) {
#else
    for (kind = 0; kind < 3; kind++) {
#endif
        begin(true);
        fake_bmp = kind == 0 ? 2 : 1;
        if (kind == 1) {
            fail_open = "new.gsi";
        } else if (kind == 2) {
            fail_close = "new.gsi";
        } else if (kind == 3) {
            // Actual buffered write failure, not just an injected return code.
            unlink(TXN "/new.gsi");
#ifndef _WIN32
            CHECK_INT(symlink("/dev/full", TXN "/new.gsi"), 0);
#endif
        }
        CHECK(!gamelib_saveinfo_save(&info));
        reset_faults();
        check_generation(false, true);
        CHECK(save_transaction_recover());
        end();
    }
}

TEST(every_commit_io_failure_recovers_a_whole_generation)
{
    int limit;
    int point;
    int old;
    bool committed;
    for (old = 0; old < 2; old++) {
        begin(old != 0);
        armed = true;
        CHECK(save_transaction_commit(slot_name, "description"));
        limit = events;
        armed = false;
        CHECK(limit > 10);
        end();
        for (point = 1; point <= limit; point++) {
            begin(old != 0);
            fail_at = point;
            armed = true;
            // A failed final durability barrier reports failure but leaves a complete new slot.
            committed = save_transaction_commit(slot_name, "description") || access(TXN "/settled", F_OK) == 0;
            reset_faults();
            CHECK(save_transaction_recover());
            CHECK(save_transaction_recover());
            check_generation(committed, old != 0);
            end();
        }
    }
}

#ifndef _WIN32
TEST(killing_the_real_commit_at_every_io_boundary_is_recoverable)
{
    int limit;
    int point;
    int old;
    for (old = 0; old < 2; old++) {
        begin(old != 0);
        armed = true;
        CHECK(save_transaction_commit(slot_name, "description"));
        limit = events;
        armed = false;
        CHECK(limit > 10);
        end();
        for (point = 1; point <= limit; point++) {
            pid_t child;
            int status;
            bool committed;
            begin(old != 0);
            fflush(NULL);
            child = fork();
            if (child == 0) {
                kill_at = point;
                armed = true;
                _exit(save_transaction_commit(slot_name, "description") ? 0 : 1);
            }
            CHECK(child > 0);
            if (child > 0) {
                CHECK(waitpid(child, &status, 0) == child);
                CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
                // settled can itself have been cleaned up; with neither
                // pending nor staged metadata left, publication completed.
                committed = access(TXN "/settled", F_OK) == 0
                    || (access(TXN "/pending", F_OK) != 0
                        && access(TXN "/new.gsi", F_OK) != 0);
                CHECK(save_transaction_recover());
                CHECK(save_transaction_recover());
                check_generation(committed, old != 0);
            }
            end();
        }
    }
}
#endif /* !_WIN32 */

// A second failure or SIGKILL DURING rollback must leave enough information
// for a third attempt. This exercises restoration copies and settled cleanup.
static void leave_pending(void)
{
    begin(true);
    fail_publish = true;
    fail_restore = true;
    CHECK(!save_transaction_commit(slot_name, "description"));
    reset_faults();
    CHECK(access(TXN "/pending", F_OK) == 0);
}

TEST(recovery_itself_survives_every_io_failure_and_interruption)
{
    int limit;
    int point;
    leave_pending();
    armed = true;
    CHECK(save_transaction_recover());
    limit = events;
    reset_faults();
    end();
    for (point = 1; point <= limit; point++) {
#ifndef _WIN32
        pid_t child;
        int status;
#endif
        leave_pending();
        armed = true;
        fail_at = point;
        CHECK(!save_transaction_recover());
        CHECK(access(TXN "/pending", F_OK) == 0 || access(TXN "/settled", F_OK) == 0
            || access(TXN, F_OK) == 0); // Last directory removal may fail.
        reset_faults();
        CHECK(save_transaction_recover());
        check_generation(false, true);
        end();

#ifndef _WIN32
        leave_pending();
        fflush(NULL);
        child = fork();
        if (child == 0) {
            armed = true;
            kill_at = point;
            _exit(save_transaction_recover() ? 0 : 1);
        }
        CHECK(child > 0);
        if (child > 0) {
            CHECK(waitpid(child, &status, 0) == child);
            CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
            CHECK(save_transaction_recover());
            CHECK(save_transaction_recover());
            check_generation(false, true);
        }
        end();
#endif
    }
}

#ifdef __linux__
// Which save is the newest goes by these times.
static time_t time_of(const char* path)
{
    struct stat st;

    CHECK_INT(stat(path, &st), 0);
    return st.st_mtime;
}

static void set_time_of(const char* path, time_t seconds)
{
    CHECK_INT(utime(path, &(struct utimbuf) { seconds, seconds }), 0);
}

TEST(a_new_label_is_later_than_all_others)
{
    time_t ahead = time(NULL) + 3600;

    // The clock was set back since this one was made.
    begin(true);
    write_text(REPO "/Save/SlotAutoAuto-Save.gsi", "from the future");
    set_time_of(REPO "/Save/SlotAutoAuto-Save.gsi", ahead);
    CHECK(save_transaction_commit(slot_name, "description"));
    CHECK_INT(time_of(REPO "/Save/Slot0001description.gsi") - ahead, 2);
    check_generation(true, true);
    end();

    // Within the same two seconds, which is all that FAT knows.
    begin(true);
    ahead = time(NULL);
    write_text(REPO "/Save/SlotAutoAuto-Save.gsi", "just now");
    set_time_of(REPO "/Save/SlotAutoAuto-Save.gsi", ahead);
    CHECK(save_transaction_commit(slot_name, "description"));
    CHECK(time_of(REPO "/Save/Slot0001description.gsi") >= ahead + 2);
    end();
}

TEST(a_restored_label_keeps_its_time)
{
    begin(true);
    set_time_of(REPO "/Save/Slot0001description.gsi", 1100000000);
    fail_publish = fail_restore = true;
    CHECK(!save_transaction_commit(slot_name, "description"));
    reset_faults();
    CHECK(access(TXN "/pending", F_OK) == 0);
    CHECK(save_transaction_recover());
    CHECK_INT(time_of(REPO "/Save/Slot0001description.gsi"), 1100000000);
    check_generation(false, true);
    end();
}

#endif

TEST(legacy_backups_and_corrupt_records_are_preserved_not_guessed_at)
{
    begin(true);
    write_text(REPO "/Save/Slot0001.tfai.bak", "ambiguous previous R2 backup");
    CHECK(!save_transaction_recover());
    check_text(REPO "/Save/Slot0001.tfai.bak", "ambiguous previous R2 backup");
    check_generation(false, true);
    unlink(REPO "/Save/Slot0001.tfai.bak");
    write_text(TXN "/pending", "incomplete journal");
    CHECK(!save_transaction_recover());
    check_text(TXN "/pending", "incomplete journal");
    check_generation(false, true);
    end();
}

// An unreadable save list and an empty one look identical on screen, so the
// verdict has to survive the call that produced it. `mainmenu_ui` reads exactly
// this to choose between "Load Failed" and showing the player nothing at all.
TEST(a_blocked_recovery_is_still_reportable_after_the_list_is_refused)
{
    begin(true);
    write_text(REPO "/Save/Slot0001.tfai.bak", "ambiguous previous R2 backup");
    CHECK(!gamelib_slot_recover());
    CHECK(gamelib_slot_recovery_blocked_get());
    // Asking twice must not launder the verdict into a success.
    CHECK(!gamelib_slot_recover());
    CHECK(gamelib_slot_recovery_blocked_get());

    unlink(REPO "/Save/Slot0001.tfai.bak");
    CHECK(gamelib_slot_recover());
    CHECK(!gamelib_slot_recovery_blocked_get());
    check_generation(false, true);
    end();
}

#ifdef __linux__
// Model card writeback separately from process death. A successful syncfs
// snapshots the whole save filesystem. On a cut we can lose everything since
// that barrier, or keep newer directory entries but lose unsynced data.
#define STABLE REPO "/stable"
#define LIVE REPO "/Save"
static bool snapshot;
static int directories;
static bool no_dir_sync;

static void mirror(const char* src, const char* dst)
{
    DIR* dir = opendir(src);
    struct dirent* entry;
    if (!dir || mkdir(dst, 0700) != 0) abort();
    while ((entry = readdir(dir)) != NULL) {
        char a[512], b[512];
        if (entry->d_name[0] == '.') continue;
        snprintf(a, sizeof(a), "%s/%s", src, entry->d_name);
        snprintf(b, sizeof(b), "%s/%s", dst, entry->d_name);
        if (entry->d_type == DT_DIR) {
            mirror(a, b);
        } else {
            FILE* in = fopen(a, "rb");
            FILE* out = fopen(b, "wb");
            char buf[4096];
            size_t n;
            if (!in || !out) abort();
            while ((n = fread(buf, 1, sizeof(buf), in)) != 0) {
                if (fwrite(buf, 1, n, out) != n) abort();
            }
            if (ferror(in) || fclose(in) || fclose(out)) abort();
            // A snapshot must preserve the order of imported labels.
            struct stat st;
            if (stat(a, &st) || utime(b, &(struct utimbuf){ st.st_atime, st.st_mtime })) abort();
        }
    }
    closedir(dir);
}

int __real_syncfs(int);
int __wrap_syncfs(int fd)
{
    if (fault()) { errno = EIO; return -1; }
    int result = __real_syncfs(fd);
    if (armed && result == 0) {
        flushes++;
        if (snapshot) {
            erase(STABLE);
            mirror(LIVE, STABLE);
        }
    }
    crash();
    return result;
}

int __real_fsync(int);
int __wrap_fsync(int fd)
{
    struct stat st;
    if (fault()) { errno = EIO; return -1; }
    if (armed && fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
        directories++;
        if (no_dir_sync) { errno = EINVAL; return -1; }
    }
    int result = __real_fsync(fd);
    crash();
    return result;
}

static bool new_visible(void)
{
    FILE* f = fopen(LIVE "/Slot0001description.gsi", "rb");
    if (!f) return false;
    int first = fgetc(f);
    fclose(f);
    return first == 'n';
}

static void power_loss(bool keep_names, bool old, bool rollback)
{
    // Model an interrupted cross-directory rename: if live publication
    // started before pending hit the card the missing file is unrecoverable.
    bool middle = access(TXN "/pending", F_OK) == 0 && (rollback || access(TXN "/new.tfai", F_OK) != 0);
    if (!keep_names) {
        erase(LIVE);
        mirror(STABLE, LIVE);
        if (middle) unlink(LIVE "/Slot0001.tfai");
    } else if (access(TXN "/pending", F_OK) == 0
        && access(STABLE "/ce-save-transaction/old.tfaf", F_OK) != 0) {
        unlink(TXN "/old.tfaf");
    }
    bool pending = access(TXN "/pending", F_OK) == 0;
    CHECK(gamelib_slot_recover());
    CHECK(gamelib_slot_recover());
    bool replaced = access(LIVE "/Slot0001replacement.gsi", F_OK) == 0;
    if (old) {
        char name[64] = { 0 };
        CHECK(gamelib_save_name_resolve(slot_name, name, sizeof(name)));
        CHECK_STR(name, replaced ? "Slot0001replacement" : "Slot0001description");
        if (pending || replaced) CHECK(access(LIVE "/Slot0001another.gsi", F_OK) != 0);
    }
    if (replaced) {
        CHECK(access(LIVE "/Slot0001description.gsi", F_OK) != 0);
        check_text(LIVE "/Slot0001replacement.gsi", "new metadata");
        CHECK_INT(rename(LIVE "/Slot0001replacement.gsi", LIVE "/Slot0001description.gsi"), 0);
    }
    check_generation(!rollback && new_visible(), old);
}

TEST(power_cuts_lose_dirty_writes_during_commit_and_recovery)
{
    for (int kind = 0; kind < 5; kind++) {
        bool rollback = kind == 2;
        const char* label = kind >= 3 ? "replacement" : "description";
        bool old = kind != 0;
        if (rollback) leave_pending(); else begin(old);
        if (kind == 4) add_older_label();
        armed = snapshot = true;
        restoring_without_barrier = false;
        flushes = directories = 0;
        no_dir_sync = kind == 0;
        CHECK(rollback ? save_transaction_recover() : save_transaction_commit(slot_name, label));
        int limit = events;
        reset_faults();
        no_dir_sync = snapshot = false;
        CHECK(flushes >= 2 && flushes <= 4);
        CHECK(directories > 0);
        CHECK(!restoring_without_barrier);
        if (flushes) {
            power_loss(false, old, rollback);
            check_generation(!rollback, old);
        }
        end();
        for (int point = 1; point <= limit; point++) {
            if (rollback) leave_pending(); else begin(old);
            if (kind == 4) add_older_label();
            mirror(LIVE, STABLE);
            fflush(NULL);
            pid_t child = fork();
            if (child == 0) {
                armed = snapshot = true;
                kill_at = point;
                if (rollback) save_transaction_recover(); else save_transaction_commit(slot_name, label);
                _exit(98);
            }
            int status;
            CHECK(child > 0 && waitpid(child, &status, 0) == child
                && WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
            mirror(LIVE, REPO "/cut");
            power_loss(true, old, rollback);
            erase(LIVE);
            mirror(REPO "/cut", LIVE);
            power_loss(false, old, rollback);
            end();
        }
        printf("power cut: %s, %d I/O boundaries, two loss orders\n",
            kind == 4 ? "two labels" : kind == 3 ? "relabel" : rollback ? "rollback" : old ? "overwrite" : "first save", limit);
    }
}
#endif

TEST(changing_a_slot_label_never_leaves_two_metadata_files)
{
    char name[64];
    for (int interrupted = 0; interrupted <= 1; interrupted++) {
        begin(true);
        fail_publish = fail_restore = interrupted;
        CHECK(save_transaction_commit(slot_name, "replacement") == !interrupted);
        reset_faults();
        CHECK(gamelib_save_name_resolve(slot_name, name, sizeof(name)));
        CHECK_STR(name, interrupted ? "Slot0001description" : "Slot0001replacement");
        if (interrupted) check_generation(false, true);
        end();
    }
}

TEST(rollback_does_not_need_another_archive_worth_of_free_space)
{
    leave_pending();
    no_restore_space = true;
    CHECK(gamelib_slot_recover());
    check_generation(false, true);
    end();
}

#ifdef __linux__
TEST(lookup_errors_preserve_the_pending_generation)
{
    leave_pending();
    unreadable = "pending";
    CHECK(!save_transaction_recover());
    unreadable = NULL;
    CHECK(access(TXN "/old.tfai", F_OK) == 0);
    CHECK(access(TXN "/old.tfaf", F_OK) == 0);
    CHECK(save_transaction_recover());
    check_generation(false, true);
    end();

    begin(true);
    unreadable = "directory";
    CHECK(!save_transaction_commit(slot_name, "description"));
    unreadable = "Slot0001.tfai";
    CHECK(!save_transaction_commit(slot_name, "description"));
    CHECK(access(TXN "/pending", F_OK) != 0);
    unreadable = NULL;
    reset_faults();
    CHECK(save_transaction_recover());
    check_generation(false, true);
    end();
}
#endif

TEST(a_torn_marker_rename_with_both_names_still_recovers)
{
    leave_pending();
    // A non-journalled directory can retain the old entry as well as
    // the new one. Pending still has all its rollback files.
    CHECK(tig_file_copy(SAVE_TRANSACTION_DIR "\\pending", SAVE_TRANSACTION_DIR "\\settled"));
    CHECK(gamelib_slot_recover());
    check_generation(false, true);
    end();
}

TEST(overwriting_an_imported_slot_retires_every_old_valid_label)
{
    begin(true);
    add_older_label();
#ifndef _WIN32
    write_text(REPO "/Save/Slot0001bad:label.gsi", "leave alone");
#endif
    CHECK(save_transaction_commit(slot_name, "description"));
    CHECK(access(REPO "/Save/Slot0001another.gsi", F_OK) != 0);
#ifndef _WIN32
    check_text(REPO "/Save/Slot0001bad:label.gsi", "leave alone");
#endif
    check_generation(true, true);
    end();
}

TEST(a_new_save_never_takes_a_number_that_is_used)
{
    char name[9];

    // Slot0001 is there already.
    begin(true);
    CHECK(save_transaction_free_slot(name));
    CHECK_STR(name, "Slot0000");

    // Neither a save without a number nor a high one hides what's in between.
    write_text(REPO "/Save/SlotTest.gsi", "metadata");
    write_text(REPO "/Save/Slot9998Somewhere.gsi", "metadata");
    write_text(REPO "/Save/Slot0000Crash Site.gsi", "metadata");
    CHECK(save_transaction_free_slot(name));
    CHECK_STR(name, "Slot0002");

    // An archive that was left behind would be written over.
    write_text(REPO "/Save/Slot0002.tfaf", "archive");
    CHECK(save_transaction_free_slot(name));
    CHECK_STR(name, "Slot0003");
    end();
}

void test_save_slot_suite(void)
{
    RUN(a_new_save_never_takes_a_number_that_is_used);
#ifdef __linux__
    RUN(power_cuts_lose_dirty_writes_during_commit_and_recovery);
    RUN(lookup_errors_preserve_the_pending_generation);
#endif
    RUN(changing_a_slot_label_never_leaves_two_metadata_files);
    RUN(rollback_does_not_need_another_archive_worth_of_free_space);
    RUN(a_torn_marker_rename_with_both_names_still_recovers);
#ifdef __linux__
    RUN(a_new_label_is_later_than_all_others);
    RUN(a_restored_label_keeps_its_time);
#endif
    RUN(overwriting_an_imported_slot_retires_every_old_valid_label);
    RUN(clean_commit_preserves_slot_names_and_loadable_archives);
    RUN(exact_slot_resolution_uses_the_newest_label_within_the_requested_slot);
    RUN(a_deleted_save_is_gone_with_all_its_labels);
    RUN(partial_cleanup_never_rolls_back_a_committed_generation);
    RUN(failed_restore_retains_all_backups_and_blocks_readers);
    RUN(metadata_and_thumbnail_failures_do_not_touch_the_old_slot);
    RUN(every_commit_io_failure_recovers_a_whole_generation);
#ifndef _WIN32
    RUN(killing_the_real_commit_at_every_io_boundary_is_recoverable);
#else
    printf("save slot: not run on Windows - the kill cases need fork and SIGKILL\n");
#endif
    RUN(recovery_itself_survives_every_io_failure_and_interruption);
    RUN(sector_failures_retain_the_dirty_copy_for_retry);
    RUN(legacy_backups_and_corrupt_records_are_preserved_not_guessed_at);
    RUN(a_blocked_recovery_is_still_reportable_after_the_list_is_refused);
}
