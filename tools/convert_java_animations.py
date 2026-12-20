"""Converts PatPat (Java) animation resource packs into PatPat for Bedrock's built-in collection.

Usage:
    python tools/convert_java_animations.py <extracted packs dir>

<extracted packs dir> holds one folder per pack, named by its slug below, each an extracted Java
resource pack (pack.mcmeta, assets/...). The result goes into resource_pack/:

    patpat/collection/<slug>/pack.json               name, author, license, link
    patpat/collection/<slug>/animations/*.json        animation configs, Bedrock paths
    textures/patpat/collection/<slug>/*.png
    sounds/patpat/collection/<slug>/*.ogg
    sounds/sound_definitions.json                     "patpat.c.<slug>.<event>" sounds merged in

Only packs whose licenses allow redistribution are listed (CC0-1.0 and MIT).
"""

import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PACK = ROOT / "resource_pack"

# slug: (Modrinth project, folder name in the extracted dir, English name, Russian name, author, license)
PACKS = {
    "explosion": ("patpat-explosion-animation", "Explosion", "Взрыв", "yurndhall", "CC0-1.0"),
    "bonk": ("patpat-bba", "Bonk Bonk", "Бонк", "LopyMine", "CC0-1.0"),
    "metal_pipe": ("patpat-mpa", "Metal Pipe", "Металлическая труба", "LopyMine", "CC0-1.0"),
    "piston": ("patpat-pa", "Piston", "Поршень", "LopyMine", "CC0-1.0"),
    "toy_hammer": ("patpat-tha", "Toy Hammer", "Игрушечный молоток", "LopyMine", "CC0-1.0"),
    "tickle": ("patpat-tm", "Tickle Me", "Щекотка", "mrlemonhog", "MIT"),
    "mwah": ("patpat-mwahmwah", "MwahMwah", "Чмок-чмок", "cheat_r", "CC0-1.0"),
    "nuke": ("patpat-nuke-animation", "Nuke", "Ядерная бомба", "Kolplayyy", "MIT"),
    "dripstone": ("patpat-dripstone-animation", "Dripstone", "Сталактит", "mrlemonhog", "MIT"),
    "mace": ("patpat-patmace", "PatMace", "Булава", "CloudAnit", "MIT"),
    "loomian": ("loomianecstatic", "Loomian Ecstatic", "Loomian Ecstatic", "Athylulllaby", "MIT"),
}

DEFAULT_TEXTURE = "patpat:textures/default/patpat.png"
OWN_HAND = "textures/patpat/hand.png"


def read_json5(path: Path):
    text = path.read_text(encoding="utf-8-sig")
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = "\n".join(re.sub(r"^\s*//.*$", "", line) for line in text.splitlines())
    text = re.sub(r"(?<![:\"\w])//[^\n\"]*$", "", text, flags=re.M)
    text = re.sub(r",(\s*[}\]])", r"\1", text)
    return json.loads(text)


def split_id(identifier: str, default_ns="minecraft"):
    if ":" in identifier:
        ns, path = identifier.split(":", 1)
        return ns, path
    return default_ns, identifier


def convert(src_root: Path):
    sound_defs_path = PACK / "sounds" / "sound_definitions.json"
    sound_defs = json.loads(sound_defs_path.read_text(encoding="utf-8"))
    defs = sound_defs["sound_definitions"]
    for key in [k for k in defs if k.startswith("patpat.c.")]:
        del defs[key]

    # Only the converted packs' folders are replaced; files such as patpat/collection/NOTICE.txt stay.
    for folder in ("patpat/collection", "textures/patpat/collection", "sounds/patpat/collection"):
        root = PACK / folder
        if root.is_dir():
            for child in root.iterdir():
                if child.is_dir():
                    shutil.rmtree(child)

    for slug, (project, name_en, name_ru, author, license_id) in PACKS.items():
        src = src_root / project
        assets = src / "assets"
        if not assets.is_dir():
            print(f"skip {slug}: {src} not found")
            continue
        out = PACK / "patpat" / "collection" / slug
        (out / "animations").mkdir(parents=True, exist_ok=True)
        textures_out = PACK / "textures" / "patpat" / "collection" / slug
        sounds_out = PACK / "sounds" / "patpat" / "collection" / slug

        # Java sound events of every namespace: "ns:event" -> list of "ns:file".
        events = {}
        for sounds_json in assets.glob("*/sounds.json"):
            ns = sounds_json.parent.name
            for event, body in read_json5(sounds_json).items():
                files = []
                for entry in body.get("sounds", []):
                    name = entry if isinstance(entry, str) else entry.get("name", "")
                    files.append(name)
                events[f"{ns}:{event}"] = files

        def bedrock_sound(sound_id: str) -> str:
            ns, event = split_id(sound_id, "patpat")
            key = f"{ns}:{event}"
            if key not in events:
                print(f"  {slug}: sound {key} not in sounds.json")
                return ""
            bedrock_name = f"patpat.c.{slug}.{event}"
            paths = []
            for file_id in events[key]:
                fns, fpath = split_id(file_id, ns)
                ogg = assets / fns / "sounds" / (fpath + ".ogg")
                if not ogg.is_file():
                    print(f"  {slug}: missing {ogg}")
                    continue
                target = sounds_out / (fpath.replace("/", "_") + ".ogg")
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ogg, target)
                paths.append(target.relative_to(PACK).with_suffix("").as_posix())
            if not paths:
                return ""
            defs[bedrock_name] = {"category": "player", "sounds": paths}
            return bedrock_name

        def bedrock_texture(texture_id: str) -> str:
            if texture_id == DEFAULT_TEXTURE:
                return OWN_HAND
            ns, path = split_id(texture_id, "minecraft")
            png = assets / ns / path
            if not png.is_file():
                print(f"  {slug}: missing texture {png}")
                return ""
            target = textures_out / Path(path).name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(png, target)
            return target.relative_to(PACK).as_posix()

        configs = sorted(
            p for p in (assets / "patpat" / "textures").rglob("*") if p.suffix in (".json", ".json5")
        )
        count = 0
        for config_path in configs:
            config = read_json5(config_path)
            animation = config.get("animation", {})
            texture = bedrock_texture(animation.get("texture", ""))
            if not texture:
                continue
            animation["texture"] = texture
            sound = animation.get("sound")
            if isinstance(sound, str):
                animation["sound"] = bedrock_sound(sound)
            elif isinstance(sound, dict):
                sound["id"] = bedrock_sound(sound.get("id", ""))
            (out / "animations" / (config_path.stem + ".json")).write_text(
                json.dumps(config, ensure_ascii=False, indent=4), encoding="utf-8"
            )
            count += 1

        meta = {
            "name": {"en": name_en, "ru": name_ru},
            "author": author,
            "license": license_id,
            "url": f"https://modrinth.com/resourcepack/{project}",
        }
        (out / "pack.json").write_text(json.dumps(meta, ensure_ascii=False, indent=4), encoding="utf-8")
        print(f"{slug}: {count} animation(s)")

    sound_defs_path.write_text(json.dumps(sound_defs, ensure_ascii=False, indent=4), encoding="utf-8")


if __name__ == "__main__":
    convert(Path(sys.argv[1]))
