#include "bionic_log_compat.h"

#include <stddef.h>

static int map_status(ApexAndroidLogStatus status) {
    return status == APEX_LOG_OK ? 0 : -1;
}

int apex_bionic_android_log_write(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *text) {
    return map_status(apex_android_log_write(logger, priority, tag, text));
}

int apex_bionic_android_log_vprint(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *format,
    va_list arguments) {
    return map_status(apex_android_log_vprint(logger, priority, tag,
                                              format, arguments));
}

int apex_bionic_android_log_print(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *format, ...) {
    va_list arguments;
    ApexAndroidLogStatus status;

    va_start(arguments, format);
    status = apex_android_log_vprint(logger, priority, tag, format, arguments);
    va_end(arguments);
    return map_status(status);
}

int apex_bionic_android_log_is_loggable(const ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag) {
    if (tag == NULL) return 0;
    return apex_android_log_is_loggable(logger, priority);
}
