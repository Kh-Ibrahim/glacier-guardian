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
SAT_Y, PLAY_W, ORBIT, DAY = 200, 384, 1300.0, 850.0
NAMES = ["none", "photo", "blank", "dark", "full", "sent", "hit", "safe_on",
         "safe_off", "new_orbit", "recycled", "cell", "repair", "flare",
         "lost", "mission", "sharp", "blurred", "album", "lake", "warn", "saved",
         "flooded", "boss", "bounce", "boss_hit", "boss_down", "fault", "key",
         "wrong", "fixed", "watchdog"]
KEY_X, KEY_Y = [68, 150, 232, 314], 248       # middle of the four reset keys
SCREENS = ["title", "play", "upgrade", "over", "info"]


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
    sound = open(folder + "/sound.txt", "w")       # input for sound_wav.c
    seen, t, down, held, shot = {}, 0.0, False, False, 0
    last_event, focusing, tick = 0, False, 0

    def picture(name):
        # the buffer that the LCD controller is showing right now
        addr = bus.ReadDoubleWord(0x40016800 + 0xAC)
        File.WriteAllBytes(folder + "/" + name + ".raw",
                           bus.ReadBytes(addr, 480 * 272 * 2))

    while t < float(seconds):
        monitor.Parse('emulation RunFor "%.3f"' % STEP)
        t += STEP
        tick += 1
        screen = u8(G + off["screen"])
        event = u8(G + off["event"])
        sound.write("%d %d %d %.2f %.2f %.2f %d %d %.2f %d %.0f\n" % (
            screen, event, i32(G + off["event_count"]), f32(G + off["focus"]),
            f32(G + off["shield"]), f32(G + off["flare_warn"]), u8(G + off["fault"]),
            u8(G + off["fl_active"]), f32(G + off["fl_left"]), u8(G + off["boss_on"]),
            f32(G + off["dist"])))
        name = SCREENS[screen] if screen != 1 else NAMES[event]
        if screen != 1: event = 100 + screen
        if event != last_event:
            log.write("%.2f %s score=%d battery=%d photos=%d hull=%d orbit=%d\n" % (
                t, name, i32(G + off["score"]), int(f32(G + off["battery"])),
                i32(G + off["mem_used"]), i32(G + off["hull"]), i32(G + off["orbit"])))
            log.flush()
            last_event = event
            seen[name] = seen.get(name, 0) + 1
            wait = 20 if screen == 4 else 6
        else:
            wait -= 1
        if wait == 0 and seen[name] <= 6:      # let the scene settle first
            picture("ev_%s_%d" % (name, seen[name]))
        if int(t / STEP) % 3 == 0:             # every 0.12 s, for the video
            picture("f_%05d" % shot)
            shot += 1

        if held and not (focusing and screen == 1 and f32(G + off["focus"]) < 0.8):
            if focusing and seen.get("focus", 0) < 4:    # the ring is green now
                seen["focus"] = seen.get("focus", 0) + 1
                picture("ev_focus_%d" % seen["focus"])
            button.OnGPIO(11, False)            # let go of the blue button
            held = focusing = False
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
        warned = u8(G + off["fl_active"]) and u8(G + off["fl_warned"])
        boss, fault = u8(G + off["boss_on"]), u8(G + off["fault"])
        want, target, near = x, None, 1e9
        for k in range(5):
            a = G + off["glacier"] + k * off["gl_size"]
            if not u8(a) or u8(a + off["gl_taken"]): continue
            w = f32(a + off["gl_w"])
            first = w - dist - (100 if u8(a + off["gl_lake"]) else 0)
            if lit(w) and w - dist > -8 and first < near:
                near = first
                target = (f32(a + off["gl_x"]), w, f32(a + off["gl_r"]),
                          u8(a + off["gl_lake"]))
        s = G + off["station"]
        station = u8(s) != 0
        sx, sw = f32(s + off["st_x"]), f32(s + off["st_w"])
        if station and (used or warned) and abs(sw - dist) < (200 if warned else 90): want = sx
        elif target and (used < size or target[3]): want = target[0]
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
            if not u8(a) or u8(a + off["d_bounced"]): continue
            y, vy = f32(a + off["d_y"]), f32(a + off["d_vy"])
            eta = (SAT_Y - y) / vy
            if eta < 0 or eta > 1.2: continue
            px = f32(a + off["d_x"]) + f32(a + off["d_vx"]) * eta
            if abs(px - x) < 32:
                if f32(G + off["shield"]) > 0: continue
                if batt > (18 if boss else 45) and eta < 0.45: shield = True
                if boss and batt > 18: continue        # wait and bounce it back
                want = x - 60 if px > x else x + 60
                if want < 40: want = x + 80
                if want > 344: want = x - 80

        # ---- computer upset: tap the reset keys, one each 0.4 s ----
        if fault:
            if down: touch.Release(0); down = False
            elif tick % 10 == 0:
                touch.MoveTo(KEY_X[u8(G + off["code"] + i32(G + off["code_pos"]))], KEY_Y)
                touch.Press(0); down = True
            continue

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
        if target and not held and lit(dist) and batt > 22 and (used < size or target[3]) \
                and abs(target[0] - x) < target[2]:
            eta = (target[1] - dist) / min(42.0, 27.0 + 1.5 * (i32(G + off["orbit"]) - 1))
            if 0.7 < eta < 0.86 and not boss:   # hold PHOTO for a focus shot
                button.OnGPIO(11, True)
                held = focusing = True
            elif abs(eta) < 0.12:               # or just a short press
                button.OnGPIO(11, True)
                held = True
    log.close()
    sound.close()
    print("villages %d, rocket stages %d, album %d" % (i32(G + off["villages"]),
          i32(G + off["bosses"]), bin(u8(G + off["album"])).count("1")))
    print("played %.0f s" % t)


def Bits(v, is_float):
    from System import BitConverter
    b = BitConverter.GetBytes(v)
    return BitConverter.ToSingle(b, 0) if is_float else BitConverter.ToInt32(b, 0)
