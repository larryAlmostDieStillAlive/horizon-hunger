"""Builds SICKNESS-TABLE.xlsx for the release from the mod's own disease table.

Usage: python tools/sickness_xlsx.py <output.xlsx>

Diseases, cures and hunting places come from src/core/disease_table.inc (the
table the mod uses). Parts the game shows as Legendary (orange) are marked in
docs/SICKNESS-TABLE.md with "(orange"; everything else follows its tier.
"""
import re
import sys
from pathlib import Path

from openpyxl import Workbook
from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
from openpyxl.utils import get_column_letter

ROOT = Path(__file__).resolve().parent.parent
FONT = "Arial"

BG = "151A24"        # sheet background
PANEL = "1F2633"     # table rows
PANEL_ALT = "252D3C"
HEADER = "2E3A4F"
TEXT = "E6E9EF"
MUTED = "9AA3B2"
GOLD = "E8B04B"      # titles

RARITY = {  # name: (text color, dark tint for the tier cell)
    "Common": ("F2F2F2", "4A4F59"),
    "Uncommon": ("6FD25A", "24452A"),
    "Rare": ("4FA3F0", "1F3754"),
    "Very Rare": ("B77CF0", "3B2752"),
    "Legendary": ("F59A3A", "553419"),
}
TIER_RARITY = {1: "Common", 2: "Uncommon", 3: "Rare", 4: "Very Rare"}
TIER_NAME = {1: "Tier 1 · Common", 2: "Tier 2 · Uncommon", 3: "Tier 3 · Rare", 4: "Tier 4 · Very Rare"}
TIER_CHANCE = {1: 0.05, 2: 0.03, 3: 0.02, 4: 0.01}
TIER_FILL_TIME = {1: "2 h", 2: "3 h", 3: "4 h", 4: "6 h"}
TIER_DOSES = {1: "50 / 100 / 200", 2: "1 / 2 / 4", 3: "1 / 2 / 4", 4: "1 / 2 / 3"}

THIN = Side(style="thin", color="0F131B")
GRID = Border(left=THIN, right=THIN, top=THIN, bottom=THIN)


def fill(color):
    return PatternFill("solid", start_color=color, end_color=color)


def font(color=TEXT, size=10, bold=False, italic=False):
    return Font(name=FONT, color=color, size=size, bold=bold, italic=italic)


def read_diseases():
    inc = (ROOT / "src/core/disease_table.inc").read_text(encoding="utf-8")
    rows = re.findall(r'\{(\d), L"([^"]+)", L"([^"]+)", "[^"]*", L"([^"]+)"\}', inc)
    md = (ROOT / "docs/SICKNESS-TABLE.md").read_text(encoding="utf-8")
    orange = {m.group(1).strip() for m in re.finditer(r"^\|\s*([^|]+?)\s*\|[^|]*\(orange", md, re.M)}
    out = []
    for tier, disease, cure, hunt in rows:
        tier = int(tier)
        rarity = "Legendary" if disease in orange else TIER_RARITY[tier]
        out.append((tier, rarity, disease, cure, hunt))
    return out


def paint_background(ws, cols, rows):
    for r in range(1, rows + 1):
        for c in range(1, cols + 1):
            ws.cell(r, c).fill = fill(BG)
    ws.sheet_view.showGridLines = False


def title(ws, cell, text, sub=None):
    ws[cell] = text
    ws[cell].font = font(GOLD, 18, bold=True)
    if sub:
        below = ws[cell].offset(1, 0)
        below.value = sub
        below.font = font(MUTED, 10, italic=True)


def header_row(ws, row, col, labels):
    for i, label in enumerate(labels):
        c = ws.cell(row, col + i, label)
        c.fill = fill(HEADER)
        c.font = font(GOLD, 10, bold=True)
        c.alignment = Alignment(vertical="center")
        c.border = GRID
    ws.row_dimensions[row].height = 22


