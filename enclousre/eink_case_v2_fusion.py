"""
E-ink case v2 - builds every printed part as its own body in a NEW Fusion document.

Coordinates (mm)
  x, y : origin at the centre of the case, x as seen FROM THE REAR (battery on the left),
         y up (USB-C / ribbon edge at the bottom)
  z    : depth. Front face of the bezel is z = 0, the back of the case is z = 40.2.
         The folio cover sits in front of the bezel at z = -3.7 .. 0.

Bodies created
  Front_Bezel, Rear_Frame, Carrier_Tray, Back_Lid, Folio_Cover, TPU_Strap_1, TPU_Strap_2,
  Magnet_* (12 reference bodies), and optional placeholder parts (Battery, ESP_Stack, ...).

Run:  Fusion > Utilities > Add-Ins (Shift+S) > Scripts tab > green + (Create new script)
      > name it EinkCaseV2 > open the .py it creates and replace its contents with this file > Run.
Everything below the PARAMETERS block can be edited and the script re-run (it opens a new
document each time, so nothing you already modified is overwritten).
"""
import adsk.core, adsk.fusion, traceback

P3 = adsk.core.Point3D.create
FO = adsk.fusion.FeatureOperations
NEW, JOIN, CUT = FO.NewBodyFeatureOperation, FO.JoinFeatureOperation, FO.CutFeatureOperation


def cm(v):
    return v / 10.0


# ------------------------------------------------------------------ PARAMETERS (mm)
NEW_DOC = True             # build in a new document so nothing is overwritten
ADD_PLACEHOLDERS = True    # battery, ESP stack, haptic parts, USB-C board as reference bodies

OW, OH = 182.0, 128.0      # outer size of bezel / frame / lid / cover
WIN_W, WIN_H = 164.0, 98.7 # visible window (centred in the front)
PW, PH = 171.0, 112.0      # screen pocket in the bezel rim
PANEL_DY = -3.15           # pocket centre is 3.15 mm below the window centre
PLATE = 3.7                # bezel / lid / cover plate thickness (magnet + 0.4 mm skins)
RIM_END = 6.5              # bezel: plate 3.7 + screen pocket rim 2.8

F0, F1 = 6.5, 36.5         # rear frame depth range
IW, IH = 171.0, 116.0      # frame interior
LEDGE0, LEDGE1 = 10.0, 11.5
T0, T1 = 11.5, 13.5        # carrier tray plate (5 mm air gap behind the screen)
LID0, LID1 = 36.5, 40.2

MAG_D, MAG_T = 10.0, 2.76  # neodymium magnets
MAG_R = 10.3 / 2.0         # pocket radius
MAG_POCKET = 2.9           # pocket depth
SKIN = 0.4                 # two 0.2 mm layers above and below each magnet
MAGS = [(55.0, 56.7), (-55.0, 56.7), (55.0, -56.7), (-55.0, -56.7)]

SCREWS = [(88.25, 61.0), (-88.25, 61.0), (88.25, -61.0), (-88.25, -61.0)]
FPC_X = [(-9.0, 9.5), (29.0, 58.5)]   # display ribbon, touch ribbon relief notches
NOTCH_Y = -62.0

# ESP32-L + FTS02 stack: 69.05 x 54.44 x 19.01, shield faces the lid, ribbon edge at the bottom
XR, YT = 38.7, -50.0 + 69.05
UNO_HOLES = [(15.24, 2.54), (13.97, 50.8), (66.04, 17.78), (66.04, 45.72)]   # (u, v) top view
HW = [(XR - v, YT - u) for (u, v) in UNO_HOLES]

BAT = (-83.03, -43.47, -24.0, 36.0)        # battery x0, x1, y0, y1 (60.03 x 39.56)
MOTOR = (68.0, -8.0)
DRV = (68.0, -35.0)
USB_X, USB_Y0, USB_Y1 = (-81.5, -68.5), -57.0, -35.0   # 13 x 22 USB-C board, port at bottom wall


