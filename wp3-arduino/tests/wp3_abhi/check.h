// Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
// Counts the checks of one test program, prints the ones that fail, and gives the exit code.
#pragma once
#include <stdio.h>

static int checks = 0, failures = 0;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static inline int report(const char* name) {
    printf("%s: %d checks, %d failed\n", name, checks, failures);
    return failures != 0;
}