def body_cell(ws, row, col, value, alt, color=TEXT, bold=False, center=False):
    c = ws.cell(row, col, value)
    c.fill = fill(PANEL_ALT if alt else PANEL)
    c.font = font(color, 10, bold=bold)
    c.border = GRID
    c.alignment = Alignment(vertical="center", horizontal="center" if center else "left", wrap_text=True)
    return c


def section(ws, row, col, text):
    c = ws.cell(row, col, text)
    c.font = font(GOLD, 12, bold=True)
    return row + 1


def table(ws, row, col, labels, rows):
    header_row(ws, row, col, labels)
    for i, values in enumerate(rows):
        for j, v in enumerate(values):
            body_cell(ws, row + 1 + i, col + j, v, i % 2 == 1)
    return row + len(rows) + 2


def diseases_sheet(wb, diseases):
    ws = wb.active
    ws.title = "Diseases"
    ws.sheet_properties.tabColor = "B77CF0"
    last_row = 12 + len(diseases)
    paint_background(ws, 9, last_row + 2)
    widths = {"A": 2, "B": 20, "C": 13, "D": 28, "E": 34, "F": 34, "G": 2, "H": 2, "I": 2}
    for k, w in widths.items():
        ws.column_dimensions[k].width = w

    title(ws, "B2", "Horizon Hunger — Diseases and cures",
          "Every disease Aloy can catch, the item that cures it and where to hunt for it.")

    # Legend: one line per tier with its color, chance, time and doses.
    ws["B5"] = "Legend"
    ws["B5"].font = font(GOLD, 12, bold=True)
    header_row(ws, 6, 2, ["Tier", "Diseases", "Chance per roll", "Bar fills in", "Medicine doses (Light / Strong / Full)"])
    for i, tier in enumerate(range(1, 5)):
        r = 7 + i
        text, tint = RARITY[TIER_RARITY[tier]]
        c = body_cell(ws, r, 2, TIER_NAME[tier], False, text, bold=True)
        c.fill = fill(tint)
        body_cell(ws, r, 3, f'=COUNTIF($B$13:$B${last_row},{tier})', False, center=True)
        body_cell(ws, r, 4, TIER_CHANCE[tier], False, center=True).number_format = "0%"
        body_cell(ws, r, 5, TIER_FILL_TIME[tier] + " of play", False, center=True)
        unit = " Metal Shards" if tier == 1 else " items"
        body_cell(ws, r, 6, TIER_DOSES[tier] + unit, False, center=True)
    text, tint = RARITY["Legendary"]
    c = ws.cell(11, 2, "Orange text")
    c.font = font(text, 10, bold=True)
    note = ws.cell(11, 3, "means a Legendary part (tier 4). Chances are with a full stomach; "
                          "each missing hunger block multiplies them by 1.05.")
    note.font = font(MUTED, 9, italic=True)

    header_row(ws, 12, 2, ["Tier", "Rarity", "Disease", "Cure", "Where to get it"])
    for i, (tier, rarity, disease, cure, hunt) in enumerate(diseases):
        r = 13 + i
        alt = i % 2 == 1
        text, tint = RARITY[rarity]
        c = body_cell(ws, r, 2, tier, alt, RARITY[TIER_RARITY[tier]][0], bold=True, center=True)
        c.fill = fill(RARITY[TIER_RARITY[tier]][1])
        body_cell(ws, r, 3, rarity, alt, text)
        body_cell(ws, r, 4, disease, alt, bold=True)
        body_cell(ws, r, 5, cure, alt, text)
        body_cell(ws, r, 6, hunt, alt, MUTED)
    ws.auto_filter.ref = f"B12:F{last_row}"
    ws.freeze_panes = "B13"
    ws.cell(last_row + 1, 2, f"=\"Total: \"&COUNTA(D13:D{last_row})&\" diseases\"").font = font(MUTED, 9, italic=True)


