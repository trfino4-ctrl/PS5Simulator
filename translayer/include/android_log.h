#ifndef APEX_ANDROID_LOG_H
#define APEX_ANDROID_LOG_H

#include <stdarg.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_LOG_TAG_CAPACITY 64u
#define APEX_ANDROID_LOG_MESSAGE_CAPACITY 1024u

/* Android-compatible log priority values. */
typedef enum {
    APEX_LOG_VERBOSE = 2,
    APEX_LOG_DEBUG = 3,
    APEX_LOG_INFO = 4,
    APEX_LOG_WARN = 5,
    APEX_LOG_ERROR = 6,
    APEX_LOG_FATAL = 7,
    APEX_LOG_SILENT = 8
} ApexAndroidLogPriority;

typedef enum {
    APEX_LOG_OK = 0,
    APEX_LOG_ERR_ARGUMENT = -800,
    APEX_LOG_ERR_PRIORITY = -801,
    APEX_LOG_ERR_FORMAT = -802,
    APEX_LOG_ERR_NO_SINK = -803
} ApexAndroidLogStatus;

typedef struct {
    ApexAndroidLogPriority priority;
    char tag[APEX_ANDROID_LOG_TAG_CAPACITY];
    char message[APEX_ANDROID_LOG_MESSAGE_CAPACITY];
    uint8_t truncated;
} ApexAndroidLogRecord;

typedef void (*ApexAndroidLogSink)(
    void *cookie, const ApexAndroidLogRecord *record);

typedef struct {
    ApexAndroidLogSink sink;
    void *sink_cookie;
    ApexAndroidLogPriority minimum_priority;
    uint64_t emitted_count;
    uint64_t dropped_count;
} ApexAndroidLogger;

ApexAndroidLogStatus apex_android_logger_init(
    ApexAndroidLogger *logger, ApexAndroidLogSink sink, void *sink_cookie,
    ApexAndroidLogPriority minimum_priority);
void apex_android_logger_reset(ApexAndroidLogger *logger);
int apex_android_log_is_loggable(const ApexAndroidLogger *logger,
                                 ApexAndroidLogPriority priority);
ApexAndroidLogStatus apex_android_log_write(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *message);
ApexAndroidLogStatus apex_android_log_vprint(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *format,
    va_list arguments);
ApexAndroidLogStatus apex_android_log_print(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *format, ...);

const char *apex_android_log_status_string(ApexAndroidLogStatus status);

#ifdef __cplusplus
}
#endif

#endif
