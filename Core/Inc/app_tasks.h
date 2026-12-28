/** app_tasks.h - FreeRTOS part of the project. */
#ifndef APP_TASKS_H
#define APP_TASKS_H

void App_Start(void);          /* creates everything, never returns */
void App_VSyncFromISR(void);   /* called by the LTDC interrupt      */

#endif
