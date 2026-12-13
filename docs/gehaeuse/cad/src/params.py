"""All parameters of the wMBusScope Heltec V4 desk enclosure, in one place.

Units: millimetres and degrees.

Source tags (see SOURCES.md for the documents):
  [STEP]  measured in Heltec's official 3D model HTIT-WB32LAF_V4.3.1.step (vendor/)
  [DWG]   Heltec V4.2.0 / V4.3.1 datasheet dimension drawing (identical in both revisions)
  [SCH]   Heltec V4.2 / V4.3 schematics
  [EST]   estimated from drawing pixels or photos - verify with calipers
  [ASM]   design assumption / engineering choice (free to change)
  [CALC]  derived by calculation (see VALIDATION.md)

Coordinate frames
-----------------
Board frame "B" (same as the vendor STEP): X along the board from the USB end towards the
LoRa antenna tip (X = 0 is header pin 1, the PCB USB edge is at X = -1.27), Y across the board
(+Y = PRG button / header J3 side = rear of the device, -Y = RST side = front, facing the
user), Z = 0 on the PCB top surface (display side), +Z up out of the display.

World frame "W": X as B, Y horizontal towards the rear, Z up, Z = 0 on the desk.  The board
frame is tilted by TILT_DEG about X (front edge low) and lifted by board_lift():
    W = Pos(0, 0, lift) * Rot(X = TILT_DEG) * B
"""
from math import cos, radians, sin

# =============================================================================================
# 1. Board (Heltec WiFi LoRa 32 V4.2 / V4.3 / V4.3.1 - mechanically identical)
# =============================================================================================
PCB_X0 = -1.27            # [STEP] USB-end edge
PCB_X1 = 50.419           # [STEP] antenna-nose tip
PCB_XSTEP = 46.609        # [STEP] end of the full-width section (47.88 from the USB edge, [DWG])
PCB_HALF_W = 12.70        # [STEP][DWG] 25.40 wide
PCB_NOSE_HALF_W = 8.89    # [STEP] width after the 3.81 step
PCB_TIP_HALF_W = 5.08     # [STEP] tip flat (3.81 x 45 deg chamfers, [DWG])
PCB_USB_CHAMFER = 2.159   # [STEP][DWG] 2.16 x 45 deg corner chamfers at the USB end
PCB_T = 1.60              # [DWG] 1.60 nominal ([STEP] models 1.559)

# OLED display and Heltec's plastic display bracket ("Displayschutz")
BRACKET_X0, BRACKET_X1 = 13.61, 46.61   # [DWG] 33.00 long, ends at the 47.88 line
BRACKET_HALF_W = 9.30                    # [DWG] 18.60 wide, centred in Y [EST +-0.2]
BRACKET_H = 5.50                         # [DWG] bracket top above the PCB top (tallest part)
WINDOW_CX, WINDOW_CY = 30.11, 1.40       # [EST] bracket window centre (offset 1.4 to +Y)
WINDOW_L, WINDOW_W = 22.00, 11.40        # [DWG] bracket window (visible OLED area)
GLASS_DEPTH = 1.30                       # [EST] OLED glass below the bracket top
FPC_ANT_CLEAR = 0.60                     # [ASM] extra clearance for the 2.4 GHz FPC antenna
                                         #       glued to the bracket's USB-end and +Y sides [DWG photo]

# USB-C receptacle (mid-mount, centred)
USB_X0, USB_X1 = -2.243, 5.358    # [STEP] front face 0.97 beyond the PCB edge
USB_HALF_W = 4.47                 # [DWG] 8.94 wide
USB_Z0, USB_Z1 = -0.701, 3.204    # [STEP]
USB_ZC = 1.25                     # [STEP] opening centre (middle of the shell)

