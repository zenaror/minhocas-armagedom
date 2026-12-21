"""Apply user-provided LiveArea art to a Worms Armageddon VPK."""
import argparse
from copy import copy
from io import BytesIO
import os
from pathlib import Path
import re
import struct
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

from stamp_build import stamp_background

ART = {
    "icon0.png": (128, 128),
    "livearea/contents/bg0.png": (840, 500),
    "livearea/contents/startup.png": (280, 158),
    "pic0.png": (960, 544),
}


def read_art(directory, name, dimensions):
    path = directory / name
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n" or len(data) < 29:
        raise ValueError(f"{path}: expected a PNG")
    length, chunk, width, height, depth, color, compression, filtering, interlace = struct.unpack_from(
        ">I4sIIBBBBB", data, 8
    )
    if (length, chunk, width, height) != (13, b"IHDR", *dimensions):
        raise ValueError(f"{path}: expected {dimensions[0]}×{dimensions[1]} pixels")
    if depth != 8 or color not in (2, 3) or compression or filtering or interlace:
        raise ValueError(f"{path}: expected 8-bit indexed or RGB PNG without interlacing")
    if color == 3:
        return data
    try:
        from PIL import Image, features
    except ImportError as exc:
        raise ValueError("Converting RGB PNGs requires Pillow with libimagequant") from exc
    if not features.check_feature("libimagequant"):
        raise ValueError("Converting RGB PNGs requires Pillow with libimagequant")
    with Image.open(BytesIO(data)) as image:
        indexed = image.quantize(colors=256, method=Image.Quantize.LIBIMAGEQUANT)
    output = BytesIO()
    indexed.save(output, format="PNG", optimize=True, bits=8)
    return output.getvalue()


def update_metadata(data, version):
    magic, _, keys, values, count = struct.unpack_from("<4s4I", data)
    if magic != b"\x00PSF":
        raise ValueError("Invalid param.sfo signature")
    fields = {}
    for index in range(count):
        key, _, length, _, offset = struct.unpack_from("<HHIII", data, 20 + index * 16)
        name = data[keys + key:data.index(b"\0", keys + key)]
        fields[name] = (values + offset, length)

    def value(name):
        offset, length = fields[name]
        return data[offset:offset + length].rstrip(b"\0")

    if value(b"TITLE_ID") != b"WAVT00005" or value(b"TITLE") != b"Worms Armageddon":
        raise ValueError("Expected the existing Worms Armageddon bubble (WAVT00005)")
    offset, length = fields[b"APP_VER"]
    if length != 6 or not re.fullmatch(rb"\d{2}\.\d{2}", value(b"APP_VER")):
        raise ValueError("Invalid APP_VER in the base package")
    return data[:offset] + version.encode() + b"\0" + data[offset + length:]


def package(base, art, output, version):
    if base.resolve() == output.resolve():
        raise ValueError("Choose a different output path from the base package")
    replacements = {f"sce_sys/{name}": read_art(art, name, size) for name, size in ART.items()}
    background = "sce_sys/livearea/contents/bg0.png"
    replacements[background] = stamp_background(replacements[background], version)
    replacements["sce_sys/livearea/contents/template.xml"] = Path(__file__).with_name("template.xml").read_bytes()
    with ZipFile(base) as source, tempfile.NamedTemporaryFile(dir=output.parent) as staged:
        metadata_path = "sce_sys/param.sfo"
        replacements[metadata_path] = update_metadata(source.read(metadata_path), version)
        with ZipFile(staged, "w", compression=ZIP_DEFLATED) as target:
            for item in source.infolist():
                if item.filename not in replacements:
                    target.writestr(copy(item), source.read(item))
            for name, data in replacements.items():
                target.writestr(name, data)
        with ZipFile(staged) as target:
            if target.testzip() is not None or target.read("eboot.bin") != source.read("eboot.bin"):
                raise ValueError("Package verification failed")
        # Publish only after verification, without replacing an existing output.
        os.link(staged.name, output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("art", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--version", required=True, help="VPK APP_VER, in NN.NN format")
    args = parser.parse_args()
    if not re.fullmatch(r"[0-9]{2}\.[0-9]{2}", args.version):
        parser.error("--version must be in NN.NN format")
    package(args.base, args.art, args.output, args.version)
