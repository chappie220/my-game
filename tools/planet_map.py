"""Turn a planet session's --tile-log into a zoomable SVG of a complete cover."""
import argparse
import colorsys
import csv
from html import escape
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("log", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--epoch", type=int)
args = parser.parse_args()
with args.log.open() as file:
    rows = list(csv.DictReader(file))
epoch = args.epoch or max(int(r["epoch"]) for r in rows)
rows = [r for r in rows if int(r["epoch"]) == epoch]
if not rows:
    parser.error("missing epoch")
with args.output.open("w") as file:
    write = lambda text: print(text, file=file)
    write('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 920">'
          '<style>text{fill:#cde4f0;font:18px monospace}rect.tile:hover{fill:#ffe18a}</style>'
          '<rect width="1280" height="920" fill="#101b2c"/>')
    write(f'<text x="30" y="36">OMG    /    COVER {epoch}    /    {len(rows)} TILES</text>')
    for face, label in enumerate(("+X","−X","+Y","−Y","+Z","−Z")):
        x, y = 30 + (face % 3)*414, 90 + (face // 3)*412
        write(f'<text x="{x}" y="{y-9}">{label}</text>')
        for row in rows:
            if int(row["face"]) != face:
                continue
            level = int(row["level"])
            size = 368 / 2**level
            a = x + int(row["x"])*size
            b = y + 368 - (int(row["y"])+1)*size
            color = colorsys.hsv_to_rgb((.59-level*.032)%1,.72,.52+min(1,level/14)*.45)
            fill = "#%02x%02x%02x" % tuple(int(255*c) for c in color)
            title = escape("  ".join(f"{k}={v}" for k,v in row.items()))
            write(f'<rect class="tile" x="{a}" y="{b}" width="{size}" height="{size}" '
                  f'fill="{fill}" stroke="#0c1423" stroke-width="{min(.8,size*.04)}">'
                  f'<title>{title}</title></rect>')
    write('<text x="30" y="903">Hover for ID, priority, state and error in pixels</text></svg>')
