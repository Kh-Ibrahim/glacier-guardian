/**
 * board.c - STM32F746G-DISCO set-up: 216 MHz clock, caches, SDRAM,
 * LCD, touch panel, button, LED, sound and serial port.
 *
 * SDRAM layout (8 MB from 0xC0000000):
 *   0xC0000000  frame buffer 0   480 x 272 x 16 bit
 *   0xC0040000  frame buffer 1
 *   0xC0100000  ground map       day and night, 384 x 768 each
 *               (and a height map while they are made)
 */
#include "board.h"

#include <string.h>
#include "app_tasks.h"
#include "sound.h"
#include "stm32746g_discovery.h"
#include "stm32746g_discovery_audio.h"
#include "stm32746g_discovery_lcd.h"
#include "stm32746g_discovery_ts.h"

#define FB_ADDR(i)  (0xC0000000u + (uint32_t)(i) * 0x40000u)
#define MAP_ADDR    0xC0100000u
#define FB_BYTES    (480u * 272u * 2u)

extern LTDC_HandleTypeDef hLtdcHandler;     /* owned by the ST BSP */
extern SAI_HandleTypeDef haudio_out_sai;
static UART_HandleTypeDef uart;
static bool touch_ok;
static bool sound_ok;
/* 32-byte alignment: one data cache line */
static int16_t sound[2 * 2 * SOUND_FRAMES] __attribute__((aligned(32)));
static volatile int free_half;
static volatile uint32_t next_buffer;       /* 0 = nothing to swap */

static void Fail(void)
{
    /* fast blinking LED: a peripheral did not start */
    for (;;) {
        BSP_LED_Toggle(LED1);
        HAL_Delay(80);
    }
}

/* 25 MHz crystal -> PLL -> 216 MHz core, APB1 54 MHz, APB2 108 MHz */
static void ClockConfig(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = 25;
    osc.PLL.PLLN = 432;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = 9;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) Fail();
    if (HAL_PWREx_EnableOverDrive() != HAL_OK) Fail();   /* for 216 MHz */

    clk.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                    RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV4;
    clk.APB2CLKDivider = RCC_HCLK_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_7) != HAL_OK) Fail();
}

/*
 * SDRAM as normal, write-through memory. The CPU gets fast cached reads,
 * and every pixel it writes reaches SDRAM, where the LTDC reads it.
 */
