"""Turns the hand and the animation collection in assets/ into what the mod draws and plays.

A frame is drawn as rectangles of one colour each, so the mod doesn't have to load a texture into the game.
Writes src/patpat/generated/: rectangles.bin (all rectangles, 7 bytes each) and Animations.inc (everything else).
"""
import json
import struct
from pathlib import Path

from PIL import Image

SCALE = 4  # a pixel of series.png is drawn this large in it
LARGEST, STEP = 56, 12  # the longer side of a frame in cells, and how close two colours have to be to become one
ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "src/patpat/generated"

# Ids of the Java edition that are different in Bedrock.
BEDROCK_IDS = {"evoker": "evocation_illager", "villager": "villager_v2", "zombie_villager": "zombie_villager_v2",
               "zombified_piglin": "zombie_pigman", "tropical_fish": "tropicalfish"}
ORDER = ["bonk", "mace", "toy_hammer", "metal_pipe", "piston", "dripstone", "explosion", "nuke", "mwah", "tickle",
         "loomian"]


def rectangles(frame):
    pixels, used = frame.load(), set()
    width, height = frame.size

    def color(x, y):
        r, g, b, a = pixels[x, y]
        if a < 128 or (x, y) in used:
            return None
        return tuple(min(255, (c + STEP // 2) // STEP * STEP) for c in (r, g, b))

    for y in range(height):
        for x in range(width):
            c = color(x, y)
            if c is None:
                continue
            w = 1
            while x + w < width and color(x + w, y) == c:
                w += 1
            h = 1
            while y + h < height and all(color(x + i, y + h) == c for i in range(w)):
                h += 1
            used.update((x + i, y + j) for i in range(w) for j in range(h))
            yield x, y, w, h, *c


def shrink(frame):
    longer = max(frame.size)
    if longer <= LARGEST:
        return frame
    size = tuple(max(1, round(side * LARGEST / longer)) for side in frame.size)
    # Colours weighted by alpha, so the transparent pixels around a drawing don't darken its edge.
    return frame.convert("RGBa").resize(size, Image.BOX).convert("RGBA")


class Output:
    def __init__(self):
        self.rects, self.starts, self.sprites, self.known = [], [0], [], {}

    def sprite(self, path, frames):
        """The number of the sprite made of this picture's frames, and the shape of a frame."""
        if path not in self.known:
            sheet = Image.open(path).convert("RGBA")
            first = len(self.starts) - 1
            for i in range(frames):
                left, right = round(i * sheet.width / frames), round((i + 1) * sheet.width / frames)
                small = shrink(sheet.crop((left, 0, right, sheet.height)))
                self.rects += rectangles(small)
                self.starts.append(len(self.rects))
            self.known[path] = len(self.sprites), sheet.width / frames / sheet.height
            self.sprites.append((path.relative_to(ROOT).as_posix(), first, frames, *small.size))
            counts = [b - a for a, b in zip(self.starts[first:], self.starts[first + 1:])]
            print(f"{path.relative_to(ROOT)}: {small.size}, rectangles per frame {min(counts)}-{max(counts)}")
        return self.known[path]


    def glyphs(self, path, columns, rows):
        """Digits in a grid, each a frame of its own; returns the first frame and the size of one."""
        sheet, first = Image.open(path).convert("RGBA"), len(self.starts) - 1
        width, height = sheet.width // columns // SCALE, sheet.height // rows // SCALE
        small = sheet.resize((columns * width, rows * height), Image.NEAREST)
        for row in range(rows):
            for column in range(columns):  # the last row and column of a cell are empty
                left, top = column * width, row * height
                self.rects += rectangles(small.crop((left, top, left + width - 1, top + height - 1)))
                self.starts.append(len(self.rects))
        return first, columns, width - 1, height - 1


def number(source, *keys, default=0.0):
    return float(next((source[key] for key in keys if key in source), default))


def cpp(value):
    text = f"{value:g}"
    return text + ("F" if "." in text or "e" in text else ".F")


def quoted(text):
    return json.dumps(text, ensure_ascii=False)


def bedrock_id(name):
    name = name.removeprefix("minecraft:")
    return "" if name == "all" else BEDROCK_IDS.get(name, name)


out, looks, presets = Output(), [], []
sounds = [f"sounds/{name}.ogg" for name in ("pat", "pat1", "pat2")]
hand = ROOT / "assets/hand.png"
index, _ = out.sprite(hand, 5)
looks.append(f'{{"", {index}, 240.F, 1.F, 1.F, 0.F, 0.F, 0.F, {{0, 3, .95F, 1.05F, 1.F}}}}')
presets.append(("hand", "Hand", "Рука", "LopyMine", 0, 1))

for name in ORDER:
    folder = ROOT / "assets/collection" / name
    about = json.loads((folder / "pack.json").read_text(encoding="utf-8"))
    ogg, = folder.glob("*.ogg")
    sounds.append(ogg.relative_to(ROOT / "assets").as_posix())
    first = len(looks)
    for file in sorted((folder / "animations").glob("*.json")):
        data = json.loads(file.read_text(encoding="utf-8"))
        animation = data["animation"]
        frame, sound = animation["frame"], animation["sound"]
        picture = folder / Path(animation["texture"]).name
        index, shape = out.sprite(picture if picture.exists() else hand, frame["totalFrames"])
        # The longer side of a frame is one unit.
        scale_x = number(frame, "scaleX", default=1) * min(shape, 1)
        scale_y = number(frame, "scaleY", default=1) * min(1 / shape, 1)
        low, high = (number(sound, f"{k}_pitch", f"{k}Pitch", default=1) for k in ("min", "max"))
        values = (float(animation["duration"]), scale_x, scale_y, .85 * number(frame, "offsetX"),
                  -number(frame, "offsetY"), .85 * number(frame, "offsetZ"))
        for entity in data["entities"]:
            looks.append(f"{{{quoted(bedrock_id(entity))}, {index}, {', '.join(map(cpp, values))}, "
                         f"{{{len(sounds) - 1}, 1, {cpp(low)}, {cpp(high)}, {cpp(number(sound, 'volume', default=1))}}}}}")
    presets.append((name, about["name"]["en"], about["name"]["ru"], about["author"], first, len(looks) - first))

digits = out.glyphs(ROOT / "assets/series.png", 11, 4)

lines = ["// Made by tools/make_animations.py. Mob ids are without \"minecraft:\"; an empty one is for every mob.", ""]
lines += ["constexpr std::uint32_t kFrameStarts[] = {"]
lines += ["    " + ", ".join(map(str, out.starts[i:i + 16])) + "," for i in range(0, len(out.starts), 16)] + ["};", ""]
lines += ["// first frame, frames, cells across and down", "constexpr Sprite kSprites[] = {"]
lines += [f"    {{{first}, {frames}, {w}, {h}}}, // {path}" for path, first, frames, w, h in out.sprites] + ["};", ""]
lines += ["// first frame, how many in a row, cells across and down: \"x0123456789\" in a row for every colour",
          f"constexpr Glyphs kGlyphs{{{', '.join(map(str, digits))}}};", ""]
lines += ["// mob, sprite, ms, width, height, right, up, away, {sound, sounds, pitch from, pitch to, volume}",
          "constexpr Look kLooks[] = {"] + [f"    {look}," for look in looks] + ["};", ""]
lines += ["constexpr Preset kPresets[] = {"]
lines += [f"    {{{quoted(id)}, {quoted(en)}, {quoted(ru)}, {quoted(author)}, {first}, {count}}},"
          for id, en, ru, author, first, count in presets] + ["};", ""]
OUT.mkdir(parents=True, exist_ok=True)
(OUT / "Animations.inc").write_text("\n".join(lines), encoding="utf-8", newline="\n")
(OUT / "Sounds.inc").write_text(
    "// Made by tools/make_animations.py.\n" + "".join(f'PATPAT_SOUND({i}, "{s}")\n' for i, s in enumerate(sounds)),
    encoding="utf-8", newline="\n")
(OUT / "rectangles.bin").write_bytes(b"".join(struct.pack("7B", *r) for r in out.rects))
print(len(out.rects), "rectangles,", len(looks), "looks,", len(sounds), "sounds")
