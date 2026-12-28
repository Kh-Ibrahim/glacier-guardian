/**
 * app_tasks.c - the four FreeRTOS tasks and how they share data.
 *
 *  TouchTask  --queue-->  GameTask  --mutex-->  RenderTask
 *                             |                     ^
 *                             +--mutex--> Telemetry | semaphore
 *                                          LTDC interrupt
 */
#include "app_tasks.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "board.h"
#include "game.h"
#include "queue.h"
#include "render.h"
#include "semphr.h"
#include "task.h"

#define TOUCH_PERIOD   pdMS_TO_TICKS(20)
#define GAME_PERIOD    pdMS_TO_TICKS(20)     /* 50 steps a second */
#define TELEM_PERIOD   pdMS_TO_TICKS(1000)

static QueueHandle_t     input_queue;  /* TouchTask to GameTask   */
static SemaphoreHandle_t game_mutex;   /* protects "game"         */
static SemaphoreHandle_t vsync_sem;    /* LCD finished a frame    */
static TaskHandle_t      task[4];

Game_t game;                           /* the one shared state    */
volatile uint32_t frames_drawn;
volatile uint32_t late_steps;          /* missed 20 ms deadlines  */

/* ---- Priority 4: read the touch panel and the blue button --- */
static void TouchTask(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    bool old_touch = false, old_photo = false, old_shield = false;

    for (;;) {
        BoardTouch_t t[2];
        int n = Board_ReadTouch(t);           /* 0, 1 or 2 fingers */
        bool photo = Board_ButtonPressed(), shield = false;
        GameInput_t in = {0};

        for (int i = 0; i < n; i++) {
            if (t[i].x < PLAY_W) {
                in.steer = true;
                in.target_x = t[i].x;
            } else if (t[i].y >= PHOTO_Y) {
                photo = true;
            } else if (t[i].y >= SHIELD_Y) {
                shield = true;
            }
        }
        /* a button acts once, when it goes from up to down */
        in.photo = photo && !old_photo;
        in.shield = shield && !old_shield;
        in.tap = n > 0 && !old_touch;
        if (in.tap) {
            in.tap_x = t[0].x;
            in.tap_y = t[0].y;
        }
        old_touch = n > 0;
        old_photo = photo;
        old_shield = shield;

        xQueueSend(input_queue, &in, 0);      /* never block here */
        vTaskDelayUntil(&wake, TOUCH_PERIOD);
    }
}

/* ---- Priority 3: advance the game by exactly 20 ms ---------- */
static void GameTask(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    GameInput_t in = {0}, msg;

    for (;;) {
        /* join all waiting samples, so that no press is lost */
        in.photo = in.shield = in.tap = false;
        while (xQueueReceive(input_queue, &msg, 0) == pdPASS) {
            in.steer = msg.steer;
            in.target_x = msg.target_x;
            in.photo |= msg.photo;
            in.shield |= msg.shield;
            if (msg.tap) {
                in.tap = true;
                in.tap_x = msg.tap_x;
                in.tap_y = msg.tap_y;
            }
        }

        xSemaphoreTake(game_mutex, portMAX_DELAY);
        /* the moment of the first tap makes every mission new */
        if (in.tap && game.screen == GS_TITLE)
            game.rng ^= xTaskGetTickCount() << 8;
        Game_Update(&game, &in, 0.020f);
        xSemaphoreGive(game_mutex);

        if (xTaskGetTickCount() - wake > GAME_PERIOD) late_steps++;
        vTaskDelayUntil(&wake, GAME_PERIOD);
    }
}

/* ---- Priority 2: draw into the hidden buffer, then swap ----- */
static void RenderTask(void *arg)
{
    (void)arg;
    static Game_t view;                /* private copy to draw    */
    int back = 1;

    for (;;) {
        /* hold the mutex only for the copy, not while drawing */
        xSemaphoreTake(game_mutex, portMAX_DELAY);
        view = game;
        xSemaphoreGive(game_mutex);

        Render_Frame(&view, Board_FrameBuffer(back));

        xSemaphoreTake(vsync_sem, 0);  /* forget an old signal    */
        Board_ShowBuffer(back);        /* takes effect at VSYNC   */
        xSemaphoreTake(vsync_sem, pdMS_TO_TICKS(50));
        back ^= 1;
        frames_drawn++;
    }
}

/* ---- Priority 1: status line on the serial port, and LED ---- */
static void TelemetryTask(void *arg)
{
    (void)arg;
    static char line[160];
    TickType_t wake = xTaskGetTickCount();
    uint32_t last = 0;

    for (;;) {
        xSemaphoreTake(game_mutex, portMAX_DELAY);
        int screen = game.screen, score = game.score;
        int batt = (int)game.battery, mem = game.mem_used;
        int hull = game.hull, orbit = game.orbit;
        bool warn = game.safe_mode;
        xSemaphoreGive(game_mutex);

        uint32_t frames = frames_drawn;
        snprintf(line, sizeof line,
                 "t=%lus scr=%d score=%d bat=%d mem=%d hull=%d "
                 "orbit=%d fps=%lu late=%lu stack=%u/%u/%u/%u\r\n",
                 (unsigned long)(xTaskGetTickCount() / 1000), screen,
                 score, batt, mem, hull, orbit,
                 (unsigned long)(frames - last),
                 (unsigned long)late_steps,
                 (unsigned)uxTaskGetStackHighWaterMark(task[0]),
                 (unsigned)uxTaskGetStackHighWaterMark(task[1]),
                 (unsigned)uxTaskGetStackHighWaterMark(task[2]),
                 (unsigned)uxTaskGetStackHighWaterMark(task[3]));
        last = frames;
        Board_Print(line);

        if (warn) Board_Led(true);     /* steady in safe mode     */
        else Board_LedToggle();        /* otherwise a heartbeat   */
        vTaskDelayUntil(&wake, TELEM_PERIOD);
    }
}

/* ---- Interrupt side: the LCD has finished showing a frame --- */
void App_VSyncFromISR(void)
{
    BaseType_t woken = pdFALSE;
    if (vsync_sem == NULL) return;
    xSemaphoreGiveFromISR(vsync_sem, &woken);
    portYIELD_FROM_ISR(woken);
}

void App_Start(void)
{
    Game_Init(&game, 0x47474D53u);

    input_queue = xQueueCreate(8, sizeof(GameInput_t));
    game_mutex = xSemaphoreCreateMutex();
    vsync_sem = xSemaphoreCreateBinary();
    configASSERT(input_queue && game_mutex && vsync_sem);

    /* stack sizes are in 32-bit words */
    xTaskCreate(TouchTask, "touch", 384, NULL, 4, &task[0]);
    xTaskCreate(GameTask, "game", 384, NULL, 3, &task[1]);
    xTaskCreate(RenderTask, "render", 768, NULL, 2, &task[2]);
    xTaskCreate(TelemetryTask, "telem", 512, NULL, 1, &task[3]);

    Board_EnableVSync();
    vTaskStartScheduler();
    configASSERT(0);                   /* only if the heap is full */
}

/* FreeRTOS calls this if a task runs over its stack */
void vApplicationStackOverflowHook(TaskHandle_t t, char *name)
{
    (void)t;
    Board_Print("STACK OVERFLOW: ");
    Board_Print(name);
    taskDISABLE_INTERRUPTS();
    for (;;) {}
}
