"""Drawing sheet of the keypad (BX-ENC-130, sheet 5). Drawn in the print position (spine on the bed, caps up)."""
from __future__ import annotations

from drawing_common import E, P, X, Y, Z, Sheet, View, cut_away, fmt, sheet_fields


def sheet_keypad(parts) -> Sheet:
    kp = E.keypad_for_print(parts["keypad"])
    bb = kp.bounding_box()
    sh = Sheet("keypad")
    sh.frame(sheet_fields("Tastenmatte", "Keypad r3 – Tastenkappen (Druckteil 3 von 3)",
                          "BX-ENC-130", 5, "PLA (Prototyp), PETG (Endteil)", "2:1 / 5:1"))
    yp = lambda y: 2 * P.ui_y - y                                   # noqa: E731  case Y -> print Y
    zp = lambda z: E.KEYPAD_BASE_Z - z                              # noqa: E731  case Z -> print Z
    xs = sorted(P.button_x)
    cap_top = zp(-P.cap_protrusion)                                 # highest point of the caps
    spine_y = (yp(E.SPINE_Y1), yp(E.SPINE_Y0))
    arm_y1 = yp(P.ui_y - P.cap_flange_d / 2 + 0.5)
    y_lo = P.ui_y - P.cap_flange_d / 2

    # ---- top view as seen from the front of the desk controller (X mirrored, spine at the bottom), 2:1
    def hd(v, x1, x2, y, off, **kw):
        a, b = sorted(((x1, y, 0), (x2, y, 0)), key=lambda p: v.L(p)[0])
        v.dim(a, b, off, **kw)

    ox1, oy1 = 160.0, 262.0
    v1 = View(sh, (-1, 0, 0), (0, -1, 0), paper=(ox1, oy1), scale=2.0)
    v1.project(kp)
    for x in xs:
        v1.centre_cross((x, P.ui_y, 0), P.cap_d / 2, extra=2.0)
    for a, b in zip(xs, xs[1:]):
        hd(v1, a, b, y_lo, 9)
    hd(v1, bb.min.X, bb.max.X, y_lo, 17)
    v1.dim((bb.max.X, y_lo, 0), (bb.max.X, spine_y[1], 0), -9, e1=(bb.max.X, y_lo, 0), e2=(bb.max.X, spine_y[1], 0))
    v1.leader((xs[0] - P.cap_d / 2 * 0.7, P.ui_y - P.cap_d / 2 * 0.7, 0), (16, 18), ["6× Kappe Ø9.8", "Flansch Ø12"])
    v1.leader((xs[0] - P.keypad_arm_w / 2, (arm_y1 + spine_y[0]) / 2, 0), (22, 5),
              [f"6× Arm {fmt(P.keypad_arm_w)} breit", f"{fmt(P.keypad_arm_t)} dick"])
    v1.leader((xs[0] - P.keypad_spine_overhang, (spine_y[0] + spine_y[1]) / 2, 0), (16, -8),
              [f"Rücken {fmt(P.keypad_spine_w)} × {fmt(P.keypad_spine_t)}"])
    v1.cut_line((xs[0], y_lo - 3, 0), (xs[0], spine_y[1] + 4, 0), "A", (1, 0))
    v1.title(ox1 - 124, oy1 - 2 * spine_y[1] - 21, "Draufsicht von vorn gelesen (Druckposition)", "M 2:1")

    # ---- view from the spine side, 2:1
    ox2, oy2 = 160.0, 135.0
    v2 = View(sh, (-1, 0, 0), Z, paper=(ox2, oy2), scale=2.0)
    v2.project(kp)
    v2.dim((bb.max.X, 0, 0), (bb.min.X, 0, 0), -8)
    v2.dim((bb.min.X, 0, 0), (bb.min.X, 0, cap_top), -10, e2=(xs[-1] + P.cap_d / 2, 0, cap_top))
    v2.title(ox2 - 124, oy2 - 23, "Ansicht von der Rückenseite", "M 2:1")

    # ---- section A-A through the cap at x = -56 (print position), 5:1
    xa = xs[0]
    half = cut_away(kp, 0, xa, True)
    ox3, oy3 = -35.0, 62.0
    v3 = View(sh, Y, Z, paper=(ox3, oy3), scale=5.0)
    v3.project(half)
    v3.section_faces(half, 0, xa, "a")
    fl = zp(P.face_t)                                               # top of the flange
    fl0, fl1 = P.ui_y - P.cap_flange_d / 2, P.ui_y + P.cap_flange_d / 2
    c0, c1 = P.ui_y - P.cap_d / 2, P.ui_y + P.cap_d / 2
    v3.dim((xa, fl0, 0), (xa, fl1, 0), -9 - 0, prefix="Ø")
    v3.dim((xa, c0, cap_top), (xa, c1, cap_top), 6, prefix="Ø", e1=(xa, c0, cap_top), e2=(xa, c1, cap_top))
    v3.dim((xa, fl1, 0), (xa, fl1, fl), -8)
    v3.dim((xa, fl1, 0), (xa, fl1, cap_top), -17, e2=(xa, c1, cap_top))
    v3.dim((xa, spine_y[0], 0), (xa, spine_y[1], 0), -9)
    v3.dim((xa, spine_y[1], 0), (xa, spine_y[1], P.keypad_spine_t), 8)
    v3.leader((xa, (arm_y1 + spine_y[0]) / 2 + 1.0, P.keypad_arm_t / 2), (6, 14), [f"Arm {fmt(P.keypad_arm_t)} dick", "(zwei Lagen à 0.2)"])
    v3.leader((xa, P.ui_y, cap_top - P.label_depth / 2), (14, 10), [f"Gravur {fmt(P.label_depth)} tief", "(Dreieck / Text)"])
    v3.title(ox3 + 5 * 16, oy3 - 32, "Schnitt A–A (x = −56)", "M 5:1")

    # ---- table
    rows = [["Merkmal", "Mass"],
            ["Kappe / Flansch", f"Ø{fmt(P.cap_d)} / Ø{fmt(P.cap_flange_d)}"],
            ["Kappe vor der Front", f"{fmt(P.cap_protrusion)}, Fase {fmt(P.cap_top_chamfer)}"],
            ["Spiel Kappe/Loch", f"{fmt((P.button_hole_d - P.cap_d) / 2)} je Seite"],
            ["Arm", f"{fmt(P.keypad_arm_w)} × {fmt(P.keypad_arm_t)}"],
            ["Rücken", f"{fmt(P.keypad_spine_w)} × {fmt(P.keypad_spine_t)}"],
            ["Gesamthöhe", fmt(cap_top)]]
    sh.table(172, 62, [30, 24], rows, h=2.3, row_h=3.9)
    sh.text(24, 14.5, "Druckposition: Rücken auf dem Bett, Kappen oben, keine Stützen. Die Arme sind bei 0.2 mm Schichthöhe genau zwei Lagen dick.", 2.4, "start")
    return sh
