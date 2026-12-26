#include "test.h"
#include <mut.h>

static mut_t mutex;
static volatile int locked;

static void owner(void)
{
    TEST_ASSERT(mut_lock(&mutex) == 0);
    locked = 1;
    while (1)
    {
        uint32_t mask = lk();
        task_t *waiting = mutex.waiter;
        unlk(mask);
        if (waiting)
            break;
        task_sleep(1);
    }
    TEST_ASSERT(mutex.waiter && mutex.waiter->mut_state == BLOCKED);
    TEST_ASSERT(mut_unlock(&mutex));
    for (;;) {}
}

static void waiter(void)
{
    while (!locked) {}
    TEST_ASSERT(!mut_try_lock(&mutex));
    TEST_ASSERT(!mut_unlock(&mutex));
    TEST_ASSERT(mut_lock(&mutex) == 0);
    TEST_ASSERT(mutex.owner == task_get_current_running_task());
    TEST_ASSERT(mut_unlock(&mutex));
    TEST_PASS("mutex");
}

int main(void)
{
    kernel_init();
    mut_init(&mutex);
    kernel_start(owner, waiter);
}
