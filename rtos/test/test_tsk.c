#include "test.h"

static volatile int stage;

static void first(void)
{
    stage = 1;
    while (stage != 2) {}
    TEST_PASS("preemption");
}

static void second(void)
{
    while (stage != 1) {}
    stage = 2;
    for (;;) {}
}

int main(void)
{
    kernel_init();
    kernel_start(first, second);
}