# Tact switches (top-actuated, 3.3 x 4.2 x 2.5)
BTN_X = 2.159                     # [STEP][DWG] 3.43 from the USB edge
BTN_Y = 7.906                     # [STEP][DWG] 15.81 apart; PRG (GPIO0) at +Y, RST at -Y [SCH]
BTN_TOP = 2.52                    # [STEP]
BTN_HALF = (2.325, 1.65)          # [STEP] body half size X, Y
BTN_TRAVEL = 0.25                 # [ASM] typical travel of this switch class - verify

# LEDs (0603, top side)
LED_STATUS = (7.351, -8.600)      # [STEP][SCH] LED3, white, GPIO35 (wMBusScope status LED)
LED_CHARGE = (7.351, -7.212)      # [STEP][SCH] LED2, charge indicator (not shown, no battery)
LED_TOP = 0.605                   # [STEP]

# Antenna connectors
LORA_IPEX = (47.46, 50.56, -1.50, 1.50, 1.26)     # [STEP] E3, top side, x0 x1 y0 y1 ztop
WIFI_IPEX = (14.109, 17.109, 1.549, 4.649, -2.819)  # [STEP] E2, bottom side, x0 x1 y0 y1 zbottom
UFL_MATED_H = 2.5                 # [ASM] U.FL plug height above its connector base (incl. cable)

# Bottom side envelope (deepest parts)
BOTTOM_DEPTH = 3.60               # [STEP][DWG] GNSS connector, 10.70 - 7.10
BOTTOM_KEEP_HALF_W = 9.60         # [STEP] all bottom-side parts lie within |Y| < 9.56 ...
BOTTOM_EDGE_FREE = 10.2           # [STEP] ... so the strip |Y| > 10.2 is free (header pads only)
TOP_EDGE_FREE = 10.2              # [STEP] top side: R48/C16/R34 reach |Y| = 10.04

# =============================================================================================
# 2. Enclosure form
# =============================================================================================
TILT_DEG = 15.0           # [ASM] top surface (and board) tilt towards the user
WALL = 2.0                # [ASM] side walls (5 perimeters of 0.4 mm)
FLOOR_T = 2.0             # [ASM] bottom
LID_T = 2.0               # [ASM] lid plate (10 layers of 0.2 mm)
TOP_Z = BRACKET_H + 0.20 + 0.80   # [CALC] lid top surface in B: bracket + 0.2 air + 0.8 skin = 6.5

# outer extents on the top plane (board frame, along the slope)
X_IN0 = -2.40             # [CALC] left inner wall: 0.16 behind the USB-C face
X_IN1 = 58.50             # [ASM] right inner wall: room for the LoRa pigtail around the nose
Y_IN_FRONT = -22.50       # [ASM] front inner wall: RST tongue anchor >= 1.5 mm full plate (mirror of the rear)
Y_IN_REAR = 26.70        # [ASM] rear inner wall: rear strip carries the logo; room to insert the SMA jacks
                          #       from inside and for the U.FL pigtails
R_CORNER = 5.0            # [ASM] vertical corner radius (outer)
R_TOP_EDGE = 1.0          # [ASM] outer top edge round
CH_BOTTOM = 0.5           # [ASM] bottom edge chamfer (counters elephant's foot)
BOARD_FLOOR_CLEAR = 1.5   # [ASM] lowest board part above the floor

# =============================================================================================
# 3. Tolerances (ASA, 0.4 mm nozzle, 0.2 mm layers)
# =============================================================================================
FIT_SLIDE = 0.15          # [ASM] sliding fit per side (lid plate in its opening)
FIT_PCB = 0.15            # [ASM] PCB edge to its stops per side
FIT_PCB_Z = 0.10          # [ASM] PCB thickness slot play
FIT_PART = 0.40           # [ASM] clearance to components that must never touch
ASA_SHRINK = 0.5          # [ASM] % linear shrink (compensate in the slicer, not in the model)

