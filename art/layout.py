"""
Mr. Recko UZ-303 -- single source of truth for the front panel geometry.

All coordinates are in "panel pixels": a 772 x 1124 px top view of the
device (170 mm wide => 1 px = 0.2202 mm).  The same numbers drive

  * gen_art.py        -> SVG print artwork, rasterised with Inkscape
  * blender_build.py  -> 3D model rendered with Blender (Cycles)
  * the JUCE editor   -> hit areas (exported to Resources/layout.json by Blender)

Rect = (x0, y0, x1, y1).
"""

PANEL_W = 772
PANEL_H = 1124
MM_PER_PX = 170.0 / 772.0

# --------------------------------------------------------------------------
# Branding (the only thing that intentionally differs from the original)
# --------------------------------------------------------------------------
BRAND = "RECKO"          # top-left brand mark
MODEL_NAME = "Mr.Recko"  # script-style product name
MODEL_NO = "UZ-303"      # model number

# --------------------------------------------------------------------------
# Body / faceplate
# --------------------------------------------------------------------------
BODY = (2, 3, 770, 1060)          # top surface of the black plastic housing
BODY_FRONT_H_MM = 40.0            # height of the front face that the tilted camera sees
FACEPLATE = (53, 46, 721, 1000)   # brushed aluminium plate
FACEPLATE_R = 9
BLACK_PANEL = (90, 91, 682, 481)  # printed black area on the plate

# --------------------------------------------------------------------------
# Knobs: centre x, centre y, skirt radius
# --------------------------------------------------------------------------
KNOBS = {
    "volume": (165, 197, 52),
    "ctrl1":  (314, 197, 52),
    "ctrl2":  (463, 197, 52),
    "ctrl3":  (610, 197, 52),
}
KNOB_SWEEP_DEG = 300.0   # 7 o'clock .. 5 o'clock

# --------------------------------------------------------------------------
# Buttons.  style:
#   dsp   - lavender rubber key in the black panel, italic label
#   edit  - lavender rubber key in the black panel, upright label
#   key   - lavender rubber key on the silver plate
#   pad   - big grey rubber performance pad
#   ext   - dark smoked EXT SOURCE pad
# lit: does the key have a LED behind it
# --------------------------------------------------------------------------
BUTTONS = [
    # id                 rect                    label                 style   lit
    ("fx_filter",       (313, 311, 377, 347), "FILTER\n+DRIVE",      "dsp",  True),
    ("fx_pitch",        (400, 311, 462, 347), "PITCH",               "dsp",  True),
    ("fx_delay",        (484, 311, 547, 347), "DELAY",               "dsp",  True),
    ("fx_mfx",          (313, 365, 377, 400), "MFX",                 "dsp",  True),
    ("fx_vinyl",        (400, 365, 462, 400), "VINYL\nSIM",          "dsp",  True),
    ("fx_isolator",     (484, 365, 547, 400), "ISOLATOR",            "dsp",  True),
    ("start_end_level", (591, 311, 657, 347), "START/END\n/LEVEL",   "edit", True),
    ("time_bpm",        (591, 365, 657, 400), "TIME/\nBPM",          "edit", True),

    ("pattern_select",  (270, 515, 331, 552), "PATTERN\nSELECT",     "key",  True),
    ("length",          (398, 515, 462, 552), "LENGTH",              "key",  True),
    ("quantize",        (482, 515, 545, 552), "QUANTIZE",            "key",  True),
    ("tap_tempo",       (612, 513, 678, 551), "TAP\nTEMPO",          "key",  True),

    ("cancel",          (97, 612, 162, 644),  "CANCEL",              "key",  False),
    ("remain",          (182, 612, 249, 644), "REMAIN",              "key",  False),
    ("long_lofi",       (270, 614, 333, 645), "LONG/\nLO-FI",        "key",  True),
    ("stereo",          (355, 614, 417, 645), "STEREO",              "key",  True),
    ("gate",            (441, 614, 504, 645), "GATE",                "key",  True),
    ("loop",            (527, 614, 589, 645), "LOOP",                "key",  True),
    ("reverse",         (612, 614, 673, 645), "REVERSE",             "key",  True),

    ("del",             (108, 678, 152, 720), "DEL",                 "key",  True),
    ("rec",             (185, 680, 247, 718), "REC",                 "key",  True),
    ("resample",        (270, 678, 333, 721), "RE-\nSAMPLE",         "key",  True),
    ("mark",            (355, 678, 418, 721), "MARK",                "key",  True),
    ("bank_a",          (441, 679, 481, 721), "A",                   "key",  True),
    ("bank_b",          (505, 679, 545, 721), "B",                   "key",  True),
    ("bank_c",          (569, 679, 610, 721), "C",                   "key",  True),
    ("bank_d",          (634, 679, 674, 721), "D",                   "key",  True),

    ("pad1",            (95, 762, 191, 842),  "1",                   "pad",  True),
    ("pad2",            (216, 762, 313, 842), "2",                   "pad",  True),
    ("pad3",            (339, 762, 435, 842), "3",                   "pad",  True),
    ("pad4",            (461, 762, 557, 842), "4",                   "pad",  True),
    ("hold",            (582, 762, 678, 842), "HOLD",                "pad",  False),
    ("pad5",            (95, 872, 191, 952),  "5",                   "pad",  True),
    ("pad6",            (216, 872, 313, 952), "6",                   "pad",  True),
    ("pad7",            (339, 872, 435, 952), "7",                   "pad",  True),
    ("pad8",            (461, 872, 557, 952), "8",                   "pad",  True),
    ("ext_source",      (582, 872, 678, 952), "EXT\nSOURCE",         "ext",  True),
]

# 3-digit LED display (segments are drawn live by the editor)
DISPLAY = (108, 318, 286, 398)
DISPLAY_DIGITS = [(118, 322, 166, 394), (170, 322, 218, 394), (222, 322, 270, 394)]
PEAK_LED = (534, 263, 3.2)   # x, y, radius

MFX_LIST = [
    "REVERB", "TAPE ECHO", "CHORUS", "FLANGER", "PHASER", "TREMOLO/PAN",
    "DISTORTION", "OVERDRIVE", "FUZZ", "WAH", "LOW BOOST", "COMP",
    "EQUALIZER", "LO-FI", "NOISE GEN", "RADIO TUNING", "SLICER", "RING MOD",
    "CHROMATIC PS", "VOICE TRANS.", "C.CANCELER",
]
MFX_COL_X = [104, 191, 295, 386, 494, 591]
MFX_ROW_Y = [431, 445, 458, 472]


def button(bid):
    for b in BUTTONS:
        if b[0] == bid:
            return b
    raise KeyError(bid)
