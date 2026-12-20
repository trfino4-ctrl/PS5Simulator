#ifndef APEX_CONTROLS_H
#define APEX_CONTROLS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define APEX_CONTROL_PROFILE_VERSION 1u
typedef enum { APEX_CONTEXT_ON_FOOT=0, APEX_CONTEXT_VEHICLE=1, APEX_CONTEXT_MENU=2, APEX_CONTEXT_COMBAT=3, APEX_CONTEXT_COUNT=4 } ApexControlContext;
enum { APEX_PAD_UP=1u<<0, APEX_PAD_DOWN=1u<<1, APEX_PAD_LEFT=1u<<2, APEX_PAD_RIGHT=1u<<3, APEX_PAD_CROSS=1u<<4, APEX_PAD_CIRCLE=1u<<5, APEX_PAD_SQUARE=1u<<6, APEX_PAD_TRIANGLE=1u<<7, APEX_PAD_L1=1u<<8, APEX_PAD_R1=1u<<9, APEX_PAD_L2=1u<<10, APEX_PAD_R2=1u<<11, APEX_PAD_L3=1u<<12, APEX_PAD_R3=1u<<13, APEX_PAD_OPTIONS=1u<<14 };
#define APEX_ACT_MOVE (UINT64_C(1)<<0)
#define APEX_ACT_LOOK (UINT64_C(1)<<1)
#define APEX_ACT_JUMP (UINT64_C(1)<<2)
#define APEX_ACT_CONFIRM (UINT64_C(1)<<3)
#define APEX_ACT_MELEE (UINT64_C(1)<<4)
#define APEX_ACT_CROUCH (UINT64_C(1)<<5)
#define APEX_ACT_BACK (UINT64_C(1)<<6)
#define APEX_ACT_INTERACT (UINT64_C(1)<<7)
#define APEX_ACT_ENTER_VEHICLE (UINT64_C(1)<<8)
#define APEX_ACT_EXIT_VEHICLE (UINT64_C(1)<<9)
#define APEX_ACT_WEAPON_WHEEL (UINT64_C(1)<<10)
#define APEX_ACT_AIM (UINT64_C(1)<<11)
#define APEX_ACT_BRAKE (UINT64_C(1)<<12)
#define APEX_ACT_COVER (UINT64_C(1)<<13)
#define APEX_ACT_FIRE (UINT64_C(1)<<14)
#define APEX_ACT_ACCELERATE (UINT64_C(1)<<15)
#define APEX_ACT_SPRINT (UINT64_C(1)<<16)
#define APEX_ACT_LOCK_ON (UINT64_C(1)<<17)
#define APEX_ACT_RELOAD (UINT64_C(1)<<18)
#define APEX_ACT_SWITCH_WEAPON (UINT64_C(1)<<19)
#define APEX_ACT_HANDBRAKE (UINT64_C(1)<<20)
#define APEX_ACT_CAMERA (UINT64_C(1)<<21)
#define APEX_ACT_HORN (UINT64_C(1)<<22)
#define APEX_ACT_PAUSE (UINT64_C(1)<<23)
#define APEX_ACT_DPAD_UP (UINT64_C(1)<<24)
#define APEX_ACT_DPAD_DOWN (UINT64_C(1)<<25)
#define APEX_ACT_DPAD_LEFT (UINT64_C(1)<<26)
#define APEX_ACT_DPAD_RIGHT (UINT64_C(1)<<27)
typedef struct { uint32_t button; uint64_t action; } ApexButtonBinding;
typedef struct { uint32_t version; const char *name; ApexButtonBinding bindings[APEX_CONTEXT_COUNT][16]; uint8_t binding_count[APEX_CONTEXT_COUNT]; } ApexControlProfile;
typedef struct { uint32_t buttons; int16_t left_x,left_y,right_x,right_y; uint8_t left_trigger,right_trigger; } ApexPadState;
typedef struct { uint64_t actions; int16_t move_x,move_y,look_x,look_y; uint8_t left_trigger,right_trigger; } ApexGameInput;
const ApexControlProfile *apex_gta5_control_profile(void);
int apex_control_profile_validate(const ApexControlProfile *profile);
int apex_control_map(const ApexControlProfile *profile,ApexControlContext context,const ApexPadState *pad,ApexGameInput *out);
#ifdef __cplusplus
}
#endif
#endif