# =============================================================================================
# 4. Board retention (in the base)
# =============================================================================================
# rigid hooks on the front edge (-Y), elastic snap arms on the rear edge (+Y)
HOOK_X = (9.0, 38.0)              # [ASM] front hook centres (free edge strip, between header pads)
HOOK_W = 5.0                      # [ASM]
HOOK_OVERLAP = 0.70               # [ASM] hook over the PCB top (edge strip is free to 10.2)
HOOK_T = 1.2                      # [ASM] hook thickness above the PCB
POST_T = 2.2                      # [ASM] post thickness behind the PCB edge
SNAP_X = (3.5, 31.0)              # [ASM] rear snap arm centres (clear of the Wi-Fi SMA)
SNAP_W = 6.0                      # [ASM]
SNAP_T = 1.2                      # [CALC] arm thickness (strain < 1 %)
SNAP_L = 20.0                     # [CALC] arm root (pedestal top) -> hook
SNAP_RIB_H = 9.0                  # [CALC] back rib to ~mid-height: free bending length 11
SNAP_RIB_D = 4.0                  # [ASM] rib depth at the pedestal (behind the arm, away from the board)
SNAP_RIB_T = 1.6                  # [ASM] rib thickness across the arm (4 lines), centred on the arm
SNAP_OVERLAP = 0.50               # [CALC] latch overlap on the PCB top
SNAP_HOOK_H = 1.4                 # [ASM] hook height above the PCB top
SNAP_LEAD_DEG = 35.0              # [ASM] lead-in ramp from the arm axis
SNAP_BACK_CLEAR = 1.5             # [CALC] free space behind the arm for deflection (> 0.65)
SHOULDER_STOP_T = 2.5             # [CALC] X depth of the shoulder stop at the nose step (front side only:
                                  #       the rear side is the SMA insertion path)
SHOULDER_FOOT_L = 5.0             # [CALC] foot of the shoulder stops under the board edge strip
SHOULDER_Y_CLEAR = 0.70           # [ASM] stop starts 0.7 outside the nose edge (bracket ends at |Y| 9.30)
SLOT_MIN = 0.70                   # [ASM] smallest slot that prints open with a 0.4 nozzle (> 1.5 lines)
PAD_W = 2.5                       # [ASM] support pads under the PCB edge strip
STOP_W = 1.0                      # [ASM] X stops at both board ends

# =============================================================================================
# 5. Lid latch (lid arms -> catches on the base walls)
# =============================================================================================
LATCH_FRONT_X = (16.0, 44.0)      # [ASM] on the front wall
LATCH_REAR_X = (24.0, 35.0)       # [ASM] on the rear wall (between the SMA bosses)
LATCH_W = 7.0                     # [ASM]
LATCH_T_TIP = 1.6                 # [CALC] arm thickness at the hook ...
LATCH_T_ROOT = 2.0                # [CALC] ... and at the plate.  Round 9: the 1.0 mm arms of the second test
                                  #       print broke along a layer exactly at the end of the steep rib
LATCH_L_FRONT = 15.5              # [CALC] arm length (the whole arm bends, the shallow rib does not stop it)
LATCH_L_REAR = 15.5               # [CALC] same as the front (catch stays at the same height above the desk)
LATCH_RIB_H = 12.0                # [CALC] back rib on the inner (large) face, up to ~3/4 of the arm
LATCH_RIB_D = 1.8                 # [CALC] rib depth at the plate; runs out to 0 at LATCH_RIB_H: shallow on
                                  #       purpose, no stiffness step where the bending could concentrate
LATCH_RIB_T = 2.4                 # [ASM] rib thickness (6 lines), centred on the arm
LATCH_FLARE = 1.0                 # [ASM] 45 deg flare at the arm root
LATCH_ROOT_REF = 1.6              # [CALC] footprint that sets the latch height; unchanged since round 5, so
                                  #       lids of round 9 fit bases printed earlier
LATCH_GAP = 0.75                  # [ASM] arm outer face to wall
LATCH_CATCH = 0.60                # [ASM] catch protrusion from the wall
LATCH_HOOK = 0.65                 # [CALC] hook protrusion -> overlap = catch - (gap - hook) = 0.50
LATCH_RET_DEG = 45.0              # [ASM] retention flank: reversible and support-free
LATCH_LEAD_DEG = 30.0             # [ASM] lead-in flank (from vertical)
LATCH_PRELOAD = 0.05              # [ASM] catch height in the base (unchanged since round 5)
LATCH_LID_RAISE = 0.10            # [ASM] hook on the lid sits higher by this much: total preload 0.15 pulls
                                  #       the lid onto its ledge (second test print: lid sat loosely)
