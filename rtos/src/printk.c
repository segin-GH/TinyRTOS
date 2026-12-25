#include "printk.h"
#include "hal/uart/uart.h"

void printk(const char *msg)
{
    for (;;)
    {
        if (*msg == '\0')
            return;

        uart_tx((uint8_t *)msg);
        msg++;
    }
}

void log_write(uint32_t ticks, const char *func, const char *msg)
{
    char digits[11];
    char *start = digits + sizeof(digits);
    *--start = '\0';
    do
    {
        *--start = '0' + ticks % 10;
        ticks /= 10;
    } while (ticks);

    printk("(");
    printk(start);
    printk(")[");
    printk(func);
    printk("] ");
    printk(msg);
    printk("\n");
}
