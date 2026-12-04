#ifndef UNIT_H
#define UNIT_H

/* Minimal test harness for the host build (no dependencies). */
#include <stdio.h>
#include <string.h>

extern int unit_failures;
extern int unit_checks;

#define CHECK(cond)                                                                    \
  do {                                                                                 \
    unit_checks++;                                                                     \
    if (!(cond)) {                                                                     \
      unit_failures++;                                                                 \
      printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                         \
    }                                                                                  \
  } while (0)

#define CHECK_EQ(a, b)                                                                 \
  do {                                                                                 \
    long long _a = (long long)(a), _b = (long long)(b);                                \
    unit_checks++;                                                                     \
    if (_a != _b) {                                                                    \
      unit_failures++;                                                                 \
      printf("  FAIL %s:%d: %s == %s (%lld != %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); \
    }                                                                                  \
  } while (0)

#define CHECK_STR(a, b)                                                                \
  do {                                                                                 \
    unit_checks++;                                                                     \
    if (strcmp((a), (b)) != 0) {                                                       \
      unit_failures++;                                                                 \
      printf("  FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b));        \
    }                                                                                  \
  } while (0)

#define RUN(test)                                                                      \
  do {                                                                                 \
    int _before = unit_failures;                                                       \
    test();                                                                            \
    printf("%s %s\n", unit_failures == _before ? "PASS" : "FAIL", #test);              \
  } while (0)

#endif