LEDGE_W = 1.2                     # [ASM] lid rest ledge (45 deg underside)
PUSH_HOLE_D = 3.2                 # [ASM] demount hole in the floor (push the lid out with a pen)

# =============================================================================================
# 6. Display opening in the lid
# =============================================================================================
WIN_MARGIN = 0.30                 # [ASM] lid window beyond the bracket window, per side
WIN_CHAMFER = 0.40                # [ASM] small top chamfer for oblique viewing
WIN_R = 0.6                       # [ASM]
RECESS_CLEAR = 0.40               # [ASM] bracket recess clearance, per side
RECESS_Z_CLEAR = 0.20             # [ASM] air above the bracket (no pressure on the OLED)

# =============================================================================================
# 7. Button spring tongues (U-cut, part of the lid plate)
# =============================================================================================
BTN_HEAD_D = 5.2                  # [ASM] round button head on the tongue, centred on the plunger
                                  #       (max: 1 mm plate left to the lid edge at X_IN0)
TONGUE_W = 3.6                    # [CALC] stem width (spring), narrower than the head
TONGUE_TIP_BEYOND = BTN_HEAD_D / 2  # [ASM] tip = edge of the round head
TONGUE_L = 14.0                   # [CALC] root to tip (root unchanged at |Y| 19.3)
TONGUE_T = 1.4                    # [CALC] thinned from below (7 layers)
SLOT_W = 0.80                     # [ASM] U-slot width: 2 nozzle widths, prints open (0.6 flagged by the DFM gap rule)
SLOT_END_D = 1.2                  # [ASM] round relief at the slot ends (notch relief)
THIN_BEYOND_ROOT = 1.5             # [ASM] thinning continues into the plate: no step at the root
PLUNGER_D = 2.4                   # [ASM]
BTN_PRETRAVEL = 0.30              # [ASM] free play plunger -> switch at rest
STOP_TRAVEL = BTN_PRETRAVEL + BTN_TRAVEL + 0.10   # [CALC] hard stop: 0.65 at the tip ledge
STOP_LEDGE_T = 0.80               # [ASM]
STOP_LEDGE_OVER = 0.90            # [ASM] ledge reaches over the tongue tip
STOP_LEDGE_HALF_W = 1.2           # [ASM] narrow: stays under the round head (0.6 overlap at its sides)

# =============================================================================================
# 8. Status LED
# =============================================================================================
LED_HOLE_D = 1.6                  # [ASM]
LED_TUBE_OD = 2.9                 # [ASM] light shield, 0.65 wall (>= 1.5 lines)
LED_TUBE_GAP = 0.30               # [ASM] tube bottom above the LED

# =============================================================================================
# 9. USB-C
# =============================================================================================
USB_OPEN_W = 13.0                 # [ASM] overmould clearance (typ. 8.3..12.5 wide)
USB_OPEN_Z_TOP = USB_ZC + 3.50    # [ASM] top edge (B): unchanged after the first test print (fits)
USB_OPEN_Z_BOT = -PCB_T - 0.15    # [ASM] bottom edge just below the PCB underside: hides the parts under
                                  #       the board; overmoulds up to 6.0 mm thick (centred) still pass
USB_OPEN_R = 1.8                  # [ASM] corner radius: > overmould corner radius (typ. 1..1.5)
USB_OPEN_EDGE = 0.5               # [ASM] outer edge round

