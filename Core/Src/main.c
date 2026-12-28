/**
 * main.c - Glacier Guardian, EE-423 semester project.
 * Author: Khawaja Ibrahim Umair
 * Board: STM32F746G-DISCO (STM32F746NGH6), RTOS: FreeRTOS.
 */
#include "app_tasks.h"
#include "board.h"
#include "earth.h"
#include "render.h"

static void show_progress(int percent)
{
    Render_Loading(Board_FrameBuffer(0), percent);
}

int main(void)
{
    Board_Init();
    Board_Print("\r\nGlacier Guardian, building the ground map...\r\n");
    show_progress(0);
    Earth_Build(Board_MapMemory(), show_progress);
    Board_Print("ready\r\n");
    App_Start();
    for (;;) {}
}