# ------------------------------------------------------------------ BUILD
def build(c):
    def mkplane(is_z, target):
        base = c.xYConstructionPlane if is_z else c.xZConstructionPlane
        if abs(target) < 1e-9:
            return base
        for d in (target, -target):
            inp = c.constructionPlanes.createInput()
            inp.setByOffset(base, adsk.core.ValueInput.createByReal(cm(d)))
            cp = c.constructionPlanes.add(inp)
            o = cp.geometry.origin
            got = (o.z if is_z else o.y) * 10
            if abs(got - target) < 1e-4:
                return cp
            cp.deleteMe()
        raise Exception('plane offset failed')

    def feat(body, origin, normal, rects, circles, dist, op, sym=False):
        is_z = (normal == (0, 0, 1))
        cp = mkplane(is_z, origin[2] if is_z else origin[1])
        sk = c.sketches.add(cp)

        def s(pt):
            q = sk.modelToSketchSpace(P3(cm(pt[0]), cm(pt[1]), cm(pt[2])))
            return P3(q.x, q.y, 0)

        for a, b in rects:
            sk.sketchCurves.sketchLines.addTwoPointRectangle(s(a), s(b))
        for ctr, r in circles:
            sk.sketchCurves.sketchCircles.addByCenterRadius(s(ctr), cm(r))
        profs = adsk.core.ObjectCollection.create()
        for p in sk.profiles:
            profs.add(p)
        ei = c.features.extrudeFeatures.createInput(profs, op)
        if op != NEW:
            ei.participantBodies = [body]
        if sym:
            ei.setSymmetricExtent(adsk.core.ValueInput.createByReal(cm(dist)), True)
        else:
            ei.setDistanceExtent(False, adsk.core.ValueInput.createByReal(cm(dist)))
        return c.features.extrudeFeatures.add(ei)

    def R(x0, y0, x1, y1, z):
        return ((x0, y0, z), (x1, y1, z))

    ZN = (0, 0, 1)

    def Z(z):
        return (0, 0, z)

    def Y(y):
        return (0, y, 0)

    YN = (0, 1, 0)
    hx, hy = OW / 2, OH / 2
    py0, py1 = PANEL_DY - PH / 2, PANEL_DY + PH / 2

    # ---------------- 1. FRONT BEZEL (prints face down; pause at z = 3.3 for magnets)
    bz = feat(None, Z(0), ZN, [R(-hx, -hy, hx, hy, 0)], [], RIM_END, NEW).bodies.item(0)
    bz.name = 'Front_Bezel'
    feat(bz, Z(0), ZN, [R(-WIN_W / 2, -WIN_H / 2, WIN_W / 2, WIN_H / 2, 0)], [], PLATE, CUT)
    feat(bz, Z(PLATE), ZN, [R(-PW / 2, py0, PW / 2, py1, PLATE)], [], RIM_END - PLATE, CUT)
    feat(bz, Z(PLATE), ZN, [R(x0, NOTCH_Y, x1, py0 + 0.5, PLATE) for x0, x1 in FPC_X], [], RIM_END - PLATE, CUT)
    feat(bz, Z(PLATE), ZN, [], [((x, y, PLATE), 0.85) for x, y in SCREWS], RIM_END - PLATE, CUT)
    feat(bz, Z(SKIN), ZN, [], [((x, y, SKIN), MAG_R) for x, y in MAGS], MAG_POCKET, CUT)

    # ---------------- 2. REAR FRAME (prints standing on its edge)
    fr = feat(None, Z(F0), ZN, [R(-hx, -hy, hx, hy, F0)], [], F1 - F0, NEW).bodies.item(0)
    fr.name = 'Rear_Frame'
    feat(fr, Z(F0), ZN, [R(-IW / 2, -IH / 2, IW / 2, IH / 2, F0)], [], F1 - F0, CUT)
    feat(fr, Z(LEDGE0), ZN, [R(-86, 56.5, 86, 58.5, LEDGE0), R(-86, -58.5, 86, -56.5, LEDGE0),
                              R(-86, -56.5, -84, 56.5, LEDGE0), R(84, -56.5, 86, 56.5, LEDGE0)],
         [], LEDGE1 - LEDGE0, JOIN)
    feat(fr, Z(F0), ZN, [], [((x, y, F0), 1.1) for x, y in SCREWS], F1 - F0, CUT)
    # USB-C port: wall thinned to 2.5 mm, then the port opening
    feat(fr, Y(-62.25), YN, [((-82.5, -62.25, 14.5), (-67.5, -62.25, 22.0))], [], 3.5, CUT, sym=True)
    feat(fr, Y(-61.0), YN, [((-80.25, -61.0, 16.0), (-69.75, -61.0, 20.6))], [], 6.0, CUT, sym=True)
    xs_top = [-80 + 6 * i for i in range(7)] + [-32, -26, -20, 30, 36, 42] + [54, 60, 66, 72, 78]
    xs_bot = [-62, -56, -50, -44] + [-32 + 6 * i for i in range(13)] + [54, 60, 66, 72, 78]
    for yy, xs in [(61.0, xs_top), (-61.0, xs_bot)]:
        rects = [((x - 1, yy, 24.0), (x + 1, yy, 34.0)) for x in xs]
        feat(fr, Y(yy), YN, rects, [], 6.4, CUT, sym=True)

    # ---------------- 3. CARRIER TRAY (prints flat, ribs up)
    TW, TH = IW - 0.4, IH - 0.4
    tr = feat(None, Z(T0), ZN, [R(-TW / 2, -TH / 2, TW / 2, TH / 2, T0)], [], T1 - T0, NEW).bodies.item(0)
    tr.name = 'Carrier_Tray'
    zs = T1 - 0.5
    for x0, x1 in [(-40.0, -38.0), (48.0, 50.0)]:           # thermal divider ribs
        feat(tr, Z(zs), ZN, [R(x0, -TH / 2, x1, -26.0, zs), R(x0, -14.0, x1, TH / 2, zs)], [], LID0 - zs, JOIN)
        feat(tr, Z(28.5), ZN, [R(x0, -26.0, x1, -14.0, 28.5)], [], LID0 - 28.5, JOIN)   # wire passage below
    feat(tr, Z(zs), ZN, [R(-84.65, -24.0, -83.35, 36.0, zs), R(-43.15, -24.0, -41.85, 36.0, zs),   # battery cradle
                         R(-69.25, 36.3, -57.25, 37.6, zs), R(-69.25, -25.6, -57.25, -24.3, zs)], [], 5.5, JOIN)
    feat(tr, Z(zs), ZN, [], [((x, y, zs), 2.0) for x, y in HW], 3.5, JOIN)                     # ESP stack posts
    feat(tr, Z(T1 + 3.0), ZN, [], [((x, y, T1 + 3.0), 1.35) for x, y in HW], 1.5, JOIN)         # locating pins
    mx, my = MOTOR
    feat(tr, Z(zs), ZN, [], [((mx, my, zs), 6.45)], 5.0, JOIN)                                 # motor ring
    feat(tr, Z(T1), ZN, [], [((mx, my, T1), 5.25)], 4.0, CUT)
    feat(tr, Z(T1), ZN, [R(mx - 1.25, my - 7.5, mx + 1.25, my - 4.5, T1)], [], 4.0, CUT)       # wire gap
    dx, dy = DRV
    feat(tr, Z(zs), ZN, [], [((dx + sx, dy + sy, zs), 1.5) for sx in (-10.7, 10.7) for sy in (-9.65, 9.65)], 5.0, JOIN)
    feat(tr, Z(zs), ZN, [R(-83.0, USB_Y0, -80.5, -37.0, zs), R(-69.5, USB_Y0, -67.0, -37.0, zs)], [], 3.0, JOIN)  # USB-C rails
    feat(tr, Z(T0), ZN, [R(-9.0, -56.5, 9.5, -49.5, T0), R(37.5, -56.5, 47.5, -49.5, T0)], [], T1 - T0, CUT)      # ribbon slots

    # ---------------- 4. BACK LID (prints outer face down; pause for magnets)
    ld = feat(None, Z(LID0), ZN, [R(-hx, -hy, hx, hy, LID0)], [], LID1 - LID0, NEW).bodies.item(0)
    ld.name = 'Back_Lid'
    feat(ld, Z(LID0), ZN, [], [((x, y, LID0), 1.1) for x, y in SCREWS], LID1 - LID0, CUT)
    feat(ld, Z(LID1 - 1.8), ZN, [], [((x, y, LID1 - 1.8), 2.2) for x, y in SCREWS], 1.8, CUT)    # screw head recess
    feat(ld, Z(LID0 + SKIN), ZN, [], [((x, y, LID0 + SKIN), MAG_R) for x, y in MAGS], MAG_POCKET, CUT)

    # ---------------- 5. FOLIO COVER (hinge on the -x edge)
    cv = feat(None, Z(-PLATE), ZN, [R(-hx, -hy, hx, hy, -PLATE)], [], PLATE, NEW).bodies.item(0)
    cv.name = 'Folio_Cover'
    feat(cv, Z(-PLATE), ZN, [], [((x, y, -PLATE), 1.0) for x, y in [(-84.0, 40.0), (-84.0, -40.0)]], 2.5, CUT)
    feat(cv, Z(-PLATE + SKIN), ZN, [], [((x, y, -PLATE + SKIN), MAG_R) for x, y in MAGS], MAG_POCKET, CUT)

    # ---------------- 6. TPU hinge straps (placeholders along the -x side wall)
    for i, (y0, y1) in enumerate([(20.0, 32.0), (-32.0, -20.0)], start=1):
        b = feat(None, Z(-PLATE), ZN, [R(-92.2, y0, -91.0, y1, -PLATE)], [], LID1 + PLATE, NEW).bodies.item(0)
        b.name = 'TPU_Strap_%d' % i

    # ---------------- magnets (reference bodies, 4 per plate)
    for zstart, label in [(SKIN + 0.07, 'Front'), (LID0 + SKIN + 0.07, 'Lid'), (-PLATE + SKIN + 0.07, 'Cover')]:
        f = feat(None, Z(zstart), ZN, [], [((x, y, zstart), MAG_D / 2) for x, y in MAGS], MAG_T, NEW)
        for i, b in enumerate(f.bodies):
            b.name = 'Magnet_%s_%d' % (label, i + 1)

    # ---------------- placeholders for fit checks
    if ADD_PLACEHOLDERS:
        z = T1
        b = feat(None, Z(z), ZN, [R(BAT[0], BAT[2], BAT[1], BAT[3], z)], [], 9.36, NEW).bodies.item(0)
        b.name = 'Battery_3000mAh'
        z = T1 + 3.0
        b = feat(None, Z(z), ZN, [R(XR - 54.44, YT - 69.05, XR, YT, z)], [], 19.01, NEW).bodies.item(0)
        b.name = 'ESP_Stack'
        z = T1 + 4.0
        b = feat(None, Z(z), ZN, [R(DRV[0] - 9.015, DRV[1] - 7.95, DRV[0] + 9.015, DRV[1] + 7.95, z)], [], 2.81, NEW).bodies.item(0)
        b.name = 'DRV2605L'
        z = T1
        b = feat(None, Z(z), ZN, [], [((MOTOR[0], MOTOR[1], z), 5.0)], 3.15, NEW).bodies.item(0)
        b.name = 'Haptic_Motor'
        z = T1 + 2.0
        b = feat(None, Z(z), ZN, [R(USB_X[0], USB_Y0, USB_X[1], USB_Y1, z)], [], 1.2, NEW).bodies.item(0)
        b.name = 'USB_C_Board'
        feat(b, Z(z + 1.2), ZN, [R(-80.0, -58.0, -70.0, -50.0, z + 1.2)], [], 3.2, JOIN)


def run(context):
    ui = None
    try:
        app = adsk.core.Application.get()
        ui = app.userInterface
        if NEW_DOC:
            app.documents.add(adsk.core.DocumentTypes.FusionDesignDocumentType)
        des = adsk.fusion.Design.cast(app.activeProduct)
        if des.designType != adsk.fusion.DesignTypes.ParametricDesignType:
            des.designType = adsk.fusion.DesignTypes.ParametricDesignType
        c = des.rootComponent
        build(c)
        names = [b.name for b in c.bRepBodies]
        ui.messageBox('E-ink case v2 built.\n\nBodies (%d):\n%s' % (len(names), '\n'.join(names)))
    except Exception:
        if ui:
            ui.messageBox('Failed:\n{}'.format(traceback.format_exc()))
