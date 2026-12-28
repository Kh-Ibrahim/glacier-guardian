/** app_tasks.h - FreeRTOS part of the project. */
#ifndef APP_TASKS_H
#define APP_TASKS_H

void App_Start(void);          /* creates everything, never returns */
void App_VSyncFromISR(void);
void App_SoundFromISR(void);   /* called by the audio DMA         */   /* called by the LTDC interrupt      */

#endif
