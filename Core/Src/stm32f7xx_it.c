/** stm32f7xx_it.c - system interrupts. */
#include <stdio.h>

#include "FreeRTOS.h"
#include "board.h"
#include "stm32f7xx_hal.h"
#include "task.h"

extern void xPortSysTickHandler(void);

/* one 1 ms tick serves both the ST HAL and FreeRTOS */
void SysTick_Handler(void)
{
    HAL_IncTick();
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
        xPortSysTickHandler();
}

/*
 * Report a crash on the serial port. The CPU has saved the failing
 * address on the stack in use; bit 2 of LR tells which stack that is.
 */
__attribute__((used)) static void ReportFault(const uint32_t *frame)
{
    static char text[80];
    snprintf(text, sizeof text, "\r\nFAULT pc=%08lx lr=%08lx cfsr=%08lx\r\n",
             (unsigned long)frame[6], (unsigned long)frame[5],
             (unsigned long)SCB->CFSR);
    Board_Print(text);
    for (;;) {}
}

__attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile("tst lr, #4      \n"
                   "ite eq          \n"
                   "mrseq r0, msp   \n"
                   "mrsne r0, psp   \n"
                   "b ReportFault   \n");
}

/* the other fault types are reported in the same way */
void MemManage_Handler(void) __attribute__((alias("HardFault_Handler")));
void BusFault_Handler(void) __attribute__((alias("HardFault_Handler")));
void UsageFault_Handler(void) __attribute__((alias("HardFault_Handler")));
