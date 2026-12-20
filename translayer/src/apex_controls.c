#include "apex_controls.h"
#include <stddef.h>
#include <string.h>

#define B(btn, act) { (btn), (act) }
#define APEX_KNOWN_BUTTONS ( \
    APEX_PAD_UP | APEX_PAD_DOWN | APEX_PAD_LEFT | APEX_PAD_RIGHT | \
    APEX_PAD_CROSS | APEX_PAD_CIRCLE | APEX_PAD_SQUARE | APEX_PAD_TRIANGLE | \
    APEX_PAD_L1 | APEX_PAD_R1 | APEX_PAD_L2 | APEX_PAD_R2 | \
    APEX_PAD_L3 | APEX_PAD_R3 | APEX_PAD_OPTIONS)
#define APEX_KNOWN_ACTIONS ( \
    APEX_ACT_MOVE | APEX_ACT_LOOK | APEX_ACT_JUMP | APEX_ACT_CONFIRM | \
    APEX_ACT_MELEE | APEX_ACT_CROUCH | APEX_ACT_BACK | APEX_ACT_INTERACT | \
    APEX_ACT_ENTER_VEHICLE | APEX_ACT_EXIT_VEHICLE | APEX_ACT_WEAPON_WHEEL | \
    APEX_ACT_AIM | APEX_ACT_BRAKE | APEX_ACT_COVER | APEX_ACT_FIRE | \
    APEX_ACT_ACCELERATE | APEX_ACT_SPRINT | APEX_ACT_LOCK_ON | APEX_ACT_RELOAD | \
    APEX_ACT_SWITCH_WEAPON | APEX_ACT_HANDBRAKE | APEX_ACT_CAMERA | \
    APEX_ACT_HORN | APEX_ACT_PAUSE | APEX_ACT_DPAD_UP | APEX_ACT_DPAD_DOWN | \
    APEX_ACT_DPAD_LEFT | APEX_ACT_DPAD_RIGHT)
#define APEX_TRIGGER_THRESHOLD 16u

static const ApexControlProfile gta5 = {
    APEX_CONTROL_PROFILE_VERSION, "GTA V PS4",
    {
        { B(APEX_PAD_CROSS,APEX_ACT_JUMP), B(APEX_PAD_SQUARE,APEX_ACT_MELEE),
          B(APEX_PAD_CIRCLE,APEX_ACT_CROUCH|APEX_ACT_BACK), B(APEX_PAD_TRIANGLE,APEX_ACT_ENTER_VEHICLE|APEX_ACT_INTERACT),
          B(APEX_PAD_L1,APEX_ACT_WEAPON_WHEEL), B(APEX_PAD_L2,APEX_ACT_AIM),
          B(APEX_PAD_R1,APEX_ACT_COVER), B(APEX_PAD_R2,APEX_ACT_FIRE),
          B(APEX_PAD_L3,APEX_ACT_SPRINT), B(APEX_PAD_R3,APEX_ACT_LOCK_ON),
          B(APEX_PAD_UP,APEX_ACT_DPAD_UP), B(APEX_PAD_DOWN,APEX_ACT_DPAD_DOWN),
          B(APEX_PAD_LEFT,APEX_ACT_DPAD_LEFT), B(APEX_PAD_RIGHT,APEX_ACT_DPAD_RIGHT),
          B(APEX_PAD_OPTIONS,APEX_ACT_PAUSE) },
        { B(APEX_PAD_CROSS,APEX_ACT_HANDBRAKE), B(APEX_PAD_SQUARE,APEX_ACT_SWITCH_WEAPON),
          B(APEX_PAD_CIRCLE,APEX_ACT_BACK), B(APEX_PAD_TRIANGLE,APEX_ACT_EXIT_VEHICLE),
          B(APEX_PAD_L1,APEX_ACT_WEAPON_WHEEL), B(APEX_PAD_L2,APEX_ACT_BRAKE),
          B(APEX_PAD_R1,APEX_ACT_LOOK), B(APEX_PAD_R2,APEX_ACT_ACCELERATE),
          B(APEX_PAD_L3,APEX_ACT_HORN), B(APEX_PAD_R3,APEX_ACT_CAMERA),
          B(APEX_PAD_UP,APEX_ACT_DPAD_UP), B(APEX_PAD_DOWN,APEX_ACT_DPAD_DOWN),
          B(APEX_PAD_LEFT,APEX_ACT_DPAD_LEFT), B(APEX_PAD_RIGHT,APEX_ACT_DPAD_RIGHT),
          B(APEX_PAD_OPTIONS,APEX_ACT_PAUSE) },
        { B(APEX_PAD_CROSS,APEX_ACT_CONFIRM), B(APEX_PAD_CIRCLE,APEX_ACT_BACK),
          B(APEX_PAD_SQUARE,APEX_ACT_SWITCH_WEAPON), B(APEX_PAD_TRIANGLE,APEX_ACT_INTERACT),
          B(APEX_PAD_UP,APEX_ACT_DPAD_UP), B(APEX_PAD_DOWN,APEX_ACT_DPAD_DOWN),
          B(APEX_PAD_LEFT,APEX_ACT_DPAD_LEFT), B(APEX_PAD_RIGHT,APEX_ACT_DPAD_RIGHT),
          B(APEX_PAD_OPTIONS,APEX_ACT_PAUSE) },
        { B(APEX_PAD_CROSS,APEX_ACT_JUMP), B(APEX_PAD_SQUARE,APEX_ACT_RELOAD),
          B(APEX_PAD_CIRCLE,APEX_ACT_MELEE), B(APEX_PAD_TRIANGLE,APEX_ACT_SWITCH_WEAPON),
          B(APEX_PAD_L1,APEX_ACT_WEAPON_WHEEL), B(APEX_PAD_L2,APEX_ACT_AIM),
          B(APEX_PAD_R1,APEX_ACT_COVER), B(APEX_PAD_R2,APEX_ACT_FIRE),
          B(APEX_PAD_L3,APEX_ACT_SPRINT), B(APEX_PAD_R3,APEX_ACT_LOCK_ON),
          B(APEX_PAD_UP,APEX_ACT_DPAD_UP), B(APEX_PAD_DOWN,APEX_ACT_DPAD_DOWN),
          B(APEX_PAD_LEFT,APEX_ACT_DPAD_LEFT), B(APEX_PAD_RIGHT,APEX_ACT_DPAD_RIGHT),
          B(APEX_PAD_OPTIONS,APEX_ACT_PAUSE) }
    },
    {15,15,9,15}
};
#undef B

