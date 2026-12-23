"""Every position on Etchez's toy, in screen pixels (1280 x 628). The painter, the Blender scene and the skin all read this."""
W, H = 1280, 628
PPU, TILT = 100.0, 11.0                 # pixels per Blender unit; how far the camera leans
BODY = (18, 9, 1262, 617)               # the red frame
BODY_R = 58
BODY_H = 0.62                           # its thickness above the desk
RED = (206, 20, 24)

# the drawing: 64 x 24 lattice points, 15 px apart
STEP, X0, Y0 = 15, 168, 124
LCD_PLAY = (150, 60, 1130, 484)
LCD_BIG = (58, 60, 1222, 598)

DIAL_X, DIAL_Y, DIAL_R = (97, 546), (1183, 546), 60        # the two white knobs
MINI_L, MINI_R, MINI_RAD = (246, 535), (1034, 535), 35     # echo, rhythm
KEYS = dict(game=(336, 509, 476, 587), play=(492, 509, 632, 587), stop=(648, 509, 788, 587), shake=(804, 509, 944, 587))
DIAL_FRAMES, MINI_FRAMES = 48, 41
DIAL_BOX, MINI_BOX = 142, 90            # strip frame sizes


def crop(center, size):
    return (int(center[0] - size / 2), int(center[1] - size / 2) - 4, int(center[0] + size / 2), int(center[1] + size / 2) - 4)
