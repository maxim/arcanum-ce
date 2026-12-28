// Flip, from xojltoh e94a41a3 (Arcanum Modern #186): examining a guard
// could count as killing him, permanently blocking the mayor's tax dialogue.
#include "game/blackroot.h"

#include <stdio.h>
#include <string.h>

#include "game/critter.h"
#include "game/gamelib.h"
#include "game/obj.h"
#include "game/obj_pool.h"
#include "game/script.h"

// The six mobiles with script 1018 in Arcanum1-024-fixed. Their permanent
// IDs survive both a save and the removal of a decayed body (mobile.des).
static const char* const guards[] = {
    "G_066F5793_5858_4B8F_8224_93749C152914",
    "G_3BC6454E_E793_4DA3_9B88_C3C1332C37CE",
    "G_6C3E00C6_FC8E_47A8_9324_00075BEB80F4",
    "G_A13473DB_9297_494F_8061_DD2C403CD2EB",
    "G_B90C5F2C_5F80_4F61_9EA8_DECE5873078C",
    "G_DE92AC0D_1BA2_47DF_B4E5_1319FDE6439D",
};

void blackroot_repair_guard(void)
{
    ObjectID id;
    if (strcmp(gamelib_current_module_name_get(), "Arcanum") != 0
        || !objid_id_from_str(&id, guards[0])) {
        return;
    }

    int64_t guard = obj_pool_perm_lookup(id);
    if (guard == OBJ_HANDLE_NULL || obj_field_int32_get(guard, OBJ_F_TYPE) != OBJ_TYPE_NPC
        || !objid_is_equal(obj_field_oid_get(guard, OBJ_F_PROTOTYPE_HANDLE), objid_create_a(17098))) {
        return;
    }

    Script examine;
    Script dying;
    obj_arrayfield_script_get(guard, OBJ_F_SCRIPTS_IDX, SAP_EXAMINE, &examine);
    obj_arrayfield_script_get(guard, OBJ_F_SCRIPTS_IDX, SAP_DYING, &dying);
    if (examine.num == 1018 && dying.num == 0) {
        obj_arrayfield_script_set(guard, OBJ_F_SCRIPTS_IDX, SAP_DYING, &examine);
        memset(&examine, 0, sizeof(examine));
        obj_arrayfield_script_set(guard, OBJ_F_SCRIPTS_IDX, SAP_EXAMINE, &examine);
    }
}

// Keep the original evaluator for everything except the final equality.
// As well as the four ordinary replies, low INT has its own route to 380.
bool blackroot_guard_reply(int script, int line, int target, const char* conditions, char* rest, size_t size)
{
    static const char test[] = "gv 1003 6";
    if (script != 1009 || conditions == NULL
        || !((target == 200 && (line == 10 || line == 32 || line == 479 || line == 499))
            || (target == 380 && line == 363))
        || strcmp(gamelib_current_module_name_get(), "Arcanum") != 0) {
        return false;
    }

    size_t length = strlen(conditions);
    if (length < sizeof(test) - 1) {
        return false;
    }
    size_t prefix = length - (sizeof(test) - 1);
    if (strcmp(conditions + prefix, test) != 0) {
        return false;
    }
    if (prefix != 0) {
        if (prefix < 2 || strncmp(conditions + prefix - 2, ", ", 2) != 0) {
            return false;
        }
        prefix -= 2;
    }
    if (prefix >= size) {
        return false;
    }
    memcpy(rest, conditions, prefix);
    rest[prefix] = '\0';
    return true;
}

bool blackroot_guards_dead(const char* save_path)
{
    ObjectID missing[SDL_arraysize(guards)];
    size_t count = 0;
    for (size_t i = 0; i < SDL_arraysize(guards); i++) {
        ObjectID id;
        if (!objid_id_from_str(&id, guards[i])) {
            return false;
        }
        int64_t guard = obj_pool_perm_lookup(id);
        if (guard == OBJ_HANDLE_NULL) {
            missing[count++] = id;
        } else if (obj_field_int32_get(guard, OBJ_F_TYPE) != OBJ_TYPE_NPC
            || (!(obj_field_int32_get(guard, OBJ_F_FLAGS) & OF_DESTROYED) && !critter_is_dead(guard))) {
            return false;
        }
    }
    if (count == 0) {
        return true;
    }

    // After a reload the pool no longer contains destroyed mobiles. Require
    // evidence for each missing guard, not just a lack of living guards.
    char path[TIG_MAX_PATH];
    if (save_path == NULL || *save_path == '\0'
        || snprintf(path, sizeof(path), "%s\\mobile.des", save_path) >= (int)sizeof(path)) {
        return false;
    }
    TigFile* stream = tig_file_fopen(path, "rb");
    if (stream == NULL) {
        return false;
    }
    ObjectID id;
    while (count > 0 && tig_file_fread(&id, sizeof(id), 1, stream) == 1) {
        for (size_t i = 0; i < count; i++) {
            if (objid_is_equal(id, missing[i])) {
                missing[i] = missing[--count];
                break;
            }
        }
    }
    tig_file_fclose(stream);
    return count == 0;
}
