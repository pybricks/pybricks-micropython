#!/usr/bin/env python3
#
# SPDX-License-Identifier: MIT
# Copyright (c) 2025 Nicolas Schodet
#

"""Convert a font to format used by pbio."""

import argparse
import re
from dataclasses import dataclass
from pathlib import PurePath

import freetype
from PIL import Image

# Fixed point 26.6 format.
Q = 6

template = """\
// This is a generated file, edit with care.
//
// {self.name}, {self.size}px

#include <pbio/font.h>

#if PBIO_CONFIG_IMAGE

static const uint8_t {ident}_data[] = {{
    {data_table},
}};

static const pbio_font_kerning_t {ident}_kernings[] = {{
    // previous char, kerning
{kernings_table}
}};

static const pbio_font_glyph_t {ident}_glyphs[] = {{
    // width, height, advance, left, top, data_index, kerning_index
{glyphs_table}
    {{ 0, 0, 0, 0, 0, 0, {last_kerning_index} }}
}};

const pbio_font_t {ident} = {{
    .first = {self.first},
    .last = {self.last},
    .line_height = {self.line_height},
    .top_max = {self.top_max},
    .glyphs = {ident}_glyphs,
    .data = {ident}_data,
    .kernings = {ident}_kernings,
    .family_name = "{self.family_name}",
    .style_name = "{self.style_name}",
}};

#endif // PBIO_CONFIG_IMAGE"""


@dataclass
class Glyph:
    """Information on a single glyph."""

    char: int
    width: int
    height: int
    advance: int
    left: int
    top: int
    data: list[int]
    kernings: dict[int, int]