# =============================================================================================
# 10. SMA bulkhead jacks (1/4"-36 UNS-2A, nut 8 mm AF)
# =============================================================================================
SMA_HOLE_D = 6.60                 # [ASM] 6.35 thread + clearance
SMA_Z = 9.0                       # [ASM] axis height above the desk (wrench clearance 8 mm AF)
SMA_X_LORA = 43.45                # [CALC] symmetric to the case centre X 28.05 (outer -4.4 .. 60.5); the pigtail
                                  #       rises behind the board edge / beside the nose to the U.FL on top
SMA_X_WIFI = 12.65                # [CALC] mirror of SMA_X_LORA about X 28.05; insertion path clears the
                                  #       snap-arm pedestal (X <= 7.2) by 0.8 mm
SMA_BOSS_D = 13.0                 # [ASM] inner boss
SMA_PANEL_T = 2.4                 # [CALC] panel at the jack: leaves >= 4.5 mm thread for the antenna
SMA_HEX_AF = 8.4                  # [ASM] pocket for the 8.0 AF inner hex flange (ASA shrink, anti-rotation)
SMA_HEX_DEPTH = 0.6               # [ASM]
SMA_BODY_D = 7.0                  # [ASM] keep-out of jack body behind the panel
SMA_BODY_L = 11.0                 # [ASM] incl. crimp ferrule
SMA_THREAD_L = 11.4               # [DWG] TE/Linx CSH-SGFB: flange face to tip; a 9.5 mm jack fits as well

# =============================================================================================
# 11. Logo and labels (flush two-colour inlay, see tools/logo_prepare.py)
# =============================================================================================
INLAY_DEPTH = 0.60                # [ASM] 3 layers of contrast colour
LOGO_ICON_SIZE = 16.0             # must match tools/logo_prepare.py ICON_SIZE_MM
LOGO_ICON_C = (WINDOW_CX, 16.9)   # [ASM] icon centre (B, top plane): rear strip, centred over the display
LOGO_WORD_H = 5.5                 # must match tools/logo_prepare.py WORDMARK_HEIGHT_MM (width ~41.7)
LOGO_WORD_C = (WINDOW_CX, -13.0)  # [ASM] wordmark centre: front strip, centred under the display
FN_DOT_D = 2.4                    # [ASM] contrast dot in the centre of the FN button head
                                  #       (replaces the FN/RST lettering: too fine to print cleanly)
MONO_ENGRAVE = 0.30               # [ASM] logo engraving depth on the single-colour lid

# =============================================================================================
# 12. Feet and print
# =============================================================================================
FOOT_D = 8.4                      # [ASM] recess for 8 mm self-adhesive bumpers
FOOT_DEPTH = 0.0                  # [ASM] 0 = flat bottom (a 0.6 recess is an 8.4 mm bridge); bumpers stick on
NOZZLE = 0.4
LAYER = 0.2
COLOR_BASE = "#1b1b1d"            # base: black ASA
COLOR_LID = "#efe6d2"             # lid: cream-white ASA
COLOR_ACCENT = "#1b1b1d"          # lid logo / labels: black ASA (same filament as the base)


# =============================================================================================
# derived
# =============================================================================================
def tilt():
    return radians(TILT_DEG)


def b2w(y, z, tilt_deg=None):
    """Board-frame (y, z) -> world (y, z) without the lift (tilt_deg: default TILT_DEG)."""
    t = radians(TILT_DEG if tilt_deg is None else tilt_deg)
    return y * cos(t) - z * sin(t), y * sin(t) + z * cos(t)


def board_lift(tilt_deg=None):
    """World Z of the board-frame origin: the lowest board part sits BOARD_FLOOR_CLEAR above the
    floor, and the front lid latches get their full spring length."""
    # lowest board point: front edge, deepest bottom part (conservative: full width)
    _, z_low = b2w(-PCB_HALF_W, -(PCB_T + BOTTOM_DEPTH), tilt_deg)
    need_board = FLOOR_T + BOARD_FLOOR_CLEAR - z_low
    # front lid latch: plate underside at the front wall minus arm and hook/catch length
    _, z_plate = b2w(Y_IN_FRONT, TOP_Z - LID_T, tilt_deg)
    latch_drop = LATCH_L_FRONT + 2.4 + 0.8     # arm + hook/catch flanks + floor clearance
    need_latch = FLOOR_T + latch_drop - z_plate
    return max(need_board, need_latch)