static void MpuConfig(void)
{
    MPU_Region_InitTypeDef r = {0};

    HAL_MPU_Disable();
    r.Enable = MPU_REGION_ENABLE;
    r.Number = MPU_REGION_NUMBER0;
    r.BaseAddress = 0xC0000000;
    r.Size = MPU_REGION_SIZE_8MB;
    r.AccessPermission = MPU_REGION_FULL_ACCESS;
    r.TypeExtField = MPU_TEX_LEVEL0;
    r.IsCacheable = MPU_ACCESS_CACHEABLE;
    r.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;
    r.IsShareable = MPU_ACCESS_NOT_SHAREABLE;
    r.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
    HAL_MPU_ConfigRegion(&r);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

void Board_Init(void)
{
    MpuConfig();
    SCB_EnableICache();
    SCB_EnableDCache();
    HAL_Init();
    BSP_LED_Init(LED1);
    ClockConfig();
    BSP_PB_Init(BUTTON_KEY, BUTTON_MODE_GPIO);

    uart.Init.BaudRate = 115200;
    uart.Init.WordLength = UART_WORDLENGTH_8B;
    uart.Init.StopBits = UART_STOPBITS_1;
    uart.Init.Parity = UART_PARITY_NONE;
    uart.Init.Mode = UART_MODE_TX_RX;
    uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    uart.Init.OverSampling = UART_OVERSAMPLING_16;
    BSP_COM_Init(COM1, &uart);

    /* BSP_LCD_Init also starts the SDRAM controller */
    if (BSP_LCD_Init() != LCD_OK) Fail();
    memset((void *)FB_ADDR(0), 0, FB_BYTES);
    memset((void *)FB_ADDR(1), 0, FB_BYTES);
    BSP_LCD_LayerRgb565Init(0, FB_ADDR(0));
    BSP_LCD_DisplayOn();

    touch_ok = BSP_TS_Init(480, 272) == TS_OK;
    Board_Print(touch_ok ? "touch: ok\r\n" : "touch: NOT FOUND\r\n");

    /* hold the blue button during a reset to start without sound */
    if (!Board_ButtonPressed())
        sound_ok = BSP_AUDIO_OUT_Init(OUTPUT_DEVICE_HEADPHONE, 65,
                                      SOUND_RATE) == AUDIO_OK;
    Board_Print(sound_ok ? "sound: ok\r\n" : "sound: off\r\n");
}

uint16_t *Board_FrameBuffer(int i) { return (uint16_t *)FB_ADDR(i); }
uint16_t *Board_MapMemory(void) { return (uint16_t *)MAP_ADDR; }

/* ---- Tear-free swap: done by the interrupt after the last line ---- */

void Board_EnableVSync(void)
{
    /* priority 6 may use the FreeRTOS "FromISR" calls */
    HAL_NVIC_SetPriority(LTDC_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(LTDC_IRQn);
    /* line 284 is the first one after the picture */
    HAL_LTDC_ProgramLineEvent(&hLtdcHandler, 284);
}

void Board_ShowBuffer(int i) { next_buffer = FB_ADDR(i); }

void LTDC_IRQHandler(void) { HAL_LTDC_IRQHandler(&hLtdcHandler); }

void HAL_LTDC_LineEventCallback(LTDC_HandleTypeDef *ltdc)
{
    if (next_buffer) {
        LTDC_LAYER(ltdc, 0)->CFBAR = next_buffer;
        ltdc->Instance->SRCR = LTDC_SRCR_IMR;    /* use it now */
        next_buffer = 0;
        App_VSyncFromISR();
    }
    HAL_LTDC_ProgramLineEvent(ltdc, 284);        /* arm it again */
}

/* ---- Sound: DMA2 plays the buffer in a circle through SAI2 and
 * the WM8994 codec, and interrupts after each half ---- */

void Board_StartSound(void)
{
    if (!sound_ok) return;
    BSP_AUDIO_OUT_SetAudioFrameSlot(CODEC_AUDIOFRAME_SLOT_02);
    HAL_NVIC_SetPriority(AUDIO_OUT_SAIx_DMAx_IRQ, 7, 0);
    BSP_AUDIO_OUT_Play((uint16_t *)sound, sizeof sound);
}

int16_t *Board_SoundHalf(void)
{
    return sound + free_half * 2 * SOUND_FRAMES;
}

/* move new samples from the data cache to RAM, where DMA reads */
void Board_SoundReady(int16_t *half)
{
    SCB_CleanDCache_by_Addr((uint32_t *)half, sizeof sound / 2);
}

void AUDIO_OUT_SAIx_DMAx_IRQHandler(void)
{
    HAL_DMA_IRQHandler(haudio_out_sai.hdmatx);
}

void BSP_AUDIO_OUT_HalfTransfer_CallBack(void)
{
    free_half = 0;
    App_SoundFromISR();
}

void BSP_AUDIO_OUT_TransferComplete_CallBack(void)
{
    free_half = 1;
    App_SoundFromISR();
}

/* ---- Inputs and outputs ---- */

int Board_ReadTouch(BoardTouch_t out[2])
{
    TS_StateTypeDef ts = {0};

    if (!touch_ok || BSP_TS_GetState(&ts) != TS_OK) return 0;
    int n = ts.touchDetected > 2 ? 2 : ts.touchDetected;
    for (int i = 0; i < n; i++) {
        out[i].x = ts.touchX[i];
        out[i].y = ts.touchY[i];
    }
    return n;
}

bool Board_ButtonPressed(void) { return BSP_PB_GetState(BUTTON_KEY) != 0; }

void Board_Led(bool on)
{
    if (on) BSP_LED_On(LED1);
    else BSP_LED_Off(LED1);
}

void Board_LedToggle(void) { BSP_LED_Toggle(LED1); }

void Board_Print(const char *s)
{
    HAL_UART_Transmit(&uart, (uint8_t *)s, (uint16_t)strlen(s), 100);
}
