/* Simulator: no dashboard link (CONFIG_MEDREMINDER_UART_LINK_GPIO is -1 on both simulated boards) */
#include "uart_link.h"

void uart_link_start(void)
{
}

void uart_link_publish(const doses_snapshot_t *snap)
{
    (void)snap;
}
