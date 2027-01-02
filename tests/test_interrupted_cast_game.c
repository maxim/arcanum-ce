// Run in a disposable, freshly staged stock or UAP game directory:
//   arcanum-cast-test -newgame:3 -deterministic=123 -nosound
// Drive the normal frame loop at the replay input point. No spell, goal,
// combat or AI functions are wrapped, and the test exits without saving.
#include <stdio.h>
#include <stdlib.h>

#include "game/ai.h"
#include "game/anim.h"
#include "game/anim_private.h"
#include "game/critter.h"
#include "game/descriptions.h"
#include "game/feature.h"
#include "game/magictech.h"
#include "game/player.h"
#include "game/proto.h"
#include "game/spell.h"
#include "ui/dialog_ui.h"
#include "ui/skill_ui.h"
#include "ui/spell_ui.h"

enum { PROWL_BUTTON = 0,
    FRAME_LIMIT = 180 };

static int frame;
static int64_t pc;
static int64_t virgil;
static int64_t patient;
static int wounded_hp;
static int heal_cost;
static int buff_cost;

#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            fprintf(stderr, "Cast test, frame %d: %s\n", frame, #expr); \
            exit(EXIT_FAILURE);                                         \
        }                                                               \
    } while (0)

static AnimRunInfo* cast_goal(int64_t caster)
{
    AnimID id;
    AnimRunInfo* run;

    if (!anim_is_current_goal_type(caster, AG_THROW_SPELL, &id)) {
        return NULL;
    }
    CHECK(anim_id_to_run_info(&id, &run));
    return run;
}

static void ask_for_heal(int64_t target)
{
    ai_process(virgil);
    CHECK(cast_goal(virgil) != NULL);
    CHECK(magictech_is_under_influence_of(target, SPELL_MINOR_HEALING));
}

static void start_healing(void)
{
    const DialogState* opening = dialog_ui_local_state();
    CHECK(opening != NULL);
    pc = player_get_local_pc_obj();
    virgil = opening->npc_obj;
    dialog_ui_end_dialog(pc, 0);
    CHECK(critter_follow(virgil, pc, false));
    // Only the decisions requested by the test, not periodic retries.
    ai_timeevent_clear(virgil);
    heal_cost = magictech_spell_fatigue_cost(virgil, SPELL_MINOR_HEALING);
    CHECK(heal_cost > 0);
    object_hp_damage_set(pc, object_hp_max(pc) * 3 / 4);
    wounded_hp = object_hp_current(pc);

    ask_for_heal(pc);
    anim_goal_interrupt_all_for_tb_combat();
    CHECK(cast_goal(virgil) == NULL);
    CHECK(!magictech_is_under_influence_of(pc, SPELL_MINOR_HEALING));
    CHECK(critter_fatigue_damage_get(virgil) == 0);
    ask_for_heal(pc);
}

static void change_patient(void)
{
    // Prowling now cancels the attempt through the normal cleanup entry.
    skill_ui_begin(pc, PROWL_BUTTON);
    CHECK(cast_goal(virgil) == NULL);
    CHECK(object_hp_current(pc) == wounded_hp);
    CHECK(!magictech_is_under_influence_of(pc, SPELL_MINOR_HEALING));
    skill_ui_begin(pc, PROWL_BUTTON);
    CHECK(critter_fatigue_damage_get(virgil) == heal_cost);
    object_hp_damage_set(pc, 0);
    int64_t adjacent = obj_field_int64_get(pc, OBJ_F_LOCATION) + 1;
    CHECK(object_create(proto_get_by_description(BP_BASIC_MALE_NPC), adjacent, &patient));
    CHECK(critter_follow(patient, pc, true));
    object_hp_damage_set(patient, object_hp_max(patient) * 3 / 4);
    ask_for_heal(patient);
}

static void cast_on_self(int spell)
{
    TargetDescriptor self;

    CHECK(spell_add(pc, spell, true));
    CHECK(spell_ui_activate(pc, spell) == SPELL_UI_ACTIVATE_OK);
    target_descriptor_set_obj(&self, pc);
    spell_ui_apply(&self);
    spell_ui_cancel();
}

static void reuse_slot(AnimRunInfo* attempt)
{
    int slot = attempt->cur_stack_data->params[AGDATA_SPELL_DATA].data;
    CHECK(slot != -1);
    critter_kill(patient);
    CHECK(critter_is_dead(patient));
    // An attempt, unlike a canceled throw, still costs the healer fatigue.
    CHECK(critter_fatigue_damage_get(virgil) == 2 * heal_cost);
    CHECK(cast_goal(virgil) == attempt);
    CHECK(attempt->cur_stack_data->params[AGDATA_SPELL_DATA].data == -1);

    cast_on_self(SPELL_AGILITY_OF_FIRE);
    CHECK(cast_goal(pc) != NULL);
    CHECK(cast_goal(pc)->cur_stack_data->params[AGDATA_SPELL_DATA].data == slot);
    buff_cost = magictech_spell_fatigue_cost(pc, SPELL_AGILITY_OF_FIRE);
    CHECK(buff_cost > 0);
    object_hp_damage_set(pc, object_hp_max(pc) / 2);
    cast_on_self(SPELL_MINOR_HEALING);
    CHECK(magictech_is_under_influence_of(pc, SPELL_MINOR_HEALING));
}

void __wrap_replay_ui_tick(void)
{
    static enum { START,
        HEAL,
        ATTEMPT,
        BUFF } phase;
    AnimRunInfo* run;

    frame++;
    CHECK(frame < FRAME_LIMIT);
    switch (phase) {
    case START:
        feature_override(FEATURE_INTERRUPTED_CASTS_END, true);
        start_healing();
        phase = HEAL;
        break;
    case HEAL:
        run = cast_goal(virgil);
        CHECK(run != NULL);
        if (run->cur_stack_data->type == AG_ATTEMPT_SPELL) {
            change_patient();
            phase = ATTEMPT;
        }
        break;
    case ATTEMPT:
        run = cast_goal(virgil);
        CHECK(run != NULL);
        if (run->cur_stack_data->type == AG_ATTEMPT_SPELL) {
            reuse_slot(run);
            phase = BUFF;
        }
        break;
    case BUFF:
        run = cast_goal(pc);
        CHECK(run != NULL);
        // Wait for the player's own release, not the old healer's animation.
        if ((run->flags & 0x08) != 0) {
            CHECK(critter_fatigue_damage_get(pc) == buff_cost);
            CHECK(run->current_goal == 1);
            CHECK(run->goals[0].type == AG_THROW_SPELL);
            skill_ui_begin(pc, PROWL_BUTTON);
            CHECK(cast_goal(pc) == NULL);
            CHECK(spell_ui_maintain_has(0));
            CHECK(magictech_is_under_influence_of(pc, SPELL_AGILITY_OF_FIRE));
            CHECK(!magictech_is_under_influence_of(pc, SPELL_MINOR_HEALING));
            CHECK(critter_fatigue_damage_get(pc) == buff_cost);
            fprintf(stderr, "Cast test passed at frame %d\n", frame);
            exit(EXIT_SUCCESS);
        }
        break;
    }
}
