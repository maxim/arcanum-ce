#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "game/save_transaction.h"

#include <errno.h>
#ifdef __linux__
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "tig/debug.h"
#include "tig/file.h"
#include "tig/strcase.h"

// CE: recover a four-file save after interruption. On Linux use
// Linux writeback barriers. One writer; do not run recovery concurrently
// with it. The live file layout and serialized game bytes stay unchanged.
//
// Maintainer/LLM invariants (read before changing the ordering):
//  1. No marker: only preparation (or an empty directory) can remain.
//  2. pending: all old bytes exist in immutable backups. ALWAYS roll back.
//  3. settled: either commit or rollback finished. ONLY clean up.
// The atomic pending -> settled rename is the decision point. Deleting a
// backup is NEVER a decision point. Backups are copied, not consumed during
// rollback, so a second interruption can repeat the whole restoration.
// Cleanup removes settled LAST. Failed restoration always retains pending.
#define PENDING SAVE_TRANSACTION_DIR "\\pending"
#define SETTLED SAVE_TRANSACTION_DIR "\\settled"
#define RECORD_TMP SAVE_TRANSACTION_DIR "\\record.tmp"
#define RESTORE_TMP SAVE_TRANSACTION_DIR "\\restore.tmp"

typedef struct SaveTransaction {
    uint32_t magic;
    uint32_t existed;
    char name[9];
    char metadata[TIG_MAX_PATH];
} SaveTransaction;

#define TRANSACTION_MAGIC 0x31545343u
#define RELABEL_MAGIC 0x32545343u
static const char* const extensions[] = { "tfai", "tfaf", "bmp", "gsi" };

// "Slot0012Shrouded Hills.gsi" is 12, "SlotTest.gsi" has no number.
#define SAVE_SLOT_COUNT 10000

static int slot_number(const char* path)
{
    int number = 0;
    int index;

    if (tig_strncasecmp(path, "Slot", 4) != 0) return -1;
    for (index = 4; index < 8; index++) {
        if (path[index] < '0' || path[index] > '9') return -1;
        number = number * 10 + path[index] - '0';
    }
    return number;
}

static bool component_valid(const char* value)
{
    const unsigned char* p = (const unsigned char*)value;
    for (; *p != 0; p++) {
        if (*p < 32 || strchr("\\/:*?\"<>|", *p) != NULL) {
            return false;
        }
    }
    return true;
}

static bool metadata_valid(const char* metadata, const char* slot)
{
    if (!memchr(metadata, 0, TIG_MAX_PATH)) return false;
    size_t length = strlen(metadata);
    return component_valid(metadata) && length >= 12 && length + 6 < TIG_MAX_PATH
        && (slot == NULL || tig_strncasecmp(metadata, slot, 8) == 0)
        && tig_strcasecmp(metadata + length - 4, ".gsi") == 0;
}

// The original can leave multiple descriptions for one archive.
// TIG lists files in name order, so slots are contiguous and the first
// name wins equal timestamps. Keep non-metadata files for the importer.
void save_transaction_select_labels(TigFileList* list)
{
    TigFileInfo* best = NULL;
    unsigned int count = 0;
    for (unsigned int i = 0; i < list->count; i++) {
        TigFileInfo* entry = &list->entries[i];
        const char* ext = strrchr(entry->path, '.');
        if (ext && tig_strcasecmp(ext, ".gsi") == 0) {
            if ((entry->attributes & TIG_FILE_ATTRIBUTE_SUBDIR)
                || !metadata_valid(entry->path, NULL)) continue;
            if (best && tig_strncasecmp(best->path, entry->path, 8) == 0) {
                if (entry->modify_time > best->modify_time) *best = *entry;
                continue;
            }
            best = &list->entries[count];
        }
        list->entries[count++] = *entry;
    }
    list->count = count;
}

static void find_previous_label(SaveTransaction* record, char* previous)
{
    TigFileList list;
    char pattern[TIG_MAX_PATH];
    snprintf(pattern, sizeof(pattern), "save\\%s*.gsi", record->name);
    tig_file_list_create(&list, pattern);
    save_transaction_select_labels(&list);
    if (list.count && tig_strcasecmp(list.entries[0].path, record->metadata) != 0) {
        record->magic = RELABEL_MAGIC;
        strcpy(previous, list.entries[0].path);
    }
    tig_file_list_destroy(&list);
}

