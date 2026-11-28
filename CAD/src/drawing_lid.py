"""Drawing sheet of the lid (BX-ENC-120, sheet 4)."""
from __future__ import annotations

import math

from drawing_common import (  # noqa: F401
    CA, E, HW, NEG_X, P, SA, X, Y, Z, Z_MAX, Sheet, View, cut_away, fmt, sheet_fields)


def sheet_lid(parts) -> Sheet:
    lid = parts["lid"]
    bb = lid.bounding_box()
    LZ, LT, T, H = E.LEDGE_Z, E.LEDGE_T, P.arm_thickness, P.block_height
    lid_hw = HW - P.rim - P.lid_clearance
    sh = Sheet("lid")
    sh.frame(sheet_fields("Deckel", "Lid r3 – Schnappdeckel (Druckteil 2 von 3)", "BX-ENC-120", 4,
                          "PLA (Prototyp), PETG (Endteil)", "1:1 / 2:1"))
    y_front = P.rim + P.lid_clearance                       # front edge of the lid at the top surface
    y_tab = -P.tab_overhang
    y_end = bb.max.Y
    scr_y = E.arm_yz(E.LID_SCREW_S, T)[0]
    tongue_y = E.arm_yz(E.S_HINGE_TIP, LT + P.hinge_t / 2)[0]

    # ---- outside (camera +Z)
    ox1, oy1 = 124.0, 196.0
    v1 = View(sh, X, Y, paper=(ox1, oy1))
    v1.project(lid)
    v1.dim((-lid_hw, y_front, 0), (lid_hw, y_front, 0), -(y_front + 12), e1=(-lid_hw, y_front, 0))
    v1.dim((-P.tab_w / 2, y_tab, 0), (P.tab_w / 2, y_tab, 0), -6)
    v1.dim((lid_hw, y_tab, 0), (lid_hw, y_end, 0), -12 - (bb.max.X - lid_hw), e1=(lid_hw, y_tab, 0),
           e2=(P.hinge_x[1] + P.hinge_w / 2, y_end, 0))
    v1.dim((-lid_hw, y_tab, 0), (-lid_hw, y_front, 0), 8, e1=(-P.tab_w / 2, y_tab, 0), e2=(-lid_hw, y_front, 0))
    v1.centre_line((0, y_tab - 1.5, 0), (0, y_end + 1.5, 0), extra=2)
    for sx in (-1, 1):
        v1.centre_cross((sx * P.lid_screw_x, scr_y, 0), P.lid_cbore_d / 2)
    v1.leader((P.lid_screw_x + P.lid_cbore_d / 2 * 0.7, scr_y + P.lid_cbore_d / 2 * 0.7), (34, 16),
              ["2× Ø2.9, Senkung", f"Ø5.6 × 1.2, x = ±{fmt(P.lid_screw_x)}"])
    v1.cut_line((P.lid_screw_x, y_tab - 2), (P.lid_screw_x, y_end + 9), "A", (-1, 0))
    v1.cut_line((P.hinge_x[1], y_tab - 5), (P.hinge_x[1], y_end + 5), "B", (-1, 0))
    v1.title(ox1 - 70, oy1 - 31, "Ansicht von aussen (Deckelseite)", "M 1:1")

    # ---- underside (camera -Z, X mirrored)
    ox2, oy2 = 305.0, 196.0
    v2 = View(sh, NEG_X, Y, paper=(ox2, oy2))
    v2.project(lid, hidden=False)
    def hd(v, x1, x2, y, off):
        a, b = sorted(((x1, y, 0), (x2, y, 0)), key=lambda p: v.L(p)[0])
        v.dim(a, b, off)

    nose = [P.snap_x[0][0] - P.snap_side_clearance, P.snap_x[0][1] + P.snap_side_clearance,
            P.snap_x[1][0] - P.snap_side_clearance, P.snap_x[1][1] + P.snap_side_clearance]
    pts = [nose[3], nose[2], nose[1], nose[0]]
    for a, b in zip(pts, pts[1:]):
        hd(v2, a, b, y_tab, -6)
    for hx in P.hinge_x:
        hd(v2, hx + P.hinge_w / 2, hx - P.hinge_w / 2, y_end, 12)
        hd(v2, 0, hx, y_end, 20)
    v2.leader((-(nose[2] + nose[3]) / 2, y_front + 1.0), (10, 14), ["2× Aussparung für die", "Schnapp-Lippe (Lippe 36 + 0.5 je Seite)"])
    v2.leader((-(P.hinge_x[1]) + P.hinge_w / 2, y_end - 0.4), (-22, -14), ["2× Scharnierzunge", f"{fmt(P.hinge_w)} × {fmt(P.hinge_t)}"])
    v2.leader((-(HW - P.rim - P.lid_clearance - 1.0), P.usb_y), (-8, 10), ["USB-Ohr (füllt die", "Randaussparung)"])
    v2.title(ox2 - 70, oy2 - 31, "Ansicht von innen (Unterseite)", "M 1:1")

    # ---- section A-A (x = 30): screw and snap nose; section B-B (x = 22): hinge tongue and snap nose
    arm = lambda s_, t_, x_: (x_,) + E.arm_yz(s_, t_)                                # noqa: E731
    for letter, xs, ox in (("A", P.lid_screw_x, 38.0), ("B", P.hinge_x[1], 224.0)):
        half = cut_away(lid, 0, xs, True)
        v = View(sh, Y, Z, origin_model=(0, 0, LZ), paper=(ox, 92.0), scale=2.0)
        v.project(half)
        v.section_faces(half, 0, xs, "a")
        if letter == "A":
            v.dim(arm(E.S_END_LID, LT, xs), arm(E.S_END_LID, T, xs), -8)
        v.leader((xs, 4.3, LZ + 0.9), (14, 22), ["Aussparung für", "die Schnapp-Lippe"])
        v.title(ox, 92.0 - 22, f"Schnitt {letter}–{letter} (x = {fmt(xs)})", "M 2:1")
        if letter == "A":
            sc = E.LID_SCREW_S
            v.dim(arm(sc - P.lid_cbore_d / 2, T, xs), arm(sc + P.lid_cbore_d / 2, T, xs), 7, prefix="Ø")
            v.dim(arm(sc - P.screw_clear_d / 2, LT, xs), arm(sc + P.screw_clear_d / 2, LT, xs), -7, prefix="Ø")
            v.leader(arm(E.S_END_LID - 6.0, T - P.lid_t / 2, xs), (-4, 12), "Deckeldicke 2.4")
        else:
            v.leader(arm(E.S_HINGE_TIP - 0.3, LT + P.hinge_t / 2, xs), (-24, 16),
                     ["Scharnierzunge", f"{fmt(P.hinge_t)} dick, {fmt(E.S_HINGE_TIP - E.S_END_LID)} über das Deckelende"])

    # ---- feature table
    ty = 62.0
    rows = [
        ["Merkmal", "Anz.", "Mass", "x", "Lage"],
        ["Deckeldicke / Spiel zum Falz", "–", f"{fmt(P.lid_t)} / {fmt(P.lid_clearance)} je Seite", "–", "umlaufend"],
        ["Tab (Öffner)", "1", f"{fmt(P.tab_w)} breit, {fmt(P.tab_overhang)} Überstand", "0 (Mitte)", "Frontkante"],
        ["Scharnierzunge", "2", f"{fmt(P.hinge_w)} × {fmt(P.hinge_t)}, {fmt(E.S_HINGE_TIP - E.S_END_LID)} über das Ende",
         f"±{fmt(P.hinge_x[1])}", "Armende"],
        ["Schraubenloch mit Senkung", "2", f"Ø{fmt(P.screw_clear_d)}, Senkung Ø{fmt(P.lid_cbore_d)} × {fmt(P.lid_cbore_depth)}",
         f"±{fmt(P.lid_screw_x)}", f"s = {fmt(E.LID_SCREW_S)} (Armebene)"],
        ["Aussparung Schnapp-Nase", "2", f"{fmt(nose[1] - nose[0])} lang", f"{fmt(nose[0])}…{fmt(nose[1])} / "
         f"{fmt(nose[2])}…{fmt(nose[3])}", "Frontkante"],
        ["USB-Ohr", "1", f"füllt die Randaussparung, {fmt(P.lid_clearance)} Spiel", f"+{fmt(bb.max.X)} (aussen)",
         f"y = {fmt(P.usb_y)} (Mitte)"],
    ]
    sh.text(24, ty + 1.5, "Lage der Merkmale (Modellkoordinaten wie am Gehäuse: x von der Mittellinie, y von der Frontkante, "
            "s entlang des Arms ab der Scharnierlinie)", 2.4, "start")
    sh.table(24, ty, [46, 8, 62, 46, 38], rows, h=2.3, row_h=3.9)
    return sh
