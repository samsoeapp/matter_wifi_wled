/*
 * Minimal test support: CHECK() reports a failure and carries on.
 */

#pragma once

#include <stdio.h>

extern int failedChecks;

#define CHECK(condition)                                              \
  do {                                                                \
    if (!(condition)) {                                               \
      failedChecks++;                                                 \
      printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);  \
    }                                                                 \
  } while (0)
