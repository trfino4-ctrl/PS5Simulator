#include "apex_controls.h"
#include <stddef.h>
#include <string.h>

#define B(btn, act) { (btn), (act) }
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
          B(APEX_PAD_L1,APEX_ACT_SWITCH_WEAPON), B(APEX_PAD_L2,APEX_ACT_BRAKE),
          B(APEX_PAD_R1,APEX_ACT_HANDBRAKE), B(APEX_PAD_R2,APEX_ACT_ACCELERATE),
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

const ApexControlProfile *apex_gta5_control_profile(void) { return &gta5; }

int apex_control_profile_validate(const ApexControlProfile *p) {
    unsigned c, i;
    const uint64_t common = APEX_ACT_PAUSE | APEX_ACT_DPAD_UP | APEX_ACT_DPAD_DOWN |
                            APEX_ACT_DPAD_LEFT | APEX_ACT_DPAD_RIGHT;
    if (!p || p->version != APEX_CONTROL_PROFILE_VERSION || !p->name || !p->name[0]) return 0;
    for (c=0;c<APEX_CONTEXT_COUNT;c++) {
        uint64_t seen=0;
        if (p->binding_count[c] == 0 || p->binding_count[c] > 16) return 0;
        for (i=0;i<p->binding_count[c];i++) {
            const ApexButtonBinding *b=&p->bindings[c][i];
            if (!b->button || (b->button & (b->button-1u)) || !b->action) return 0;
            if (seen & b->action) return 0;
            seen |= b->action;
        }
        if ((seen & common) != common) return 0;
        if (c==APEX_CONTEXT_MENU && (!(seen&APEX_ACT_CONFIRM) || !(seen&APEX_ACT_BACK))) return 0;
        if (c==APEX_CONTEXT_VEHICLE && (!(seen&APEX_ACT_ACCELERATE) || !(seen&APEX_ACT_BRAKE))) return 0;
        if ((c==APEX_CONTEXT_ON_FOOT || c==APEX_CONTEXT_COMBAT) &&
            (!(seen&APEX_ACT_MOVE) && !(seen&APEX_ACT_JUMP))) return 0;
    }
    return 1;
}

int apex_control_map(const ApexControlProfile *p, ApexControlContext c,
                     const ApexPadState *pad, ApexGameInput *out) {
    unsigned i;
    if (!p || !pad || !out || c<0 || c>=APEX_CONTEXT_COUNT ||
        !apex_control_profile_validate(p)) return -1;
    memset(out,0,sizeof(*out));
    for (i=0;i<p->binding_count[c];i++)
        if (pad->buttons & p->bindings[c][i].button)
            out->actions |= p->bindings[c][i].action;
    out->move_x=pad->left_x; out->move_y=pad->left_y;
    out->look_x=pad->right_x; out->look_y=pad->right_y;
    out->left_trigger=pad->left_trigger; out->right_trigger=pad->right_trigger;
    return 0;
}
