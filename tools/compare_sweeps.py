"""Check both final frames for all six presets and camera tracks. Requires Pillow."""
from __future__ import annotations

import argparse
import csv
import hashlib
import io
from pathlib import Path

from PIL import Image, ImageChops


def measure(left: Path, right: Path) -> dict:
    images = []
    hashes = []
    for path in (left, right):
        payload = path.read_bytes()
        hashes.append(hashlib.sha256(payload).hexdigest())
        with Image.open(io.BytesIO(payload)) as im:
            images.append(im.convert("RGB"))
    if images[0].size != images[1].size:
        raise ValueError(f"Dimensions differ for {left} and {right}")
    w, h = images[0].size
    diff = ImageChops.difference(*images)
    r, g, b = diff.split()
    histogram = ImageChops.lighter(ImageChops.lighter(r, g), b).histogram()
    total = sum((i % 256) * n for i, n in enumerate(diff.histogram()))
    return dict(width=w, height=h, changed=w*h-histogram[0],
                peak=max(i for i, n in enumerate(histogram) if n),
                over8=sum(histogram[9:]), abs_sum=total,
                mae_rgb=f"{total/(3*w*h):.10f}",
                sha256_v30=hashes[0], sha256_v31=hashes[1])


def compare(folder: Path, write: bool):
    results = []
    for path in sorted(folder.glob("r[0-9][0-9]")):
        for track in ("static", "moving"):
            for preset in ("raster", "shadows", "balanced", "quality", "linear2x", "neural2x"):
                name = f"{track}-{preset}.png"
                row = dict(scene=folder.name, run=path.name, track=track, preset=preset)
                row.update(measure(path/"v30"/name, path/"v31"/name))
                results.append(row)
    if not results:
        raise ValueError(f"No sweep rounds in {folder}")
    dest = folder/"image-diff.csv"
    if write:
        with dest.open("w", newline="", encoding="utf-8") as stream:
            out = csv.DictWriter(stream, fieldnames=list(results[0]))
            out.writeheader()
            out.writerows(results)
    with dest.open("r", newline="", encoding="utf-8-sig") as stream:
        expected = list(csv.DictReader(stream))
    if [{k:str(v) for k, v in r.items()} for r in results] != expected:
        raise ValueError(f"PNG / CSV mismatch in {dest}")
    exact = sum(row["changed"] == 0 for row in results)
    print(f"{folder.name}  {exact}/{len(results)} identical RGB, "
          f"peak {max(x['peak'] for x in results)}, "
          f"max MAE {max(float(x['mae_rgb']) for x in results):.8f}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, default=Path("docs/performance/data"))
    parser.add_argument("--write", action="store_true", help="Record new CSVs. Default is compare only.")
    args = parser.parse_args()
    folders = sorted(p for p in (args.data/"match").glob("*") if p.is_dir())
    if not folders:
        parser.error("Expected match/<scene>/r## with all PNGs. Use the complete data archive.")
    for folder in folders:
        compare(folder, args.write)


if __name__ == "__main__":
    main()
