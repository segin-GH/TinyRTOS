#include <kernel.h>
#include <mut.h>
#include <printk.h>

mut_t my_mut;

void task_a(void)
{
    while (1)
    {
        int ret = mut_lock(&my_mut);
        if (ret != 0)
            continue;

        LOG("Hello From task A.");
        task_sleep(50);
        mut_unlock(&my_mut);
        task_sleep(20);
    }
}

void task_b(void)
{
    while (1)
    {
        int ret = mut_lock(&my_mut);
        if (ret != 0)
            continue;
        LOG("Hello From task b.");
        task_sleep(50);
        mut_unlock(&my_mut);
        task_sleep(10);
    }
}

int main(void)
{
    kernel_init();
    mut_init(&my_mut);
    LOG("TinyRTOS boot");
    kernel_start(task_a, task_b);
}