static bool record_valid(const SaveTransaction* record, const char* previous)
{
    return record->existed <= 15 && record->name[8] == 0 && strlen(record->name) == 8
        && component_valid(record->name) && metadata_valid(record->metadata, record->name)
        && (record->magic == TRANSACTION_MAGIC
            || (record->magic == RELABEL_MAGIC && metadata_valid(previous, record->name)));
}

static void metadata_path(const char* label, char* path)
{
    // record_valid/commit bound the basename before any path is used.
    strcpy(path, "save\\");
    strcat(path, label);
}

static void live_path(const SaveTransaction* record, int index, char* path)
{
    if (index == 3) {
        metadata_path(record->metadata, path);
    } else {
        snprintf(path, TIG_MAX_PATH, "save\\%s.%s", record->name, extensions[index]);
    }
}

static void backup_path(int index, char* path)
{
    snprintf(path, TIG_MAX_PATH, SAVE_TRANSACTION_DIR "\\old.%s", extensions[index]);
}

// TIG also reports a failed directory read or stat as "not found".
// Before treating a miss as permission to discard a backup, confirm it in
// the actual save directory. A name TIG couldn't read is not a safe miss.
typedef enum { LOOKUP_FAILED, ABSENT, PRESENT } Presence;

static Presence lookup(const char* path)
{
    if (tig_file_exists(path, NULL)) return PRESENT;
#ifdef __linux__
    const char* name = strrchr(path, '\\') + 1;
    const char* parent = name == path + strlen("save\\") ? "save" : SAVE_TRANSACTION_DIR;
    char directory[TIG_MAX_PATH];
    if (!tig_file_extract(parent, directory)) return LOOKUP_FAILED;
    DIR* dir = opendir(directory);
    if (!dir) return LOOKUP_FAILED;
    struct dirent* entry;
    do {
        errno = 0;
        entry = readdir(dir);
    } while (entry && tig_strcasecmp(entry->d_name, name) != 0);
    bool missing = !entry && !errno;
    if (closedir(dir) || !missing) return LOOKUP_FAILED;
#endif
    return ABSENT;
}

static bool remove_if_present(const char* path)
{
    Presence found = lookup(path);
    return found == ABSENT || (found == PRESENT && tig_file_remove(path) == 0);
}

// The lowest number that no file uses. A leftover archive counts too, and
// so does a name we can't read: a new save must never replace anything.
bool save_transaction_free_slot(char name[9])
{
    static bool used[SAVE_SLOT_COUNT];
    char path[TIG_MAX_PATH];
    TigFileList list;
    int slot;
    int index;

    memset(used, 0, sizeof(used));
    tig_file_list_create(&list, "save\\slot*.*");
    for (unsigned int i = 0; i < list.count; i++) {
        slot = slot_number(list.entries[i].path);
        if (slot >= 0) used[slot] = true;
    }
    tig_file_list_destroy(&list);

    for (slot = 0; slot < SAVE_SLOT_COUNT; slot++) {
        if (used[slot]) continue;

        // The list is also empty if the folder couldn't be read.
        snprintf(name, 9, "Slot%04d", slot);
        for (index = 0; index < 3; index++) {
            snprintf(path, sizeof(path), "save\\%s.%s", name, extensions[index]);
            if (lookup(path) != ABSENT) break;
        }
        if (index == 3) return true;
        if (lookup(path) == LOOKUP_FAILED) return false;
    }
    return false;
}

// During a journaled overwrite the old label is backed up for rollback.
static bool remove_other_labels(const SaveTransaction* record, const char* keep)
{
    TigFileList list;
    char path[TIG_MAX_PATH];
    snprintf(path, sizeof(path), "save\\%s*.gsi", record->name);
    tig_file_list_create(&list, path);
    bool ok = true;
    for (unsigned int i = 0; i < list.count; i++) {
        const TigFileInfo* entry = &list.entries[i];
        if ((entry->attributes & TIG_FILE_ATTRIBUTE_SUBDIR)
            || !metadata_valid(entry->path, record->name)
            || tig_strcasecmp(entry->path, keep) == 0) continue;
        metadata_path(entry->path, path);
        if (!remove_if_present(path)) ok = false;
    }
    tig_file_list_destroy(&list);
    return ok;
}

