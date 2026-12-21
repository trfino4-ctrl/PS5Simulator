#include "android_log.h"

#include <stdio.h>
#include <string.h>

static int valid_priority(ApexAndroidLogPriority priority) {
    return priority >= APEX_LOG_VERBOSE && priority <= APEX_LOG_SILENT;
}

static void increment_saturated(uint64_t *value) {
    if (*value != UINT64_MAX) ++(*value);
}

static size_t copy_bounded(char *destination, size_t capacity,
                           const char *source, int *truncated) {
    size_t length = 0;

    if (capacity == 0u) return 0u;
    destination[0] = '\0';
    if (source == NULL) return 0u;

    while (length + 1u < capacity && source[length] != '\0') {
        destination[length] = source[length];
        ++length;
    }
    destination[length] = '\0';
    if (source[length] != '\0' && truncated != NULL) *truncated = 1;
    return length;
}

static ApexAndroidLogStatus emit_record(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *message,
    int already_truncated) {
    ApexAndroidLogRecord record;
    int truncated = already_truncated;

    if (logger == NULL || tag == NULL || message == NULL)
        return APEX_LOG_ERR_ARGUMENT;
    if (!valid_priority(priority) || priority == APEX_LOG_SILENT)
        return APEX_LOG_ERR_PRIORITY;
    if (!apex_android_log_is_loggable(logger, priority))
        return APEX_LOG_OK;

    memset(&record, 0, sizeof(record));
    record.priority = priority;
    (void)copy_bounded(record.tag, sizeof(record.tag), tag, &truncated);
    (void)copy_bounded(record.message, sizeof(record.message), message,
                       &truncated);
    record.truncated = truncated ? 1u : 0u;

    if (logger->sink == NULL) {
        increment_saturated(&logger->dropped_count);
        return APEX_LOG_ERR_NO_SINK;
    }

    logger->sink(logger->sink_cookie, &record);
    increment_saturated(&logger->emitted_count);
    return APEX_LOG_OK;
}

ApexAndroidLogStatus apex_android_logger_init(
    ApexAndroidLogger *logger, ApexAndroidLogSink sink, void *sink_cookie,
    ApexAndroidLogPriority minimum_priority) {
    if (logger == NULL) return APEX_LOG_ERR_ARGUMENT;
    memset(logger, 0, sizeof(*logger));
    if (!valid_priority(minimum_priority))
        return APEX_LOG_ERR_PRIORITY;

    logger->sink = sink;
    logger->sink_cookie = sink_cookie;
    logger->minimum_priority = minimum_priority;
    return APEX_LOG_OK;
}

void apex_android_logger_reset(ApexAndroidLogger *logger) {
    if (logger != NULL) memset(logger, 0, sizeof(*logger));
}

int apex_android_log_is_loggable(const ApexAndroidLogger *logger,
                                 ApexAndroidLogPriority priority) {
    if (logger == NULL || !valid_priority(priority) ||
        priority == APEX_LOG_SILENT ||
        !valid_priority(logger->minimum_priority)) return 0;
    return priority >= logger->minimum_priority;
}

ApexAndroidLogStatus apex_android_log_write(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *message) {
    return emit_record(logger, priority, tag, message, 0);
}

ApexAndroidLogStatus apex_android_log_vprint(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *format,
    va_list arguments) {
    char message[APEX_ANDROID_LOG_MESSAGE_CAPACITY];
    va_list copy;
    int result;

    if (logger == NULL || tag == NULL || format == NULL)
        return APEX_LOG_ERR_ARGUMENT;
    if (!valid_priority(priority) || priority == APEX_LOG_SILENT)
        return APEX_LOG_ERR_PRIORITY;
    if (!apex_android_log_is_loggable(logger, priority))
        return APEX_LOG_OK;

    va_copy(copy, arguments);
    result = vsnprintf(message, sizeof(message), format, copy);
    va_end(copy);
    if (result < 0) return APEX_LOG_ERR_FORMAT;

    return emit_record(logger, priority, tag, message,
                       (size_t)result >= sizeof(message));
}

ApexAndroidLogStatus apex_android_log_print(ApexAndroidLogger *logger,
    ApexAndroidLogPriority priority, const char *tag, const char *format, ...) {
    va_list arguments;
    ApexAndroidLogStatus status;

    va_start(arguments, format);
    status = apex_android_log_vprint(logger, priority, tag, format, arguments);
    va_end(arguments);
    return status;
}

const char *apex_android_log_status_string(ApexAndroidLogStatus status) {
    switch (status) {
        case APEX_LOG_OK: return "ok";
        case APEX_LOG_ERR_ARGUMENT: return "invalid argument";
        case APEX_LOG_ERR_PRIORITY: return "invalid log priority";
        case APEX_LOG_ERR_FORMAT: return "log formatting failed";
        case APEX_LOG_ERR_NO_SINK: return "no log sink configured";
        default: return "unknown Android log status";
    }
}
