#ifndef PRINTK_H
#define PRINTK_H

#include <stdint.h>

extern volatile uint32_t system_ticks;

#define LOG(msg) log_write(system_ticks, __func__, (msg))

void log_write(uint32_t ticks, const char *func, const char *msg);
void printk(const char *msg);

#endif
