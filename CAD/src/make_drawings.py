"""2D manufacturing drawings of the enclosure r3 (assembly, case, lid, keypad).

Reads the parametric model from bekantx_enclosure.py, projects it (hidden line removal) and writes dimensioned
A3 sheets to Docs/Zeichnungen/: one PDF with all sheets, one SVG and one DXF per sheet.

Run:  %USERPROFILE%/.venvs/bekantx-cad/Scripts/python.exe CAD/src/make_drawings.py [sheet ...]
      sheets: assembly case_views case_sections lid keypad (default: all, written to Docs/Zeichnungen/;
      a subset only goes to build/drawings/). Needs Microsoft Edge for the PDF (same as tools/docs).

The drawings are generated: change a parameter in bekantx_enclosure.py and run this again, never edit by hand.
"""
from __future__ import annotations

import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from drawing_common import ROOT, build_parts  # noqa: E402
from drawing_kit import Sheet  # noqa: E402

OUT = ROOT / "Docs" / "Zeichnungen"
WORK = ROOT / "build" / "drawings"
EDGE = Path("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe")


def registry():
    from drawing_assembly import sheet_assembly
    from drawing_case import sheet_case_sections, sheet_case_views
    from drawing_keypad import sheet_keypad
    from drawing_lid import sheet_lid
    return {"assembly": sheet_assembly, "case_views": sheet_case_views, "case_sections": sheet_case_sections,
            "lid": sheet_lid, "keypad": sheet_keypad}


FILE_NAMES = {"assembly": "BX-ENC-100_Zusammenbau", "case_views": "BX-ENC-110_Gehaeuse_Ansichten",
              "case_sections": "BX-ENC-111_Gehaeuse_Schnitte", "lid": "BX-ENC-120_Deckel",
              "keypad": "BX-ENC-130_Tastenmatte"}


def html_page(sheets: dict[str, Sheet]) -> str:
    html = ["<!doctype html><meta charset='utf-8'><style>@page{size:420mm 297mm;margin:0}"
            "html,body{margin:0;padding:0}.p{width:420mm;height:297mm;overflow:hidden;page-break-after:always;"
            "break-after:page}.p:last-child{page-break-after:auto;break-after:auto}svg{display:block}</style>"]
    for sh in sheets.values():
        html.append(f"<div class='p'>{sh.svg()}</div>")
    return "\n".join(html)


def print_pdf(html: Path, pdf: Path):
    pdf.unlink(missing_ok=True)
    cmd = [str(EDGE), "--headless=new", "--disable-gpu", "--no-first-run", f"--user-data-dir={WORK / '.edge'}",
           "--no-pdf-header-footer", f"--print-to-pdf={pdf}", html.as_uri()]
    subprocess.run(cmd, check=True, capture_output=True, timeout=180)
    last, t0 = -1, time.time()
    while time.time() - t0 < 120:
        size = pdf.stat().st_size if pdf.exists() else -1
        if size > 0 and size == last:
            return
        last = size
        time.sleep(1.5)
    raise SystemExit("Edge did not write the PDF")


def main():
    reg = registry()
    wanted = sys.argv[1:] or list(reg)
    full = set(wanted) == set(reg)
    target = OUT if full else WORK
    target.mkdir(parents=True, exist_ok=True)
    WORK.mkdir(parents=True, exist_ok=True)
    parts = build_parts()
    sheets = {n: reg[n](parts) for n in reg if n in wanted}
    for name, sh in sheets.items():
        (target / f"{FILE_NAMES[name]}.svg").write_text(sh.svg(), encoding="utf-8")
        sh.dxf(target / f"{FILE_NAMES[name]}.dxf")
    html = WORK / "drawings.html"
    html.write_text(html_page(sheets), encoding="utf-8")
    pdf = target / "BekantX_Zeichnungen.pdf"
    print_pdf(html, pdf)
    print(pdf)


if __name__ == "__main__":
    main()
