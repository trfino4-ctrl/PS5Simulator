#include "bionic_log_compat.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t count;
    ApexAndroidLogRecord last;
} Capture;

static void capture(void *cookie, const ApexAndroidLogRecord *record) {
    Capture *output = (Capture *)cookie;
    ++output->count;
    output->last = *record;
}

static int call_vprint(ApexAndroidLogger *logger, const char *format, ...) {
    va_list arguments;
    int result;
    va_start(arguments, format);
    result = apex_bionic_android_log_vprint(logger, APEX_LOG_WARN,
                                             "BIONIC", format, arguments);
    va_end(arguments);
    return result;
}

static void test_write_print_and_vprint(void) {
    ApexAndroidLogger logger;
    Capture output;

    memset(&output, 0, sizeof(output));
    assert(apex_android_logger_init(&logger, capture, &output,
                                    APEX_LOG_DEBUG) == APEX_LOG_OK);

    assert(apex_bionic_android_log_write(&logger, APEX_LOG_INFO,
        "APEX", "runtime ready") == 0);
    assert(output.count == 1u);
    assert(output.last.priority == APEX_LOG_INFO);
    assert(strcmp(output.last.tag, "APEX") == 0);
    assert(strcmp(output.last.message, "runtime ready") == 0);

    assert(apex_bionic_android_log_print(&logger, APEX_LOG_ERROR,
        "PAYBACK", "frame=%u error=%d", 42u, -7) == 0);
    assert(output.count == 2u);
    assert(output.last.priority == APEX_LOG_ERROR);
    assert(strcmp(output.last.message, "frame=42 error=-7") == 0);

    assert(call_vprint(&logger, "asset=%s bytes=%u", "textures.pack",
                       4096u) == 0);
    assert(output.count == 3u);
    assert(output.last.priority == APEX_LOG_WARN);
    assert(strcmp(output.last.message, "asset=textures.pack bytes=4096") == 0);
    assert(logger.emitted_count == 3u);
}

static void test_filter_and_invalid_inputs(void) {
    ApexAndroidLogger logger;
    Capture output;

    memset(&output, 0, sizeof(output));
    assert(apex_android_logger_init(&logger, capture, &output,
                                    APEX_LOG_WARN) == APEX_LOG_OK);
    assert(apex_bionic_android_log_is_loggable(&logger, APEX_LOG_INFO,
                                               "APEX") == 0);
    assert(apex_bionic_android_log_is_loggable(&logger, APEX_LOG_WARN,
                                               "APEX") == 1);
    assert(apex_bionic_android_log_is_loggable(&logger, APEX_LOG_ERROR,
                                               NULL) == 0);

    assert(apex_bionic_android_log_write(&logger, APEX_LOG_INFO,
        "APEX", "filtered") == 0);
    assert(output.count == 0u);
    assert(apex_bionic_android_log_write(NULL, APEX_LOG_INFO,
        "APEX", "invalid") == -1);
    assert(apex_bionic_android_log_write(&logger, APEX_LOG_INFO,
        NULL, "invalid") == -1);
    assert(apex_bionic_android_log_print(&logger, APEX_LOG_INFO,
        "APEX", NULL) == -1);
    assert(apex_bionic_android_log_write(&logger, APEX_LOG_SILENT,
        "APEX", "invalid priority") == -1);
}

int main(void) {
    test_write_print_and_vprint();
    test_filter_and_invalid_inputs();
    puts("APEX Bionic liblog compatibility tests: PASS");
    return 0;
}
