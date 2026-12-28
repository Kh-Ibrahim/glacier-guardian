# Glacier Guardian

A CubeSat mission game for the **STM32F746G-DISCO** board (STM32F746NGH6), built with FreeRTOS.
EE-423 Embedded System Design semester project by **Khawaja Ibrahim Umair**, SEECS, NUST.

[![build](https://github.com/Kh-Ibrahim/glacier-guardian/actions/workflows/build.yml/badge.svg)](https://github.com/Kh-Ibrahim/glacier-guardian/actions/workflows/build.yml)

![Gameplay recorded on the simulated board](docs/demo.gif)

You fly a small satellite around the Earth. Photograph glaciers in daylight, send the photos to
ground stations, keep the battery alive, and survive debris and solar flares. On the way you save villages
from glacial floods, fill an album of real Karakoram glaciers, and fight a dead rocket stage.

| Save a village from a flood | Bounce debris at a rocket stage |
|---|---|
| ![Village saved](docs/saved_1.png) | ![Rocket stage](docs/bounce_1.png) |
| **Recover the computer** | **Choose an upgrade** |
| ![Reset keys](docs/key_1.png) | ![Upgrade cards](docs/upgrade_2.png) |

## Status

- The 48 rule tests and the drawing test pass.
- The full firmware ran for 231 s on a simulated board (Renode) at 60 frames per second, with no missed 20 ms game step.
- It has **not been run on a real board yet**, so the real drawing time and the headphone sound are still to be checked.

## Play it on the board

1. Connect the board to a computer with the **ST-LINK USB** port (mini USB). A drive named `DIS_F746NG` appears.
2. Copy `GlacierGuardian.bin` (in the folder `Release`) onto that drive. The board restarts with the game.
   STM32CubeProgrammer works too: open the `.bin`, address `0x08000000`, Download.
3. Plug headphones into the green audio jack to hear the game. To start without sound, hold the blue button
   while you press the black reset button.
4. Optional: open the ST-LINK COM port at **115200 baud** to see the status line (score, battery, fps).

## Controls

| Input | Action |
|---|---|
| Touch the map | The satellite flies toward your finger |
| PHOTO button, or the blue push button | Short press: take a photo. Hold it and let go while the ring is green: perfect photo |
| SHIELD button | 2.5 s of protection, costs 10 % battery |
| Reset keys 1 to 4 (after a radiation upset) | Tap them in the order shown |
| Tap a card | Choose an upgrade after each orbit |

## Rules in short

- Photos give 30, 20 or 10 points. Good photos in a row multiply by 2, then 3. Glaciers marked `x2` count double.
- Points count only after you fly near a **ground station** and the photo is sent.
- The camera works only in **daylight**. The battery charges only in daylight.
- Below 10 % battery the satellite enters **safe mode** until it is back above 25 %.
- With the shield on, debris gives 10 points. Without it, a hit costs one of three hull points.
- During a **solar flare**, stay inside the safe zone or use the shield.
- From orbit 2, each orbit has **one special event**. A card explains it the first time.
- **Glacial lake**: photograph it, then reach a ground station before the countdown ends.
- **Gold ring:** a real glacier. Photograph it to add it to the album.
- **Rocket stage**: use the shield to bounce its pieces back until it breaks.
- **Radiation upset**: steering is reversed or the camera freezes until you tap the reset keys.
  After 15 s a watchdog restarts the computer and costs 15 % battery.
- Each orbit has a mission with a bonus. The flight starts slowly and speeds up a little all the time, up to about twice the first speed. The ice gets smaller.

## How it works

Five FreeRTOS tasks share the work. The game rules run every 20 ms, whatever the drawing speed is.

![FreeRTOS tasks](docs/tasks.png)

- **No tearing:** two frame buffers in SDRAM, swapped by the LTDC line interrupt.
- **No missed press:** touch samples go through a queue, and the game task joins all waiting ones.
- **Sound without files:** a small synthesizer fills a circular DMA buffer for the WM8994 codec.
- **Testable rules:** `game.c` uses no registers and no FreeRTOS calls, so the same file runs in PC tests.

![Hardware blocks](docs/hardware.png)

## Build

Needs `make` and the GNU Arm compiler (`arm-none-eabi-gcc`), which STM32CubeIDE also contains.

    make          # build/GlacierGuardian.elf and .bin
    make test     # tests of the game rules and the drawing on the PC

In STM32CubeIDE: *File > New > Makefile Project with Existing Code*, choose this folder and the *MCU ARM GCC* toolchain.

## Simulate without a board

Install [Renode](https://renode.io) 1.16, then

    renode Simulation/run.resc

A window shows the LCD; click it to touch the screen. `Simulation/player.py` is the automatic player that made
the results in `Simulation/results` (see `Simulation/README.md`).

## Folders

| Folder | Content |
|---|---|
| `Core` | Game code: `game.c` rules, `render.c` and `gfx.c` drawing, `sound.c` sound, `app_tasks.c` FreeRTOS tasks, `board.c` hardware |
| `Tests` | Rule tests for the PC |
| `Simulation` | Board model, scripts and results of the simulated runs |
| `Release` | Ready-made firmware |
| `Drivers`, `Middlewares`, `Utilities`, `Startup` | STMicroelectronics drivers and FreeRTOS, unchanged, under their own licences |

## Credits

Made by Khawaja Ibrahim Umair. The board model comes from [Renode](https://renode.io).