// Last Save compares label times. Try to stay one FAT timestamp step ahead
// even if the clock went back. A failed timestamp change doesn't fail the save.
#define LABEL_STEP 2

static bool set_time(const char* path, time_t seconds)
{
#ifdef __linux__
    char native[TIG_MAX_PATH];
    struct timespec times[2] = { { .tv_sec = seconds }, { .tv_sec = seconds } };
    if (tig_file_extract(path, native) && utimensat(AT_FDCWD, native, times, 0) == 0) return true;
#endif
    tig_debug_printf("save transaction: cannot set the time of %s\n", path);
    return false;
}

static void put_last(const char* staged_label)
{
    TigFileInfo staged;
    TigFileList list;
    time_t newest = 0;
    tig_file_list_create(&list, "save\\slot*.gsi");
    for (unsigned int i = 0; i < list.count; i++) {
        if (list.entries[i].modify_time > newest) newest = list.entries[i].modify_time;
    }
    tig_file_list_destroy(&list);
    if (newest != 0 && tig_file_exists(staged_label, &staged) && staged.modify_time < newest + LABEL_STEP) {
        set_time(staged_label, newest + LABEL_STEP);
    }
}

// Try to preserve the original timestamp when copying a label.
static void keep_time(const char* src, const char* dst)
{
    TigFileInfo info;
    if (tig_file_exists(src, &info)) set_time(dst, info.modify_time);
}

// tig_file_copy's contract does not check both buffered closes. Recovery must
// never replace a live file with a copy whose final flush failed.
static bool checked_copy(const char* src, const char* dst)
{
    TigFile* input = tig_file_fopen(src, "rb");
    TigFile* output;
    char buffer[16384];
    size_t count;
    bool ok = true;
    if (input == NULL) {
        return false;
    }
    output = tig_file_fopen(dst, "wb");
    if (output == NULL) {
        int error = errno;
        tig_file_fclose(input);
        errno = error;
        return false;
    }
    while ((count = tig_file_fread(buffer, 1, sizeof(buffer), input)) != 0) {
        if (tig_file_fwrite(buffer, 1, count, output) != count) {
            ok = false;
            break;
        }
    }
    if (tig_file_ferror(input)) {
        ok = false;
    }
    if (tig_file_fclose(input) != 0) {
        ok = false;
    }
    if (tig_file_fclose(output) != 0) {
        ok = false;
    }
    if (ok) keep_time(src, dst);
    return ok;
}

// FAT/exFAT also have allocation tables and directory chains. On
// Linux 5.10 syncfs groups every closed file and both sides of the rename,
// including a newly created SaveCE directory, and reports writeback errors.
// fsync the decision file/directory for the device flush. Some drivers
// reject directory fsync; only then rely on the completed filesystem sync.
static bool save_barrier(const char* path, bool directory)
{
#ifdef __linux__
    char native[TIG_MAX_PATH];
    if (!tig_file_extract(path, native)) return false;
    int fd = open(native, O_RDONLY | O_CLOEXEC | (directory ? O_DIRECTORY : 0));
    if (fd < 0) return false;
    bool ok = syncfs(fd) == 0;
    if (ok && fsync(fd) != 0) {
        ok = directory && (errno == EINVAL || errno == EOPNOTSUPP);
    }
    if (close(fd) != 0) ok = false;
    if (!ok) tig_debug_printf("save transaction: cannot sync %s\n", path);
    return ok;
#else
    (void)path;
    (void)directory;
    return true;
#endif
}

static bool cleanup(void)
{
    char path[TIG_MAX_PATH];
    int index;
    bool ok = true;
    // Enumerating a directory can itself fail. Use the protocol's fixed file
    // set so a failed listing can never trick us into deleting settled first.
    for (index = 0; index < 4; index++) {
        backup_path(index, path);
        if (!remove_if_present(path)) {
            ok = false;
        }
        snprintf(path, sizeof(path), SAVE_TRANSACTION_STAGE ".%s", extensions[index]);
        if (!remove_if_present(path)) {
            ok = false;
        }
    }
    if (!remove_if_present(SAVE_TRANSACTION_STAGE ".tfai.tmp")) ok = false;
    if (!remove_if_present(SAVE_TRANSACTION_STAGE ".tfaf.tmp")) ok = false;
    if (!remove_if_present(RECORD_TMP)) ok = false;
    if (!remove_if_present(RESTORE_TMP)) ok = false;
    if (!ok || !remove_if_present(SETTLED)) {
        return false;
    }
    return remove_if_present(SAVE_TRANSACTION_DIR);
}

