"""Render the internal Vita build number onto an indexed LiveArea background."""
import argparse
from io import BytesIO
from pathlib import Path
import re

from PIL import Image, ImageDraw, ImageFont


def stamp_background(data, version):
    if not re.fullmatch(r"[0-9]{2}\.[0-9]{2}", version):
        raise ValueError("Expected a Vita build number in NN.NN format")

    with Image.open(BytesIO(data)) as background:
        if background.mode != "P" or background.size != (840, 500):
            raise ValueError("Expected an indexed 840×500 LiveArea background")

        mask = Image.new("L", background.size)
        font = ImageFont.load_default(size=18)
        ImageDraw.Draw(mask).text((808, 475), f"Build {version}",
                                  font=font, fill=255, anchor="rb")
        bounds = mask.getbbox()
        text_mask = mask.crop(bounds)
        region = background.crop(bounds).convert("RGB")
        region.paste((255, 255, 255), (0, 0, region.width, region.height), text_mask)
        indexed = region.quantize(palette=background, dither=Image.Dither.NONE)
        # Keep the original palette and every pixel outside the letters intact.
        coverage = text_mask.point(lambda value: 255 if value else 0)
        background.paste(indexed, bounds[:2], coverage)

        output = BytesIO()
        background.save(output, format="PNG", optimize=True, bits=8)
        return output.getvalue()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("version")
    args = parser.parse_args()
    args.output.write_bytes(stamp_background(args.source.read_bytes(), args.version))
