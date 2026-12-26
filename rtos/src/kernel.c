#include <kernel.h>
#include <hal/uart/uart.h>
#include <lk.h>
#include <tsk.h>

static task_t tasks[2], idle;
static _Alignas(8) uint32_t stacks[2][128], idle_stack[64];
static task_entry_t first_entry;
static unsigned task_count;
volatile uint32_t system_ticks;

static void idle_task(void)
{
    for (;;) {}
}

static void launch_first(void)
{
    // Enable SysTick only after SVC has switched to the task stack.
    *(volatile uint32_t *)0xE000E010 = 7u;
    first_entry();
}

static void prepare(task_t *task, uint32_t *top, task_entry_t entry)
{
    task->saved_sp = task_stack_init(top, entry);
    task->sleep_state = READY;
    task->sem_state = READY;
    task->mut_state = READY;
    task->sleep_tick_count = 0;
}

void kernel_init(void)
{
    static uart_t uart = {.baud = 115200, .uart_isnt = 0};
    init();
    uart_init(&uart);
    prepare(&idle, idle_stack + 64, idle_task);
}

_Noreturn void kernel_start(task_entry_t first, task_entry_t second)
{
    first_entry = first;
    task_count = second ? 2 : 1;
    prepare(&tasks[0], stacks[0] + 128, launch_first);
    if (second)
        prepare(&tasks[1], stacks[1] + 128, second);

    task_set_current_running_task(&tasks[0]);
    *(volatile uint32_t *)0xE000E014 = 999u;
    *(volatile uint32_t *)0xE000E018 = 0u;
    asm volatile("svc #0" ::: "memory");
    for (;;) {}
}

void task_schedule_next(void)
{
    unsigned index = task_count == 2 && task_get_current_running_task() == &tasks[0];
    for (unsigned i = 0; i < task_count; ++i)
    {
        task_t *task = &tasks[index];
        if (task->sleep_state == READY && task->sem_state == READY && task->mut_state == READY)
        {
            task_set_current_running_task(task);
            return;
        }
        index = 1 - index;
    }
    task_set_current_running_task(&idle);
}

void task_countdown_processing(void)
{
    ++system_ticks;
    for (unsigned i = 0; i < task_count; ++i)
    {
        task_t *task = &tasks[i];
        if (task->sleep_state == SLEEPING && --task->sleep_tick_count == 0)
            task->sleep_state = READY;
    }
}

void task_sleep(uint32_t ticks)
{
    uint32_t old_mask = lk();

    if (ticks == 0)
    {
        task_switch();
        unlk(old_mask);
        return;
    }

    task_t *current_task = task_get_current_running_task();
    current_task->sleep_state = SLEEPING;
    current_task->sleep_tick_count = ticks;
    task_switch();

    unlk(old_mask);
    return;
}
