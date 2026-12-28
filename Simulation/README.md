# Simulation

| File | Content |
|---|---|
| `run.resc` | Opens the game in Renode with an LCD window |
| `disco.repl` | Board model from Renode 1.16, joined into one file |
| `player.py` | Automatic player, monitor command `play` |
| `make_offsets.sh`, `offsets.py` | Where the game state lies in RAM (made again after each build) |
| `sound_wav.c` | Turns the notes of a run (`sound.txt`) into sound, with the `sound.c` of the game |
| `results/` | Serial log and event list of two runs, one that aims and one that does not |

To repeat the automatic run without a window, make an empty folder, copy `offsets.py` into it, and type in the
Renode monitor (use full paths):

    include @<project>/Simulation/player.py
    using sysbus
    mach create "disco"
    machine LoadPlatformDescription @<project>/Simulation/disco.repl
    ltdc FramesPerVirtualSecond 60
    sysbus.usart1 CreateFileBackend @<folder>/uart.txt true
    sysbus LoadELF @<project>/build/GlacierGuardian.elf
    play 250 "<folder>" "play"

The simulator has no audio codec, so the firmware reports `sound: off` and plays on without sound.
The pictures are raw RGB565, 480 x 272 pixels.
