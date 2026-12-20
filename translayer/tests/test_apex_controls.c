#include "apex_controls.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    const ApexControlProfile *p=apex_gta5_control_profile();
    ApexPadState pad; ApexGameInput out;
    assert(apex_control_profile_validate(p));
    memset(&pad,0,sizeof(pad));
    pad.buttons=APEX_PAD_CROSS|APEX_PAD_L2|APEX_PAD_R2|APEX_PAD_R1;
    pad.left_x=1234; pad.left_y=-2345; pad.right_x=321; pad.right_y=-654;
    pad.left_trigger=190; pad.right_trigger=220;
    assert(apex_control_map(p,APEX_CONTEXT_ON_FOOT,&pad,&out)==0);
    assert((out.actions&APEX_ACT_JUMP)!=0);
    assert((out.actions&APEX_ACT_AIM)!=0 && (out.actions&APEX_ACT_FIRE)!=0);
    assert((out.actions&APEX_ACT_COVER)!=0);
    assert(out.move_x==1234 && out.move_y==-2345);
    assert(out.look_x==321 && out.look_y==-654);
    assert(out.left_trigger==190 && out.right_trigger==220);
    assert(apex_control_map(p,APEX_CONTEXT_VEHICLE,&pad,&out)==0);
    assert((out.actions&APEX_ACT_HANDBRAKE)!=0);
    assert((out.actions&APEX_ACT_BRAKE)!=0 && (out.actions&APEX_ACT_ACCELERATE)!=0);
    assert(apex_control_map(p,APEX_CONTEXT_MENU,&pad,&out)==0);
    assert((out.actions&APEX_ACT_CONFIRM)!=0);
    assert((out.actions&APEX_ACT_JUMP)==0);
    assert(apex_control_map(p,APEX_CONTEXT_COMBAT,&pad,&out)==0);
    assert((out.actions&APEX_ACT_JUMP)!=0 && (out.actions&APEX_ACT_FIRE)!=0);
    assert(apex_control_map(p,APEX_CONTEXT_COUNT,&pad,&out)!=0);
    assert(apex_control_map(p,APEX_CONTEXT_MENU,NULL,&out)!=0);
    puts("APEX GTA V control profile tests: PASS");
    return 0;
}
