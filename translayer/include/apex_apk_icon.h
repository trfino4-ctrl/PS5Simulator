#ifndef APEX_APK_ICON_H
#define APEX_APK_ICON_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define APEX_APK_ICON_SIZE 64u
/* Finds a common launcher PNG in an APK and converts it to 64x64 RGBA pixels.
   Returns 1 when an icon was found, 0 when the APK has no supported PNG icon. */
int apex_apk_icon_load(const char *apk_path,
                       uint32_t out_rgba[APEX_APK_ICON_SIZE * APEX_APK_ICON_SIZE]);
#ifdef __cplusplus
}
#endif
#endif
