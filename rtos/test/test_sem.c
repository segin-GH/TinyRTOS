#include "test.h"
#include <sem.h>

static sem_t sem;
static volatile int signaled;

static void consumer(void)
{
    sem_take(&sem);
    TEST_ASSERT(signaled && sem.count == 0);
    TEST_ASSERT(!sem.wait_task);
    TEST_PASS("semaphore");
}

static void producer(void)
{
    while (1)
    {
        uint32_t mask = lk();
        task_t *waiting = sem.wait_task;
        unlk(mask);
        if (waiting)
            break;
        task_sleep(1);
    }
    TEST_ASSERT(sem.wait_task && sem.wait_task->sem_state == BLOCKED);
    signaled = 1;
    sem_give(&sem);
    for (;;) {}
}

int main(void)
{
    kernel_init();
    sem_init(&sem, 1);
    kernel_start(consumer, producer);
}
