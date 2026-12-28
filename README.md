# Glacier Guardian

A CubeSat mission game for the **STM32F746G-DISCO** board (STM32F746NGH6), built with FreeRTOS.
EE-423 Embedded System Design, semester project by Khawaja Ibrahim Umair.

You fly a small satellite around the Earth. Photograph glaciers in daylight, send the photos to
ground stations, keep the battery alive, and survive debris and solar flares.

## Play it on the board

1. Connect the board to a computer with the **ST-LINK USB** port (mini USB). A drive named `DIS_F746NG` appears.
2. Copy `GlacierGuardian.bin` (in the folder `Release`) onto that drive. The board restarts with the game.
   STM32CubeProgrammer works too: open the `.bin`, address `0x08000000`, Download.
3. Optional: open the ST-LINK COM port at **115200 baud** to see the status line (score, battery, fps).

## Controls

| Input | Action |
|---|---|
| Touch the map | The satellite flies toward your finger |
| PHOTO button, or the blue push button | Take a photo |
| SHIELD button | 2.5 s of protection, costs 10 % battery |
| Tap a card | Choose an upgrade after each orbit |

## Rules in short

- Photos give 30, 20 or 10 points. Good photos in a row multiply by 2, then 3. Glaciers marked `x2` count double.
- Points count only after you fly near a **ground station** and the photo is sent.
- The camera works only in **daylight**. The battery charges only in daylight.
- Below 10 % battery the satellite enters **safe mode** until it is back above 25 %.
- With the shield on, debris gives 10 points. Without it, a hit costs one of three hull points.
- During a **solar flare**, stay inside the safe zone or use the shield.
- Each orbit has a mission with a bonus. Orbits get faster, and the ice gets smaller.

## Build

Needs `make` and the GNU Arm compiler (`arm-none-eabi-gcc`), which STM32CubeIDE also contains.

    make          # build/GlacierGuardian.elf and .bin
    make test     # tests of the game rules on the PC

In STM32CubeIDE: *File > New > Makefile Project with Existing Code*, choose this folder and the *MCU ARM GCC* toolchain.

## Simulate without a board

Install [Renode](https://renode.io) 1.16, then

    renode Simulation/run.resc

A window shows the LCD; click it to touch the screen. `Simulation/player.py` is the automatic player that made
the results in the report (see `Simulation/README.md`).

## Folders

| Folder | Content |
|---|---|
| `Core` | Game code: `game.c` rules, `render.c` and `gfx.c` drawing, `app_tasks.c` FreeRTOS tasks, `board.c` hardware |
| `Tests` | Rule tests for the PC |
| `Simulation` | Board model, scripts and results of the simulated runs |
| `Release` | Ready-made firmware |
| `Drivers`, `Middlewares`, `Utilities`, `Startup` | STMicroelectronics drivers and FreeRTOS, unchanged, under their own licences |
