# Glacier Guardian: "make" builds build/GlacierGuardian.elf and .bin
# "make test" runs the rule tests on the PC
TARGET := build/GlacierGuardian
CROSS  ?= arm-none-eabi-
CC     := $(CROSS)gcc
# fpv4 instructions run on the F746 too; the simulator knows no fpv5 ones
CPU    := -mcpu=cortex-m7 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard

APP  := $(wildcard Core/Src/*.c)
LIB  := $(addprefix Drivers/STM32F7xx_HAL_Driver/Src/stm32f7xx_, hal.c \
          hal_cortex.c hal_rcc.c hal_rcc_ex.c hal_gpio.c hal_pwr.c \
          hal_pwr_ex.c hal_flash.c hal_flash_ex.c hal_dma.c hal_dma_ex.c \
          hal_dma2d.c hal_ltdc.c hal_ltdc_ex.c hal_sdram.c ll_fmc.c \
          hal_i2c.c hal_i2c_ex.c hal_uart.c hal_uart_ex.c \
          hal_sai.c hal_sai_ex.c) \
        $(wildcard Drivers/BSP/STM32746G-Discovery/*.c Drivers/BSP/Components/ft5336/*.c \
          Drivers/BSP/Components/wm8994/*.c) \
        $(wildcard Middlewares/FreeRTOS/*.c)
# the ST LCD driver includes the font tables itself
INC  := -ICore/Inc -IDrivers/STM32F7xx_HAL_Driver/Inc -IDrivers/CMSIS/Include \
        -IDrivers/CMSIS/Device -IDrivers/BSP/STM32746G-Discovery -IUtilities/Fonts \
        -IMiddlewares/FreeRTOS -IMiddlewares/FreeRTOS/include

CFLAGS := $(CPU) -DSTM32F746xx -DUSE_HAL_DRIVER -DUSE_STM32746G_DISCO \
          $(INC) -std=gnu11 -O2 -g -ffunction-sections -fdata-sections
LDFLAGS := $(CPU) -TStartup/STM32F746NGHx_FLASH.ld --specs=nano.specs \
           --specs=nosys.specs -Wl,--gc-sections -Wl,-Map=$(TARGET).map -lm

OBJ := $(addprefix build/, $(APP:.c=.o) $(LIB:.c=.o) \
         Startup/startup_stm32f746xx.o)

all: $(TARGET).bin
$(TARGET).bin: $(TARGET).elf
	$(CROSS)objcopy -O binary $< $@
	$(CROSS)size $<
$(TARGET).elf: $(OBJ)
	$(CC) $(OBJ) $(LDFLAGS) -o $@
build/Core/%.o: Core/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wall -Wextra -MMD -c $< -o $@
build/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -w -MMD -c $< -o $@
build/%.o: %.s
	@mkdir -p $(@D)
	$(CC) $(CPU) -c $< -o $@

test:
	@mkdir -p build
	gcc -std=gnu11 -Wall -Wextra -ICore/Inc Tests/test_game.c Core/Src/game.c -lm -o build/test_game
	./build/test_game
	gcc -O1 -std=gnu11 -Wall -Wextra -ICore/Inc -IUtilities/Fonts Tests/test_draw.c Core/Src/game.c \
	  Core/Src/render.c Core/Src/earth.c Core/Src/gfx.c $(foreach n,8 12 16 20 24,Utilities/Fonts/font$(n).c) -lm -o build/test_draw
	./build/test_draw
clean:
	rm -rf build
-include $(OBJ:.o=.d)
.PHONY: all test clean
