/*
 * Matter WiFi WLED Bridge - HTTP Log Ring Buffer
 *
 * Captures ESP_LOG* output into a 16 KB ring buffer via esp_log_set_vprintf
 * so recent log history can be fetched over HTTP at any time without needing
 * a live serial connection.
 *
 * Call logBufferInit() once, early in setup(), after Serial.begin().
 * All ESP_LOG* calls made after that point are captured.
 *
 * Requires build flags:
 *   -D LOG_LOCAL_LEVEL=ESP_LOG_VERBOSE   (compile-time gate)
 *   -D CONFIG_LOG_MAXIMUM_LEVEL=5        (belt-and-braces)
 *   -D USE_ESP_IDF_LOG                   (routes Arduino log_* through ESP-IDF)
 */

#pragma once

#include "log_ring.h"

#include <stddef.h>

/** Install the vprintf hook and initialise the ring buffer. */
void logBufferInit();

/** Start at the oldest stored line. */
LogRing::Reader logBufferStartReading();

/**
 * Copy the next piece of the log into @p out (not NUL-terminated).
 * @return Number of bytes written, 0 at the end.
 */
size_t logBufferRead(LogRing::Reader &reader, char *out, size_t maxLen);

/** Empty the ring buffer. */
void logBufferClear();
