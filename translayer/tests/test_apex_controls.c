#include "apex_controls.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void expect_action(const ApexGameInput *out, uint64_t action) {
    assert((out->actions & action) == action);
}

static void expect_no_action(const ApexGameInput *out, uint64_t action) {
    assert((out->actions & action) == 0);
}

int main(void) {
    const ApexControlProfile *profile = apex_gta5_control_profile();
    ApexControlProfile invalid;
    ApexPadState pad;
    ApexGameInput out;

    assert(profile != NULL);
    assert(apex_control_profile_validate(profile));

    /* On-foot: the baseline GTA-style buttons, axes and triggers. */
    memset(&pad, 0, sizeof(pad));
    pad.buttons = APEX_PAD_CROSS | APEX_PAD_CIRCLE | APEX_PAD_TRIANGLE |
                  APEX_PAD_L2 | APEX_PAD_R1 | APEX_PAD_R2;
    pad.left_x = 1234;
    pad.left_y = -2345;
    pad.right_x = 321;
    pad.right_y = -654;
    pad.left_trigger = 190;
    pad.right_trigger = 220;

    assert(apex_control_map(profile, APEX_CONTEXT_ON_FOOT, &pad, &out) == 0);
    expect_action(&out, APEX_ACT_JUMP);
    expect_action(&out, APEX_ACT_CROUCH | APEX_ACT_BACK);
    expect_action(&out, APEX_ACT_ENTER_VEHICLE | APEX_ACT_INTERACT);
    expect_action(&out, APEX_ACT_AIM | APEX_ACT_COVER | APEX_ACT_FIRE);
    expect_action(&out, APEX_ACT_MOVE | APEX_ACT_LOOK);
    assert(out.move_x == 1234 && out.move_y == -2345);
    assert(out.look_x == 321 && out.look_y == -654);
    assert(out.left_trigger == 190 && out.right_trigger == 220);

    /* Analog-only L2/R2 must still activate their context actions. */
    memset(&pad, 0, sizeof(pad));
    pad.left_trigger = 128;
    pad.right_trigger = 255;
    assert(apex_control_map(profile, APEX_CONTEXT_ON_FOOT, &pad, &out) == 0);
    expect_action(&out, APEX_ACT_AIM | APEX_ACT_FIRE);

    /* Below the trigger threshold no digital action is emitted. */
    pad.left_trigger = 15;
    pad.right_trigger = 15;
    assert(apex_control_map(profile, APEX_CONTEXT_ON_FOOT, &pad, &out) == 0);
    expect_no_action(&out, APEX_ACT_AIM | APEX_ACT_FIRE);
    assert(out.left_trigger == 15 && out.right_trigger == 15);

    /* Vehicle: X handbrake, L2 brake and R2 accelerator. */
    memset(&pad, 0, sizeof(pad));
    pad.buttons = APEX_PAD_CROSS | APEX_PAD_SQUARE | APEX_PAD_CIRCLE |
                  APEX_PAD_TRIANGLE | APEX_PAD_L1 | APEX_PAD_L2 |
                  APEX_PAD_R1 | APEX_PAD_R2 | APEX_PAD_L3 | APEX_PAD_R3;
    assert(apex_control_map(profile, APEX_CONTEXT_VEHICLE, &pad, &out) == 0);
    expect_action(&out, APEX_ACT_HANDBRAKE | APEX_ACT_SWITCH_WEAPON |
                        APEX_ACT_BACK | APEX_ACT_EXIT_VEHICLE |
                        APEX_ACT_WEAPON_WHEEL | APEX_ACT_BRAKE |
                        APEX_ACT_LOOK | APEX_ACT_ACCELERATE |
                        APEX_ACT_HORN | APEX_ACT_CAMERA);
    expect_no_action(&out, APEX_ACT_JUMP);

    memset(&pad, 0, sizeof(pad));
    pad.left_trigger = 180;
    pad.right_trigger = 220;
    assert(apex_control_map(profile, APEX_CONTEXT_VEHICLE, &pad, &out) == 0);
    expect_action(&out, APEX_ACT_BRAKE | APEX_ACT_ACCELERATE);

    /* Menu: gameplay analog action flags must not leak into navigation. */
    memset(&pad, 0, sizeof(pad));
    pad.buttons = APEX_PAD_CROSS | APEX_PAD_CIRCLE | APEX_PAD_OPTIONS;
    pad.left_x = 100;
    pad.right_y = -100;
    assert(apex_control_map(profile, APEX_CONTEXT_MENU, &pad, &out) == 0);
    expect_action(&out, APEX_ACT_CONFIRM | APEX_ACT_BACK | APEX_ACT_PAUSE);
    expect_no_action(&out, APEX_ACT_JUMP | APEX_ACT_MOVE | APEX_ACT_LOOK);
    assert(out.move_x == 100 && out.look_y == -100);

    /* Combat context. */
    memset(&pad, 0, sizeof(pad));
    pad.buttons = APEX_PAD_CROSS | APEX_PAD_SQUARE | APEX_PAD_CIRCLE |
                  APEX_PAD_TRIANGLE | APEX_PAD_L1 | APEX_PAD_L2 |
                  APEX_PAD_R1 | APEX_PAD_R2;
    assert(apex_control_map(profile, APEX_CONTEXT_COMBAT, &pad, &out) == 0);
    expect_action(&out, APEX_ACT_JUMP | APEX_ACT_RELOAD | APEX_ACT_MELEE |
                        APEX_ACT_SWITCH_WEAPON | APEX_ACT_WEAPON_WHEEL |
                        APEX_ACT_AIM | APEX_ACT_COVER | APEX_ACT_FIRE);

    /* Invalid API arguments are rejected and a provided output is cleared. */
    memset(&out, 0xFF, sizeof(out));
    assert(apex_control_map(profile, APEX_CONTEXT_COUNT, &pad, &out) != 0);
    assert(out.actions == 0 && out.move_x == 0 && out.right_trigger == 0);
    assert(apex_control_map(profile, APEX_CONTEXT_MENU, NULL, &out) != 0);
    assert(out.actions == 0);
    assert(apex_control_map(profile, APEX_CONTEXT_MENU, &pad, NULL) != 0);
    assert(apex_control_map(NULL, APEX_CONTEXT_MENU, &pad, &out) != 0);
    assert(out.actions == 0);

    /* Validator rejects duplicate physical buttons and multi-button masks. */
    invalid = *profile;
    invalid.bindings[APEX_CONTEXT_VEHICLE][1].button = APEX_PAD_CROSS;
    assert(!apex_control_profile_validate(&invalid));

    invalid = *profile;
    invalid.bindings[APEX_CONTEXT_VEHICLE][1].button = APEX_PAD_CROSS | APEX_PAD_CIRCLE;
    assert(!apex_control_profile_validate(&invalid));

    /* Duplicate and partially overlapping action bits are rejected. */
    invalid = *profile;
    invalid.bindings[APEX_CONTEXT_VEHICLE][1].action = APEX_ACT_HANDBRAKE;
    assert(!apex_control_profile_validate(&invalid));

    invalid = *profile;
    invalid.bindings[APEX_CONTEXT_VEHICLE][1].action =
        APEX_ACT_HANDBRAKE | APEX_ACT_BACK;
    assert(!apex_control_profile_validate(&invalid));

    /* Unknown button/action bits and empty actions are rejected. */
    invalid = *profile;
    invalid.bindings[APEX_CONTEXT_VEHICLE][1].button = UINT32_C(1) << 30;
    assert(!apex_control_profile_validate(&invalid));

    invalid = *profile;
    invalid.bindings[APEX_CONTEXT_VEHICLE][1].action = UINT64_C(1) << 63;
    assert(!apex_control_profile_validate(&invalid));

    invalid = *profile;
    invalid.bindings[APEX_CONTEXT_VEHICLE][1].action = 0;
    assert(!apex_control_profile_validate(&invalid));

    /* Missing required actions, invalid counts, versions and names fail. */
    invalid = *profile;
    invalid.bindings[APEX_CONTEXT_VEHICLE][8].action = APEX_ACT_MELEE;
    assert(!apex_control_profile_validate(&invalid));

    invalid = *profile;
    invalid.binding_count[APEX_CONTEXT_MENU] = 0;
    assert(!apex_control_profile_validate(&invalid));

    invalid = *profile;
    invalid.binding_count[APEX_CONTEXT_MENU] = 17;
    assert(!apex_control_profile_validate(&invalid));

    invalid = *profile;
    invalid.version++;
    assert(!apex_control_profile_validate(&invalid));

    invalid = *profile;
    invalid.name = NULL;
    assert(!apex_control_profile_validate(&invalid));

    puts("APEX GTA V control profile tests: PASS");
    return 0;
}
