#ifndef KERNEL_H
#define KERNEL_H

#include <stdint.h>

typedef void (*task_entry_t)(void);

void kernel_init(void);
// Pass NULL for the second entry to run one task.
_Noreturn void kernel_start(task_entry_t first, task_entry_t second);
void task_sleep(uint32_t ticks);
extern volatile uint32_t system_ticks;

#endif
