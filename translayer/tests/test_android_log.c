#include "android_log.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t calls;
    ApexAndroidLogRecord last;
} LogCapture;

static void capture_log(void *cookie, const ApexAndroidLogRecord *record) {
    LogCapture *capture = (LogCapture *)cookie;
    ++capture->calls;
    capture->last = *record;
}

static void test_priority_filter_and_formatted_output(void) {
    ApexAndroidLogger logger;
    LogCapture capture;

    memset(&capture, 0, sizeof(capture));
    assert(apex_android_logger_init(&logger, capture_log, &capture,
                                    APEX_LOG_INFO) == APEX_LOG_OK);
    assert(apex_android_log_is_loggable(&logger, APEX_LOG_VERBOSE) == 0);
    assert(apex_android_log_is_loggable(&logger, APEX_LOG_DEBUG) == 0);
    assert(apex_android_log_is_loggable(&logger, APEX_LOG_INFO) == 1);
    assert(apex_android_log_is_loggable(&logger, APEX_LOG_WARN) == 1);
    assert(apex_android_log_is_loggable(&logger, APEX_LOG_SILENT) == 0);

    assert(apex_android_log_print(&logger, APEX_LOG_DEBUG, "APEX",
                                  "hidden %d", 7) == APEX_LOG_OK);
    assert(capture.calls == 0u);
    assert(logger.emitted_count == 0u);

    assert(apex_android_log_print(&logger, APEX_LOG_INFO, "APEX",
                                  "frame=%u state=%s", 42u, "ready") ==
           APEX_LOG_OK);
    assert(capture.calls == 1u);
    assert(capture.last.priority == APEX_LOG_INFO);
    assert(strcmp(capture.last.tag, "APEX") == 0);
    assert(strcmp(capture.last.message, "frame=42 state=ready") == 0);
    assert(capture.last.truncated == 0u);
    assert(logger.emitted_count == 1u);
    assert(logger.dropped_count == 0u);

    assert(apex_android_log_write(&logger, APEX_LOG_WARN, "RUNTIME",
                                  "pause requested") == APEX_LOG_OK);
    assert(capture.calls == 2u);
    assert(capture.last.priority == APEX_LOG_WARN);
    assert(strcmp(capture.last.message, "pause requested") == 0);
}

static void test_truncation_and_missing_sink(void) {
    ApexAndroidLogger logger;
    LogCapture capture;
    char long_tag[APEX_ANDROID_LOG_TAG_CAPACITY + 20u];
    char long_message[APEX_ANDROID_LOG_MESSAGE_CAPACITY + 40u];

    memset(&capture, 0, sizeof(capture));
    memset(long_tag, 'T', sizeof(long_tag) - 1u);
    long_tag[sizeof(long_tag) - 1u] = '\0';
    memset(long_message, 'M', sizeof(long_message) - 1u);
    long_message[sizeof(long_message) - 1u] = '\0';

    assert(apex_android_logger_init(&logger, capture_log, &capture,
                                    APEX_LOG_VERBOSE) == APEX_LOG_OK);
    assert(apex_android_log_write(&logger, APEX_LOG_ERROR, long_tag,
                                  long_message) == APEX_LOG_OK);
    assert(capture.calls == 1u);
    assert(strlen(capture.last.tag) == APEX_ANDROID_LOG_TAG_CAPACITY - 1u);
    assert(strlen(capture.last.message) ==
           APEX_ANDROID_LOG_MESSAGE_CAPACITY - 1u);
    assert(capture.last.truncated == 1u);
    assert(logger.emitted_count == 1u);

    assert(apex_android_logger_init(&logger, NULL, NULL,
                                    APEX_LOG_VERBOSE) == APEX_LOG_OK);
    assert(apex_android_log_write(&logger, APEX_LOG_ERROR, "APEX", "lost") ==
           APEX_LOG_ERR_NO_SINK);
    assert(logger.emitted_count == 0u);
    assert(logger.dropped_count == 1u);
}

static void test_invalid_arguments_and_reset(void) {
    ApexAndroidLogger logger;
    LogCapture capture;

    memset(&capture, 0, sizeof(capture));
    assert(apex_android_logger_init(NULL, capture_log, &capture,
                                    APEX_LOG_INFO) == APEX_LOG_ERR_ARGUMENT);
    assert(apex_android_logger_init(&logger, capture_log, &capture,
                                    (ApexAndroidLogPriority)99) ==
           APEX_LOG_ERR_PRIORITY);
    assert(apex_android_logger_init(&logger, capture_log, &capture,
                                    APEX_LOG_DEBUG) == APEX_LOG_OK);
    assert(apex_android_log_write(NULL, APEX_LOG_INFO, "APEX", "x") ==
           APEX_LOG_ERR_ARGUMENT);
    assert(apex_android_log_write(&logger, APEX_LOG_INFO, NULL, "x") ==
           APEX_LOG_ERR_ARGUMENT);
    assert(apex_android_log_write(&logger, APEX_LOG_INFO, "APEX", NULL) ==
           APEX_LOG_ERR_ARGUMENT);
    assert(apex_android_log_write(&logger, APEX_LOG_SILENT, "APEX", "x") ==
           APEX_LOG_ERR_PRIORITY);
    assert(apex_android_log_print(&logger, APEX_LOG_INFO, "APEX", NULL) ==
           APEX_LOG_ERR_ARGUMENT);

    assert(apex_android_log_write(&logger, APEX_LOG_INFO, "APEX", "ok") ==
           APEX_LOG_OK);
    assert(logger.emitted_count == 1u);
    apex_android_logger_reset(&logger);
    assert(logger.sink == NULL);
    assert(logger.emitted_count == 0u);
    assert(logger.dropped_count == 0u);
    assert(!apex_android_log_is_loggable(&logger, APEX_LOG_INFO));
    assert(apex_android_log_status_string(APEX_LOG_OK) != NULL);
}

int main(void) {
    test_priority_filter_and_formatted_output();
    test_truncation_and_missing_sink();
    test_invalid_arguments_and_reset();
    puts("APEX Android logging tests: PASS");
    return 0;
}
