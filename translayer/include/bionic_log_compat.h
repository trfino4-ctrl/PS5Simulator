#ifndef APEX_BIONIC_LOG_COMPAT_H
#define APEX_BIONIC_LOG_COMPAT_H

#include "android_log.h"
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Host-side adapters for the common Bionic liblog calls. They are namespaced
 * and are not exports from liblog.so until guest ABI trampolines are added.
 */
int apex_bionic_android_log_write(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *text);

int apex_bionic_android_log_vprint(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *format,
    va_list arguments);

int apex_bionic_android_log_print(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *format, ...);

int apex_bionic_android_log_is_loggable(const ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag);

#ifdef __cplusplus
}
#endif

#endif