def rules_sheet(wb):
    ws = wb.create_sheet("How it works")
    ws.sheet_properties.tabColor = GOLD
    paint_background(ws, 6, 60)
    for k, w in {"A": 2, "B": 34, "C": 22, "D": 60, "E": 2, "F": 2}.items():
        ws.column_dimensions[k].width = w
    title(ws, "B2", "How sickness works", "Default values. Every setting is in HungerMod.ini.")

    r = section(ws, 5, 2, "Catching a disease")
    r = table(ws, r, 2, ["Setting (HungerMod.ini)", "Default", "Meaning"], [
        ("RollEveryMinutes", "5", "One roll every 5 minutes of play, only while healthy"),
        ("ChanceTier1", "5 %", "Metal Shards diseases, with a full stomach"),
        ("ChanceTier2", "3 %", "Green-part diseases"),
        ("ChanceTier3", "2 %", "Blue-part diseases"),
        ("ChanceTier4", "1 %", "Purple and orange-part diseases"),
        ("HungerCoefficient", "1.05", "Chance × 1.05 for each missing hunger block"),
    ])
    ws.cell(r - 1, 2, "Tier 4 is rolled first, then 3, 2 and 1. Only one disease at a time.").font = font(MUTED, 9, italic=True)
    r += 1

    r = section(ws, r, 2, "The sickness bar")
    r = table(ws, r, 2, ["Topic", "Default", "Details"], [
        ("Starts at", "10 %", "When a disease begins"),
        ("Fills up in", "2 / 3 / 4 / 6 h", "Tier 1 / 2 / 3 / 4, counting play time only"),
        ("Colors", "yellow → purple → red", "Blocks 1–3 yellow, 4–7 purple, 8–10 red"),
        ("Weakness", "like hunger", "Max health cap and health drain by sickness level; the worse of both bars applies"),
        ("Last block", "1 HP", "Health is held at 1 HP; a full bar kills Aloy (she respawns still sick, at 50 %)"),
        ("Cured", "bar at 0", "The disease is gone and the bar is hidden"),
    ])

    r = section(ws, r, 2, "Medicine doses (tap the craft key to pick, hold to take)")
    r = table(ws, r, 2, ["Dose", "Tier 1 (Metal Shards)", "Tier 2–3 / Tier 4 (items)"], [
        ("Light Dose", "50 → −20 %", "1 → −20 %   /   1 → −30 %"),
        ("Strong Dose", "100 → −45 %", "2 → −45 %   /   2 → −65 %"),
        ("Full Cure", "200 → −100 %", "4 → −100 %   /   3 → −100 %"),
    ])

    r = section(ws, r, 2, "Food: what one ration portion costs")
    table(ws, r, 2, ["Hunger", "Blocks", "Ingredients per portion"], [
        ("0 – 30 %", "1 – 3", "1 Wild Meat"),
        ("30 – 60 %", "4 – 6", "1 Wild Meat + 1 green meat (bird, mutton, beast rib or haunch, reptile, wing, snowbird, fish, scorpion)"),
        ("60 – 90 %", "7 – 9", "1 Wild Meat + 1 green meat + 1 Rich Meat"),
        ("90 – 100 %", "10", "1 Fiberzest"),
    ])


def main():
    out = Path(sys.argv[1])
    diseases = read_diseases()
    if len(diseases) != 148:
        sys.exit(f"expected 148 diseases, read {len(diseases)}")
    wb = Workbook()
    diseases_sheet(wb, diseases)
    rules_sheet(wb)
    wb.properties.creator = "Horizon Hunger"
    wb.properties.title = "Horizon Hunger — Diseases and cures"
    wb.calculation.fullCalcOnLoad = True  # counts are formulas; compute them on open
    wb.save(out)
    print(f"Wrote {out} ({len(diseases)} diseases)")


if __name__ == "__main__":
    main()