class Font:
    """Information on a font."""

    def __init__(
        self,
        name: str,
        ident: str,
        size: int,
        first: int,
        last: int,
    ):
        self.name = name
        self.ident = ident
        self.size = size
        self.first = first
        self.last = last
        self.glyphs: list[Glyph] = []

    def load_face(self, font: str, face_index: int, nudge: str) -> None:
        """Load font from FreeType face.

        Characters in ``nudge`` are moved to the left by 2/64 pixel. This helps
        if a stem just reaches the center of one more pixel, which would make it
        one pixel wider than that of other characters.
        """
        face = freetype.Face(font, face_index)

        self.family_name = face.family_name.decode()
        self.style_name = face.style_name.decode()

        face.set_pixel_sizes(self.size, self.size)

        load_flags = (
            freetype.FT_LOAD_RENDER
            | freetype.FT_LOAD_TARGET_MONO
            | freetype.FT_LOAD_MONOCHROME
        )

        self.line_height = face.size.height >> Q
        self.top_max = 0

        identity = freetype.Matrix(0x10000, 0, 0, 0x10000)

        for c in range(self.first, self.last + 1):
            delta = freetype.Vector(-2 if chr(c) in nudge else 0, 0)
            face.set_transform(identity, delta)
            face.load_char(c, load_flags)
            bitmap = face.glyph.bitmap
            kernings = {}
            if face.has_kerning:
                for prev in range(self.first, self.last + 1):
                    kerning = face.get_kerning(prev, c).x >> Q
                    if kerning != 0:
                        kernings[prev] = kerning
            glyph = Glyph(
                c,
                bitmap.width,
                bitmap.rows,
                face.glyph.advance.x >> Q,
                face.glyph.bitmap_left,
                face.glyph.bitmap_top,
                self.read_face_bitmap(bitmap),
                kernings,
            )
            self.glyphs.append(glyph)
            self.top_max = max(self.top_max, glyph.top)

    @staticmethod
    def read_face_bitmap(bitmap: freetype.Bitmap) -> list[int]:
        """Read a freetype bitmap."""
        data = []
        assert bitmap.pixel_mode == freetype.FT_PIXEL_MODE_MONO
        for row in range(0, bitmap.rows):
            index = row * bitmap.pitch
            data += bitmap.buffer[index : index + (bitmap.width + 7) // 8]
        return data

    def load_image(self, filename: str) -> None:
        """Load font from image."""
        im = Image.open(filename).convert("1", dither=Image.Dither.NONE)
        imwidth, imheight = im.size
        rows = imheight // self.size
        cols = (self.last - self.first + 1 + (rows - 1)) // rows
        gwidth = imwidth // cols
        gheight = self.size
        data = im.get_flattened_data()

        self.line_height = gheight
        self.top_max = gheight
        self.family_name = self.name.replace("_", " ").capitalize()
        self.style_name = "Regular"

        pad = (gwidth + 7) // 8 * 8 - gwidth

        for c in range(self.first, self.last + 1):
            index = c - self.first
            row = index // cols
            col = index % cols
            start = row * gheight * imwidth + col * gwidth
            pixels = list(
                data[start + y * imwidth : start + y * imwidth + gwidth]
                for y in range(gheight)
            )
            glyph = Glyph(
                c,
                gwidth,
                gheight,
                gwidth + 1,
                0,
                gheight,
                self.read_image_bitmap(pixels),
                {},
            )
            self.glyphs.append(glyph)

    @staticmethod
    def read_image_bitmap(pixels: list[list[int]]) -> list[int]:
        """Read a glyph bitmap from image data."""
        bitmap: list[int] = []
        for row in pixels:
            n_bytes = (len(row) + 7) // 8
            msb = n_bytes * 8 - 1
            binary = sum(1 << (msb - i) if p < 128 else 0 for (i, p) in enumerate(row))
            bitmap.extend(binary.to_bytes(n_bytes, byteorder="big"))
        return bitmap

    def dump(self) -> str:
        """Return the font in source code format."""
        data: list[int] = []
        data_indices = []
        for g in self.glyphs:
            data_indices.append(len(data))
            data.extend(g.data)
        data_table = ",\n    ".join(
            ", ".join(f"{x:#04x}" for x in data[i : i + 12])
            for i in range(0, len(data), 12)
        )
        kernings: list[str] = []
        kerning_indices = []
        for g in self.glyphs:
            kerning_indices.append(len(kernings))
            for prev, kerning in g.kernings.items():
                cc = chr(prev) + chr(g.char)
                kernings.append(f"    {{ {prev}, {kerning} }}, // {cc!r}")
        kernings_table = "\n".join(kernings)
        last_kerning_index = len(kernings)
        glyphs = []
        for g, di, ki in zip(self.glyphs, data_indices, kerning_indices):
            c = chr(g.char)
            glyphs.append(
                f"    {{ {g.width:2}, {g.height:2}, {g.advance:2}, {g.left:2},"
                f" {g.top:2}, {di:3}, {ki:3} }}, // {c!r}"
            )
        glyphs_table = "\n".join(glyphs)
        ident = "pbio_font_" + self.ident
        return template.format_map(vars())


p = argparse.ArgumentParser(description=__doc__)
p.add_argument("font", help="Font file")
p.add_argument("size", type=int, help="Font pixel size")
p.add_argument("--image", action="store_true", help="Convert from image")
p.add_argument("--face-index", type=int, default=0, help="Face index inside font file")
p.add_argument("--nudge", default="", help="Characters to move left by 2/64 pixel")
p.add_argument("-f", "--first", type=int, default=32, help="First glyph")
p.add_argument("-l", "--last", type=int, default=127, help="Last glyph")

options = p.parse_args()

name = PurePath(options.font).stem
ident = "{}_{}".format(
    re.sub(r"[^a-z0-9_]", "", name.lower().replace("-", "_")), options.size
)
font = Font(
    name,
    ident,
    options.size,
    options.first,
    options.last,
)
if not options.image:
    font.load_face(options.font, options.face_index, options.nudge)
else:
    font.load_image(options.font)
print(font.dump())
