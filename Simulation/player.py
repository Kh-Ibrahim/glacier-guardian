# player.py - an automatic player for the simulated board.
#
# It runs inside Renode. It looks at the game state in RAM, as a person
# looks at the screen, and answers only through the board's own inputs:
# the FT5336 touch panel on I2C3 and the blue button on pin PI11.
# Monitor command: play <seconds> <output folder> [play | idle | careless]
import os
from System import Array, Byte
from System.IO import File

STEP = 0.04          # simulated seconds between two decisions
SAT_Y, PLAY_W, ORBIT, DAY = 200, 384, 1600.0, 1000.0
NAMES = ["none", "photo", "blank", "dark", "full", "sent", "hit", "safe_on",
         "safe_off", "new_orbit", "recycled", "cell", "repair", "flare",
         "lost", "mission"]
SCREENS = ["title", "play", "upgrade", "over"]


def mc_play(seconds, folder, mode="play"):
    off = {}
    exec(open(folder + "/offsets.py").read(), off)
    machine = [m for m in emulationManager.Instance.CurrentEmulation.Machines][0]
    bus = machine.SystemBus
    touch = machine["sysbus.i2c3.touchscreen"]
    button = machine["sysbus.gpioPortI"]
    G = off["GAME"]

    def i32(a): return Bits(bus.ReadDoubleWord(a), False)
    def f32(a): return Bits(bus.ReadDoubleWord(a), True)
    def u8(a): return int(bus.ReadByte(a))
    def lit(w): return w % ORBIT < DAY

    log = open(folder + "/events.txt", "w")
    seen, t, down, held, shot = {}, 0.0, False, False, 0
    last_event = 0

    def picture(name):
        # the buffer that the LCD controller is showing right now
        addr = bus.ReadDoubleWord(0x40016800 + 0xAC)
        File.WriteAllBytes(folder + "/" + name + ".raw",
                           bus.ReadBytes(addr, 480 * 272 * 2))

    while t < float(seconds):
        monitor.Parse('emulation RunFor "%.3f"' % STEP)
        t += STEP
        screen = u8(G + off["screen"])
        event = u8(G + off["event"])
        name = SCREENS[screen] if screen != 1 else NAMES[event]
        if screen != 1: event = 100 + screen
        if event != last_event:
            log.write("%.2f %s score=%d battery=%d photos=%d hull=%d orbit=%d\n" % (
                t, name, i32(G + off["score"]), int(f32(G + off["battery"])),
                i32(G + off["mem_used"]), i32(G + off["hull"]), i32(G + off["orbit"])))
            log.flush()
            last_event = event
            seen[name] = seen.get(name, 0) + 1
            wait = 6
        else:
            wait -= 1
        if wait == 0 and seen[name] <= 3:      # let the scene settle first
            picture("ev_%s_%d" % (name, seen[name]))
        if int(t / STEP) % 3 == 0:             # every 0.12 s, for the video
            picture("f_%05d" % shot)
            shot += 1

        if held:                                # let go of the blue button
            button.OnGPIO(11, False)
            held = False
        if mode == "idle" and screen == 1:
            if down: touch.Release(0); down = False
            continue
        if screen != 1:                         # title, upgrade, game over
            if down: touch.Release(0); down = False
            elif f32(G + off["time"]) > 2.0 and screen != 3:
                touch.MoveTo(240, 150); touch.Press(0); down = True
            continue

        if mode == "careless":                  # photo after photo
            if int(t / STEP) % 40 == 0:
                button.OnGPIO(11, True)
                held = True
            continue

        # ---- read the scene ----
        dist, x = f32(G + off["dist"]), f32(G + off["sat_x"])
        batt, used = f32(G + off["battery"]), i32(G + off["mem_used"])
        size = i32(G + off["mem_size"])
        want, target, near = x, None, 1e9
        for k in range(4):
            a = G + off["glacier"] + k * off["gl_size"]
            if not u8(a) or u8(a + off["gl_taken"]): continue
            w = f32(a + off["gl_w"])
            if lit(w) and w - dist > -8 and w - dist < near:
                near = w - dist
                target = (f32(a + off["gl_x"]), w, f32(a + off["gl_r"]))
        s = G + off["station"]
        station = u8(s) != 0
        sx, sw = f32(s + off["st_x"]), f32(s + off["st_w"])
        if station and used and abs(sw - dist) < 90: want = sx
        elif target and used < size: want = target[0]
        elif station: want = sx
        p = G + off["pickup"]
        if u8(p) and 40 < f32(p + off["p_y"]) < 205 and batt < 70:
            want = f32(p + off["p_x"])
        if f32(G + off["flare_warn"]) > 0 or f32(G + off["flare"]) > 0:
            want = f32(G + off["flare_x"])

        # ---- debris ahead: shield if there is power, else step aside ----
        shield = False
        for k in range(8):
            a = G + off["debris"] + k * off["d_size"]
            if not u8(a): continue
            y, vy = f32(a + off["d_y"]), f32(a + off["d_vy"])
            eta = (SAT_Y - y) / vy
            if eta < 0 or eta > 0.9: continue
            px = f32(a + off["d_x"]) + f32(a + off["d_vx"]) * eta
            if abs(px - x) < 32:
                if batt > 45 and eta < 0.4 and f32(G + off["shield"]) <= 0: shield = True
                want = x - 60 if px > x else x + 60
                if want < 40: want = x + 80
                if want > 344: want = x - 80

        # ---- act through the touch panel and the button ----
        if shield:
            if down: touch.Release(0); down = False
            touch.MoveTo(432, 180)
        elif abs(want - x) < 4:
            if down: touch.Release(0); down = False
            touch.MoveTo(int(x), 120)
        else:
            touch.MoveTo(int(max(5, min(378, want))), 120)
        if shield or abs(want - x) >= 4:
            if not down: touch.Press(0); down = True
        if (target and lit(dist) and abs(target[1] - dist) < 5 and used < size
                and abs(target[0] - x) < target[2] and batt > 22):
            button.OnGPIO(11, True)
            held = True
    log.close()
    print("played %.0f s" % t)


def Bits(v, is_float):
    from System import BitConverter
    b = BitConverter.GetBytes(v)
    return BitConverter.ToSingle(b, 0) if is_float else BitConverter.ToInt32(b, 0)
