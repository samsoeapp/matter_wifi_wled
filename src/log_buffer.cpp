/*
 * Matter WiFi WLED Bridge - HTTP Log Ring Buffer
 *
 * Hooks into esp_log_set_vprintf to capture all ESP_LOG* output into a 16 KB
 * static ring buffer in internal SRAM.  The hook forwards output to vprintf
 * (UART) unchanged so serial monitoring continues to work.
 *
 * Design constraints:
 *  - No malloc inside the vprintf hook — uses a 512-byte stack scratch buffer
 *    with truncation.  Avoids heap-vs-log reentrancy problems.
 *  - Mutex protects the ring from concurrent task writes.
 *  - va_copy used before every vsnprintf so the original va_list is intact
 *    for the subsequent vprintf (UART forward).
 */

#include "log_buffer.h"

#include <stdarg.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <esp_log.h>

// ---- Ring buffer -------------------------------------------------------

static LogRing           s_ring;
static SemaphoreHandle_t s_mutex = nullptr;

// ---- vprintf hook ------------------------------------------------------

static int logHook(const char *fmt, va_list args) {
  // Stack scratch — 512 bytes covers virtually all ESP_LOG lines; longer
  // lines are silently truncated in the ring buffer but still fully printed
  // to UART via the vprintf call below.
  char scratch[512];

  va_list args_copy;
  va_copy(args_copy, args);
  int n = vsnprintf(scratch, sizeof(scratch), fmt, args_copy);
  va_end(args_copy);

  if (n > 0 && s_mutex) {
    size_t len = (static_cast<size_t>(n) < sizeof(scratch))
                   ? static_cast<size_t>(n)
                   : sizeof(scratch) - 1;
    if (xSemaphoreTake(s_mutex, 0) == pdTRUE) {  // non-blocking to avoid ISR deadlock
      s_ring.write(scratch, len);
      xSemaphoreGive(s_mutex);
    }
  }

  // Forward to UART using the original (unconsumed) va_list.
  return vprintf(fmt, args);
}

// ---- Public API --------------------------------------------------------

void logBufferInit() {
  s_mutex = xSemaphoreCreateMutex();

  // Enable INFO level at runtime (compile-time gate handled by build flags).
  esp_log_level_set("*", ESP_LOG_INFO);

  esp_log_set_vprintf(logHook);
}

LogRing::Reader logBufferStartReading() {
  if (!s_mutex) return {};
  xSemaphoreTake(s_mutex, portMAX_DELAY);
  LogRing::Reader reader = s_ring.startReading();
  xSemaphoreGive(s_mutex);
  return reader;
}

size_t logBufferRead(LogRing::Reader &reader, char *out, size_t maxLen) {
  if (!s_mutex) return 0;
  xSemaphoreTake(s_mutex, portMAX_DELAY);
  size_t len = s_ring.read(reader, out, maxLen);
  xSemaphoreGive(s_mutex);
  return len;
}

void logBufferClear() {
  if (!s_mutex) return;
  xSemaphoreTake(s_mutex, portMAX_DELAY);
  s_ring.clear();
  xSemaphoreGive(s_mutex);
}
