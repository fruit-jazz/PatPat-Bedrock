"""Writes src/patpat/generated/MobNames.inc: what the game calls its mobs, for the menu.

usage: make_mob_names.py <folder with the game's en_US.lang and ru_RU.lang>
"""
import json
import sys
from pathlib import Path

MOBS = """allay armadillo axolotl bat bee blaze bogged breeze camel camel_husk cat cave_spider chicken cod copper_golem
cow creaking creeper dolphin donkey drowned elder_guardian ender_dragon enderman endermite evocation_illager fox frog
ghast glow_squid goat guardian happy_ghast hoglin horse husk iron_golem llama magma_cube mooshroom mule nautilus ocelot
panda parched parrot phantom pig piglin piglin_brute pillager polar_bear pufferfish rabbit ravager salmon sheep shulker
silverfish skeleton skeleton_horse slime sniffer snow_golem spider squid stray strider tadpole trader_llama
tropicalfish turtle vex villager_v2 vindicator wandering_trader warden witch wither wither_skeleton wolf zoglin zombie
zombie_horse zombie_nautilus zombie_pigman zombie_villager_v2""".split()


def names(file):
    found = {}
    for line in Path(sys.argv[1], file).read_text(encoding="utf-8-sig").splitlines():
        key, equals, value = line.partition("=")
        if equals and key.startswith("entity.") and key.endswith(".name"):
            found[key[7:-5]] = value.split("\t")[0].strip()
    return found


english, russian = names("en_US.lang"), names("ru_RU.lang")
missing = [mob for mob in MOBS if mob not in english or mob not in russian]
if missing:
    print("no name for", missing)
quoted = lambda text: json.dumps(text, ensure_ascii=False)
out = Path(__file__).resolve().parent.parent / "src/patpat/generated/MobNames.inc"
out.write_text("// Made by tools/make_mob_names.py.\n" + "".join(
    f"{{{quoted(mob)}, {quoted(english[mob])}, {quoted(russian[mob])}}},\n" for mob in MOBS if mob not in missing),
    encoding="utf-8", newline="\n")
