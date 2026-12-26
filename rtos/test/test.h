#ifndef TEST_H
#define TEST_H

#include <kernel.h>
#include <printk.h>
#include <lk.h>

static _Noreturn void finish(const char *result)
{
    lk();
    printk(result);
    for (;;) {}
}

#define TEST_ASSERT(expr) do { if (!(expr)) finish("[FAIL] " #expr "\n"); } while (0)
#define TEST_PASS(name) finish("[PASS] " name "\n")

#endif
