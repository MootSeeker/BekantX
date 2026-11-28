"""Shared constants and helpers of the enclosure drawings (see make_drawings.py)."""
from __future__ import annotations

import datetime
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import bekantx_enclosure as E  # noqa: E402
from drawing_kit import Sheet, View, fmt  # noqa: E402,F401

ROOT = Path(__file__).resolve().parents[2]
P = E.P
HW = E.HW
CA, SA = E.CA, E.SA
BIG = 1000.0
DATE = datetime.date.today().isoformat()
REV = E.REVISION
N_SHEETS = 5

X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)
NEG_X, NEG_Y, NEG_Z = (-1, 0, 0), (0, -1, 0), (0, 0, -1)
ARM_U, ARM_N = E.U, E.N
Y_MAX = E.arm_yz(P.arm_length, 0)[0]          # far end of the arm in Y
Z_MAX = E.arm_yz(P.arm_length, P.arm_thickness)[1]
ARM_ORIGIN = (0.0, P.block_depth, 0.0)         # hinge line: arm view coordinates are (x, s)


def cut_away(part, axis: int, value: float, keep_below: bool):
    """Remove one side of the plane axis = value. keep_below: keep the side with smaller coordinates."""
    lo, hi = [-BIG] * 3, [BIG] * 3
    if keep_below:
        lo[axis] = value
    else:
        hi[axis] = value
    return part - E.box(lo[0], hi[0], lo[1], hi[1], lo[2], hi[2])


def arm_only(part):
    """Remove everything in front of the hinge line (s < 0): leaves the arm for the view along its normal."""
    return part - E.half_space(ARM_ORIGIN, (1, 0, 0), (0, -CA, -SA))


def sheet_fields(title, subtitle, number, n, material, scale, rev=REV):
    return {"title": title, "subtitle": subtitle, "number": number, "sheet": f"{n} / {N_SHEETS}", "rev": rev,
            "date": DATE, "material": material, "scale": scale, "author": "MootSeeker", "licence": "CERN-OHL-S-2.0",
            "source": "CAD/src/make_drawings.py"}


def build_parts():
    case, lid, keypad = E.build_case(), E.build_lid(), E.build_keypad()
    return {"case": case, "lid": lid, "keypad": keypad, "env": E.build_board_envelope()}