bool save_transaction_recover(void)
{
    SaveTransaction record;
    char previous[TIG_MAX_PATH] = { 0 };
    TigFile* stream;
    char live[TIG_MAX_PATH];
    char backup[TIG_MAX_PATH];
    int index;
    bool ok;

    // The previous R2 implementation left no commitment evidence. A surviving
    // .bak might be old data after a SUCCESSFUL save. Preserve it for manual
    // inspection; never silently import that ambiguous generation.
    for (index = 0; index < 2; index++) {
        TigFileList list;
        snprintf(live, sizeof(live), "save\\*.%s.bak", extensions[index]);
        tig_file_list_create(&list, live);
        ok = list.count == 0;
        tig_file_list_destroy(&list);
        if (!ok) {
            tig_debug_printf("save recovery: ambiguous legacy archive .bak files; preserve and inspect Save before retrying\n");
            return false;
        }
    }

    Presence directory = lookup(SAVE_TRANSACTION_DIR);
    if (directory != PRESENT) return directory == ABSENT;
    Presence pending = lookup(PENDING);
    if (pending == LOOKUP_FAILED) return false;
    if (pending == PRESENT) {
        // A cut during a FAT rename can leave both names. Pending
        // takes precedence; keep both until restoration has been synced.
        stream = tig_file_fopen(PENDING, "rb");
        if (stream == NULL) {
            return false;
        }
        ok = tig_file_fread(&record, sizeof(record), 1, stream) == 1;
        if (ok && record.magic == RELABEL_MAGIC) {
            ok = tig_file_fread(previous, sizeof(previous), 1, stream) == 1
                && tig_file_filelength(stream) == sizeof(record) + sizeof(previous);
        } else if (tig_file_filelength(stream) != sizeof(record)) {
            ok = false;
        }
        if (tig_file_fclose(stream) != 0) {
            ok = false;
        }
        if (!ok || !record_valid(&record, previous)) {
            tig_debug_printf("save recovery: invalid transaction record; retained for inspection\n");
            return false;
        }
        // A process can die just after publishing pending but before
        // syncing it. Don't start a second set of writes until it sticks.
        if (!save_barrier(SAVE_TRANSACTION_DIR, true)) return false;
        // Older journals may not have backed up a differently named label.
        if ((record.existed & (1u << 3)) != 0
            && !remove_other_labels(&record, previous[0] ? previous : record.metadata)) return false;
        for (index = 0; index < 4; index++) {
            live_path(&record, index, live);
            if (index == 3 && previous[0]) {
                if (!remove_if_present(live)) return false;
                metadata_path(previous, live);
            }
            backup_path(index, backup);
            if ((record.existed & (1u << index)) != 0) {
                errno = 0;
                if (!checked_copy(backup, RESTORE_TMP)) {
                    // On a full card reuse the live file's space. A second
                    // cut is safe: pending and its backups are immutable.
                    if (errno != ENOSPC || !remove_if_present(RESTORE_TMP)
                        || !checked_copy(backup, live)) return false;
                } else if (tig_file_rename(RESTORE_TMP, live) != 0) {
                    return false;
                }
            } else if (!remove_if_present(live)) {
                return false;
            }
        }
        // Rollback is complete. Cleanup may now discard backups without
        // making another recovery attempt depend on any of them.
        if (!save_barrier("save", true) || tig_file_rename(PENDING, SETTLED) != 0) {
            return false;
        }
    }
    // Even a previous failed final sync must be retried before deleting backups.
    Presence settled = lookup(SETTLED);
    if (settled == LOOKUP_FAILED || (settled == PRESENT && !save_barrier(SAVE_TRANSACTION_DIR, true))) return false;
    return cleanup();
}

