# Simulation

| File | Content |
|---|---|
| `run.resc` | Opens the game in Renode with an LCD window |
| `disco.repl` | Board model from Renode 1.16, joined into one file |
| `player.py` | Automatic player, monitor command `play` |
| `make_offsets.sh`, `offsets.py` | Where the game state lies in RAM (made again after each build) |
| `results/` | Serial log, event list and screenshots of the runs in the report |

To repeat the automatic run without a window, make an empty folder, copy `offsets.py` into it, and type in the
Renode monitor (use full paths):

    include @<project>/Simulation/player.py
    using sysbus
    mach create "disco"
    machine LoadPlatformDescription @<project>/Simulation/disco.repl
    ltdc FramesPerVirtualSecond 60
    sysbus.usart1 CreateFileBackend @<folder>/uart.txt true
    sysbus LoadELF @<project>/build/GlacierGuardian.elf
    play 150 "<folder>" "play"

The pictures are raw RGB565, 480 x 272 pixels.
