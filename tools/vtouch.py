#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Virtual multitouch screen (uinput) for testing Dormer's touch handling without a touchscreen.

Creates a screen-mapped touchscreen (INPUT_PROP_DIRECT, multitouch protocol B), plays one gesture, then removes
the device. Coordinates are SCREEN pixels.

Usage: vtouch.py draw X0 Y0 X1 Y1 [STEPS]          one finger, straight line
       vtouch.py pan X0 Y0 X1 Y1 [STEPS]           two fingers 60 px apart moving together (centre X0,Y0 -> X1,Y1)
       vtouch.py pinch CX CY D0 D1 [STEPS]         two fingers around CX,CY, from D0 to D1 px apart
       vtouch.py late X0 Y0 X1 Y1 [STEPS]          one finger lands, moves 6 steps, then a second finger joins
                                                   60 px to its right and both pan to X1,Y1 (a pan started a
                                                   little late, as people do)
Use tools/livetest.py first so Dormer is the active window; livetest --info prints the window origin.
"""
import fcntl, os, struct, sys, time

EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
ABS_X, ABS_Y = 0, 1
ABS_MT_SLOT, ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID = 0x2F, 0x35, 0x36, 0x39
BTN_TOUCH, BTN_TOOL_FINGER, BTN_TOOL_DOUBLETAP = 0x14A, 0x145, 0x14D
UI_SET_EVBIT, UI_SET_KEYBIT, UI_SET_ABSBIT, UI_SET_PROPBIT = 0x40045564, 0x40045565, 0x40045567, 0x4004556E
UI_DEV_SETUP, UI_ABS_SETUP, UI_DEV_CREATE, UI_DEV_DESTROY = 0x405C5503, 0x401C5504, 0x5501, 0x5502
INPUT_PROP_DIRECT = 1
SCALE = 10
W, H = int(os.environ.get("VINPUT_W", 1920)), int(os.environ.get("VINPUT_H", 1080))


class Touch:
    def __init__(self):
        self.fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        fcntl.ioctl(self.fd, UI_SET_EVBIT, EV_KEY)
        for k in (BTN_TOUCH, BTN_TOOL_FINGER, BTN_TOOL_DOUBLETAP):
            fcntl.ioctl(self.fd, UI_SET_KEYBIT, k)
        fcntl.ioctl(self.fd, UI_SET_EVBIT, EV_ABS)
        res = int(SCALE * 3.78)
        for code, mx, r in ((ABS_X, W * SCALE - 1, res), (ABS_Y, H * SCALE - 1, res),
                            (ABS_MT_POSITION_X, W * SCALE - 1, res), (ABS_MT_POSITION_Y, H * SCALE - 1, res),
                            (ABS_MT_SLOT, 9, 0), (ABS_MT_TRACKING_ID, 65535, 0)):
            fcntl.ioctl(self.fd, UI_SET_ABSBIT, code)
            fcntl.ioctl(self.fd, UI_ABS_SETUP, struct.pack("HHiiiiii", code, 0, 0, 0, mx, 0, 0, r))
        fcntl.ioctl(self.fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT)
        fcntl.ioctl(self.fd, UI_DEV_SETUP, struct.pack("HHHH80sI", 0x03, 0x1234, 0x5679, 1, b"dormer-test-touch", 0))
        fcntl.ioctl(self.fd, UI_DEV_CREATE)
        self.ids = {}
        self.next_id = 1
        time.sleep(1.0)

    def emit(self, t, c, v):
        now = time.time()
        os.write(self.fd, struct.pack("qqHHi", int(now), int((now % 1) * 1e6), t, c, v))

    def syn(self):
        self.emit(EV_SYN, 0, 0)
        time.sleep(0.012)

    def frame(self, fingers):
        """fingers: {slot: (x, y) or None (lifted)}; sends one frame."""
        for slot, xy in fingers.items():
            self.emit(EV_ABS, ABS_MT_SLOT, slot)
            if xy is None:
                if slot in self.ids:
                    self.emit(EV_ABS, ABS_MT_TRACKING_ID, -1)
                    del self.ids[slot]
                continue
            if slot not in self.ids:
                self.ids[slot] = self.next_id
                self.next_id += 1
                self.emit(EV_ABS, ABS_MT_TRACKING_ID, self.ids[slot])
            self.emit(EV_ABS, ABS_MT_POSITION_X, int(xy[0] * SCALE))
            self.emit(EV_ABS, ABS_MT_POSITION_Y, int(xy[1] * SCALE))
        n = len(self.ids)
        first = next((fingers[s] for s in sorted(self.ids) if fingers.get(s)), None)
        if first:
            self.emit(EV_ABS, ABS_X, int(first[0] * SCALE))
            self.emit(EV_ABS, ABS_Y, int(first[1] * SCALE))
        self.emit(EV_KEY, BTN_TOUCH, 1 if n else 0)
        self.emit(EV_KEY, BTN_TOOL_FINGER, 1 if n == 1 else 0)
        self.emit(EV_KEY, BTN_TOOL_DOUBLETAP, 1 if n == 2 else 0)
        self.syn()

    def close(self):
        time.sleep(0.2)
        fcntl.ioctl(self.fd, UI_DEV_DESTROY)
        os.close(self.fd)


def lerp(a, b, t):
    return a + (b - a) * t


def main(a):
    if len(a) < 5 or a[0] not in ("draw", "pan", "pinch", "late"):
        sys.exit(__doc__)
    v = list(map(float, a[1:5]))
    steps = int(a[5]) if len(a) > 5 else 30
    t = Touch()
    try:
        if a[0] == "draw":
            for i in range(steps + 1):
                t.frame({0: (lerp(v[0], v[2], i / steps), lerp(v[1], v[3], i / steps))})
            t.frame({0: None})
        elif a[0] == "pan":
            for i in range(steps + 1):
                cx, cy = lerp(v[0], v[2], i / steps), lerp(v[1], v[3], i / steps)
                t.frame({0: (cx - 30, cy), 1: (cx + 30, cy)})
            t.frame({0: None, 1: None})
        elif a[0] == "pinch":
            cx, cy = v[0], v[1]
            for i in range(steps + 1):
                d = lerp(v[2], v[3], i / steps) / 2
                t.frame({0: (cx - d, cy), 1: (cx + d, cy)})
            t.frame({0: None, 1: None})
        else:  # late
            x, y = v[0], v[1]
            for i in range(7):
                t.frame({0: (x + i * 4, y + i * 2)})
            x0, y0 = x + 24, y + 12
            for i in range(steps + 1):
                cx, cy = lerp(x0, v[2], i / steps), lerp(y0, v[3], i / steps)
                t.frame({0: (cx, cy), 1: (cx + 60, cy)})
            t.frame({1: None})
            time.sleep(0.1)
            t.frame({0: (v[2] + 10, v[3] + 10)})  # the remaining finger moves a little: must not draw
            t.frame({0: None})
    finally:
        t.close()


if __name__ == "__main__":
    main(sys.argv[1:])