// Delete the selected label last. If an earlier removal fails, the
// selected label and archive are still available.
bool save_transaction_delete(const char* label)
{
    SaveTransaction record = { 0 };
    char keep[TIG_MAX_PATH];
    char path[TIG_MAX_PATH];
    int index;

    if (strlen(label) < 8 || snprintf(keep, sizeof(keep), "%s.gsi", label) >= (int)sizeof(keep)
        || !metadata_valid(keep, NULL)) return false;
    memcpy(record.name, label, 8);

    metadata_path(keep, path);
    if (!remove_other_labels(&record, keep) || !remove_if_present(path)) return false;

    for (index = 0; index < 3; index++) {
        live_path(&record, index, path);
        if (!remove_if_present(path)) tig_debug_printf("save delete: %s stays behind\n", path);
    }
    return true;
}

bool save_transaction_begin(void)
{
    char directory[TIG_MAX_PATH];
    char path[TIG_MAX_PATH];
    int length;
    // Resolve the existing parent through the repository before mkdir: its
    // case-folding shim otherwise sees the working directory, not the repo.
    if (!save_transaction_recover() || !tig_file_extract("save", directory)) {
        return false;
    }
    length = snprintf(path, sizeof(path), "%s/ce-save-transaction", directory);
    return length > 0 && (size_t)length < sizeof(path) && tig_file_mkdir(path);
}

bool save_transaction_commit(const char* name, const char* description)
{
    SaveTransaction record = { 0 };
    char previous[TIG_MAX_PATH] = { 0 };
    char live[TIG_MAX_PATH];
    char backup[TIG_MAX_PATH];
    char staged[TIG_MAX_PATH];
    TigFile* stream;
    int index;
    bool ok;

    if (strlen(name) != 8 || !component_valid(name) || !component_valid(description)
        || strlen(name) + strlen(description) + 10 >= TIG_MAX_PATH
        || lookup(PENDING) != ABSENT || lookup(SETTLED) != ABSENT) {
        return false;
    }
    record.magic = TRANSACTION_MAGIC;
    strcpy(record.name, name);
    snprintf(record.metadata, sizeof(record.metadata), "%s%s.gsi", name, description);
    find_previous_label(&record, previous);
    for (index = 0; index < 4; index++) {
        snprintf(staged, sizeof(staged), SAVE_TRANSACTION_STAGE ".%s", extensions[index]);
        if (!tig_file_exists(staged, NULL)) {
            return false;
        }
        live_path(&record, index, live);
        if (index == 3 && previous[0]) metadata_path(previous, live);
        backup_path(index, backup);
        Presence found = lookup(live);
        if (found == LOOKUP_FAILED) return false;
        if (found == PRESENT) {
            record.existed |= 1u << index;
            if (!checked_copy(live, backup)) {
                return false;
            }
        }
    }
    put_last(SAVE_TRANSACTION_STAGE ".gsi");
    stream = tig_file_fopen(RECORD_TMP, "wb");
    if (stream == NULL) {
        return false;
    }
    ok = tig_file_fwrite(&record, sizeof(record), 1, stream) == 1;
    if (ok && previous[0]) ok = tig_file_fwrite(previous, sizeof(previous), 1, stream) == 1;
    if (tig_file_fclose(stream) != 0) {
        ok = false;
    }
    // A premature pending entry must never refer to partial backups. Once
    // live files can change, even the oldest on-card view must have pending.
    if (!ok || !save_barrier(RECORD_TMP, false)
        || tig_file_rename(RECORD_TMP, PENDING) != 0
        || !save_barrier(SAVE_TRANSACTION_DIR, true)) {
        return false;
    }

    for (index = 0; index < 4; index++) {
        live_path(&record, index, live);
        snprintf(staged, sizeof(staged), SAVE_TRANSACTION_STAGE ".%s", extensions[index]);
        if (tig_file_rename(staged, live) != 0) {
            save_transaction_recover();
            return false;
        }
    }
    // Only retire pending after the whole live generation is durable.
    if (!remove_other_labels(&record, record.metadata)
        || !save_barrier("save", true) || tig_file_rename(PENDING, SETTLED) != 0) {
        save_transaction_recover();
        return false;
    }
    // A failure here leaves the complete new slot and all recovery evidence.
    if (!save_barrier(SAVE_TRANSACTION_DIR, true)) return false;
    // Success is already committed. Failed cleanup is retried on the next
    // save/list/load, and MUST NOT turn a committed generation into rollback.
    if (!cleanup()) {
        tig_debug_printf("save transaction: committed; cleanup deferred\n");
    }
    return true;
}