# =============================================================================================
# 12. Desk variant 2 ("top"): antennas vertical on a raised deck behind the lid
# =============================================================================================
# The base grows to the rear by WALL + DECK_IN.  The old rear wall stays as a partition (it
# carries the rear lid catches and ledge); behind it a hollow deck with a flat top at the height
# of the lid's rear edge.  The SMA jacks stand vertical in the deck plate (SMA_PANEL_T thick),
# inserted from below through a hole in the floor, nut on top.
DECK_IN = 12.0                    # [ASM] deck cavity depth (Y): 8 mm AF flange (9.24 across corners) + room
DECK_FLOOR_HOLE_D = 11.0          # [ASM] floor hole under each jack: insertion from below
DECK_SEAT_D = 10.0                # [CALC] = hex pocket across corners + 0.3: seat cone starts at the hex pocket
                                  #       (no flat ring left), flange 9.24 across corners passes; corbels cut
                                  #       away as a 45 deg cone widening downwards (support-free)
DECK_CORBEL = DECK_IN / 2         # [CALC] 45 deg corbels under the deck plate from both walls meet in the
                                  #       middle: gable roof, no bridge (a 6 mm bridge needed 4 g auto support)
DECK_OPEN_HW = 6.5                # [ASM] pigtail passages in the partition: half width
DECK_OPEN_ZS = 7.5                # [CALC] side height (world z); 45 deg pointed top -> peak 14.0,
                                  #       below the rear lid catches (z >= 15.8)
ANT_MASS_G = 22.5                 # [DWG] Taoglas TI.85.2113 (868 MHz); the 2.4 GHz W1027 weighs 13 g
ANT_LEN = 198.0                   # [DWG] Taoglas TI.85.2113, straight

# =============================================================================================
# 13. Wall variant 3: no reading tilt, the lid faces the room, antennas on the top face
# =============================================================================================
# The box is the desk enclosure built with tilt 0 (same board mounts, latches, USB-C opening,
# SMA bosses in the rear wall); on the wall the board frame +Y points up, so the rear wall with
# the SMA jacks becomes the top face and hinged antennas, set straight, point up.  The floor lies flat on
# the wall and carries two keyholes: screws first, then the box is pushed onto the heads and
# slid down.  Board frame +Y = up on the wall.
WALL_TILT_DEG = 0.0               # [ASM]
KEY_X = (8.05, 48.05)             # [ASM] 40.0 apart, symmetric to the case centre X 28.05
KEY_Y_ENTRY = -3.0                # [ASM] entry hole centre (box y; +y = up on the wall)
KEY_Y_REST = 5.0                  # [ASM] slot end above it: the screw rests here (box slides down 8 mm)
KEY_HEAD_D = 9.5                  # [ASM] entry hole: screw heads up to ~9 mm
KEY_SLOT_W = 5.0                  # [ASM] slot for 3.5..4 mm screws, +-0.5 mm for the drilled spacing
SCREW_D, SCREW_HEAD_D, SCREW_HEAD_H = 4.0, 8.0, 3.0   # [EST] pan/round head 4 mm wood screw (checks only)
WALL_SMA_BOSS_D = 11.4            # [CALC] hex pocket 8.4 AF (9.70 across corners) + 0.85 rim (>= 2 lines): without the tilt
                                  #       the rear latch arms are level with the bosses (13.0 hit the arm at x 35)
WALL_LATCH_REAR_X = (23.7, 32.3)  # [CALC] rear latches between the bosses (18.35 .. 37.75): arms >= 1.85 clear, catches
                                  #       >= 0.85 from the bosses (DFM gap), the two catches merge (no ledge stub)
WALL_GAUGE_T = FLOOR_T + 0.5      # [ASM] drilling template thickness = air under the screw head:
                                  #       the template sets how far the screws stand out