const ApexControlProfile *apex_gta5_control_profile(void) {
    return &gta5;
}

static uint64_t required_actions_for_context(unsigned context) {
    switch (context) {
        case APEX_CONTEXT_ON_FOOT:
            return APEX_ACT_JUMP | APEX_ACT_CROUCH | APEX_ACT_BACK |
                   APEX_ACT_ENTER_VEHICLE | APEX_ACT_INTERACT |
                   APEX_ACT_AIM | APEX_ACT_FIRE | APEX_ACT_SPRINT |
                   APEX_ACT_LOCK_ON;
        case APEX_CONTEXT_VEHICLE:
            return APEX_ACT_HANDBRAKE | APEX_ACT_EXIT_VEHICLE |
                   APEX_ACT_BRAKE | APEX_ACT_ACCELERATE |
                   APEX_ACT_LOOK | APEX_ACT_HORN | APEX_ACT_CAMERA;
        case APEX_CONTEXT_MENU:
            return APEX_ACT_CONFIRM | APEX_ACT_BACK;
        case APEX_CONTEXT_COMBAT:
            return APEX_ACT_JUMP | APEX_ACT_RELOAD | APEX_ACT_MELEE |
                   APEX_ACT_SWITCH_WEAPON | APEX_ACT_AIM |
                   APEX_ACT_COVER | APEX_ACT_FIRE;
        default:
            return UINT64_MAX;
    }
}

int apex_control_profile_validate(const ApexControlProfile *p) {
    unsigned c, i;
    const uint64_t common = APEX_ACT_PAUSE | APEX_ACT_DPAD_UP | APEX_ACT_DPAD_DOWN |
                            APEX_ACT_DPAD_LEFT | APEX_ACT_DPAD_RIGHT;

    if (!p || p->version != APEX_CONTROL_PROFILE_VERSION ||
        !p->name || p->name[0] == '\0') {
        return 0;
    }

    for (c = 0; c < APEX_CONTEXT_COUNT; ++c) {
        uint32_t seen_buttons = 0;
        uint64_t seen_actions = 0;
        uint64_t required = required_actions_for_context(c);

        if (p->binding_count[c] == 0 || p->binding_count[c] > 16) {
            return 0;
        }

        for (i = 0; i < p->binding_count[c]; ++i) {
            const ApexButtonBinding *b = &p->bindings[c][i];

            if (b->button == 0 ||
                (b->button & (b->button - UINT32_C(1))) != 0 ||
                (b->button & ~APEX_KNOWN_BUTTONS) != 0 ||
                b->action == 0 ||
                (b->action & ~APEX_KNOWN_ACTIONS) != 0) {
                return 0;
            }

            if ((seen_buttons & b->button) != 0) {
                return 0;
            }
            if ((seen_actions & b->action) != 0) {
                return 0;
            }

            seen_buttons |= b->button;
            seen_actions |= b->action;
        }

        if ((seen_actions & common) != common ||
            (seen_actions & required) != required) {
            return 0;
        }
    }

    return 1;
}

int apex_control_map(const ApexControlProfile *p, ApexControlContext c,
                     const ApexPadState *pad, ApexGameInput *out) {
    unsigned i;

    if (!out) return -1;
    memset(out, 0, sizeof(*out));

    if (!p || !pad || (int)c < 0 || c >= APEX_CONTEXT_COUNT ||
        !apex_control_profile_validate(p)) {
        return -1;
    }

    for (i = 0; i < p->binding_count[c]; ++i) {
        const ApexButtonBinding *binding = &p->bindings[c][i];

        if ((pad->buttons & binding->button) != 0) {
            out->actions |= binding->action;
        }

        /* L2/R2 are analog on DualShock 4. Preserve their byte values and
           also emit the context-specific action once the trigger is pressed. */
        if (binding->button == APEX_PAD_L2 &&
            pad->left_trigger >= APEX_TRIGGER_THRESHOLD) {
            out->actions |= binding->action;
        } else if (binding->button == APEX_PAD_R2 &&
                   pad->right_trigger >= APEX_TRIGGER_THRESHOLD) {
            out->actions |= binding->action;
        }
    }

    out->move_x = pad->left_x;
    out->move_y = pad->left_y;
    out->look_x = pad->right_x;
    out->look_y = pad->right_y;
    out->left_trigger = pad->left_trigger;
    out->right_trigger = pad->right_trigger;

    /* Menu navigation does not leak gameplay movement/camera action flags. */
    if (c != APEX_CONTEXT_MENU) {
        if (out->move_x != 0 || out->move_y != 0) {
            out->actions |= APEX_ACT_MOVE;
        }
        if (out->look_x != 0 || out->look_y != 0) {
            out->actions |= APEX_ACT_LOOK;
        }
    }

    return 0;
}
