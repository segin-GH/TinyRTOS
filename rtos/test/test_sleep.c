#include "test.h"

static void sleeper(void)
{
    uint32_t start = system_ticks;
    task_sleep(5);
    TEST_ASSERT(system_ticks - start >= 5);
    TEST_PASS("sleep");
}

int main(void)
{
    kernel_init();
    kernel_start(sleeper, 0);
}
