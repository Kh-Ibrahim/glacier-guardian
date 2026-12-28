/**
 * main.c - Glacier Guardian, EE-423 semester project.
 * Author: Khawaja Ibrahim Umair
 * Board: STM32F746G-DISCO (STM32F746NGH6), RTOS: FreeRTOS.
 */
#include "app_tasks.h"
#include "board.h"
#include "render.h"

int main(void)
{
    Board_Init();
    Board_Print("\r\nGlacier Guardian, building the ground map...\r\n");
    Render_BuildMaps(Board_MapMemory());
    Board_Print("ready\r\n");
    App_Start();
    for (;;) {}
}
