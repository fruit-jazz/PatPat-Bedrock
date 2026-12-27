# PatPat for Minecraft Bedrock

**[Русская версия](README.ru.md)**

Pat mobs in Minecraft Bedrock. A port of the Java mod [PatPat](https://github.com/LopyMine/PatPat) by LopyMine,
made as a client mod for [LeviLamina](https://github.com/LiteLDev/LeviLamina) and installed with
[LeviLauncher](https://github.com/LiteLDev/LeviLauncher).

Hold **Shift** and **right-click** a mob with an empty hand. A hand appears above its head and pats it, the mob
squishes down a little, turns its head to you and answers: cats purr, dogs pant. Click faster to pat faster, or hold
the button to keep patting.

**[Download the latest release](https://github.com/fruit-jazz/PatPat-Bedrock/releases/latest)**

Playing on a phone? **[PatPat for Android](android/README.md)** is a version for LeviLauncher on Android, and players on
phones and computers can see each other's pats.

## Features

- **Pat any living mob**, and other players too.
- **Mobs react**: they turn their head to whoever pats them and make their sound.
- **11 animations** to pat with instead of the hand: explosion, bonk, metal pipe, piston, toy hammer, tickle,
  mwah, nuke, dripstone, mace and Loomian Ecstatic.
- **An animation for each mob**: bonk for creepers, the pipe for villagers, the hand for everyone else.
- **Pat series** (off by default): keep patting and the hand speeds up, the sound gets higher, and a counter
  grows next to it: `x10`, `x50`, `x100`.
- **Stats**: how many pats in total, by mob and by player, with players' faces taken from their skins, your
  favourite and your best series.
- **Camera dip**: your view dips when another player pats you.
- **Settings menu** on **P**, with a live preview you can pat. In English or Russian, following the game's language.
- **Multiplayer**: on an [Endstone](https://github.com/EndstoneMC/endstone) server with the PatPat plugin, everyone
  with the mod sees each other's pats.
- **Custom animations** from ordinary resource packs, like in the Java mod.

## Requirements

- Minecraft Bedrock for Windows **1.26.60**. The mod won't load on other versions.
- LeviLauncher with LeviLamina 26.60.9 or newer from the 26.60 line (turn LeviLamina on in the version's settings).

## Installation

1. Download `PatPat-<version>-client-windows-x64.zip` from [Releases](https://github.com/fruit-jazz/PatPat-Bedrock/releases).
2. In LeviLauncher open your version → **Mods** → **Import** and pick the zip. Or unpack the `PatPat` folder into
   the `mods` folder of your instance.
3. Start the game. The mod installs and turns on its resource pack (hands, sounds, animations) by itself.

If the hand doesn't show up, import `PatPat.mcpack` from the release and turn it on in
**Settings → Global Resources**.

## Settings

Press **P** in game to open the menu (the key can be changed in the controls settings). Tab switches pages, Esc or
P closes it. Changes are saved at once.

| Page | What's there |
| --- | --- |
| **Home** | how to pat (sneak or not, empty hand only, pat players), pat series, sounds and volume |
| **Look** | the hand, squishing and how deep, hiding the name tag, mob reactions, arm swing, camera dip, hand position |
| **Animations** | what to pat with: the PatPat hand or one of the collection |
| **Mobs** | click a mob's picture to stop or allow patting it, click its name to give it its own animation |
| **Stats** | your pats in total, your favourite, your best series, by mob and by player |
| **Other** | sharing pats with the server, installing the resource pack, debug log, reset to defaults |

Everything is also stored in `mods/PatPat/config/config.json`.

## Multiplayer

Install the plugin from [`endstone-plugin/`](endstone-plugin) on an Endstone server (`endstone_patpat-*.whl` from
the release), and players with the mod see each other's pats; the one being patted sees the hand right in front
of them. On other servers everyone sees only their own pats, while others see the arm swing. Sharing can be turned
off on the Other page.

## Custom animations

Any mob can get its own animation from an ordinary Bedrock resource pack. The pack holds a strip of frames, a
sound and a JSON file in `patpat/animations/`:

```text
my_pack/
├── manifest.json
├── patpat/animations/piston.json
├── textures/patpat/piston.png      frames left to right in one strip
└── sounds/
    ├── sound_definitions.json      the "patpat.piston" sound
    └── patpat/piston.ogg
```

```json
{
    "version": "1.0.0",
    "priority": 0,
    "animation": {
        "texture": "textures/patpat/piston.png",
        "duration": 300,
        "frame": { "totalFrames": 5, "scaleX": 1, "scaleY": 1, "offsetX": 0, "offsetY": 0, "offsetZ": 0 },
        "sound": { "id": "patpat.piston", "min_pitch": 0.5, "max_pitch": 1.5, "volume": 0.8 }
    },
    "blacklist": false,
    "entities": ["minecraft:zombie"]
}
```

- `texture`: path from the pack's root; `.png` may be left out.
- `duration`: length in milliseconds; `frame.totalFrames`: how many frames the strip has.
- `sound`: a sound from `sound_definitions.json`, as a name or an object with volume and pitch range.
- `entities`: who it is for: `"all"`, a mob ID, or `{ "id": ..., "name": ..., "uuid": ..., "from": [{ "name": ..., "uuid": ... }] }`,
  where `name` is a name tag or a player's name and `from` is who pats.
- `blacklist: true`: for everyone except those listed. `priority`: higher is checked first.

Turn the pack on in **Global Resources**; it is picked up the next time you join a world. Packs sent by servers are
not used. A ready example is `PatPat-Piston-Example.mcpack` in the release: zombies get patted with a piston.
Packs of the Java mod can be converted with [`tools/convert_java_animations.py`](tools/convert_java_animations.py).

## Building

You need [xmake](https://xmake.io) 3.x, Visual Studio 2026 Build Tools (MSVC and the Windows SDK; VS 2022 can't
build LeviLamina), LLVM 22+ with `C:\Program Files\LLVM\bin` in `PATH`, and `git config --global core.longpaths true`.

```bash
xmake repo -u
xmake f -a x64 -m release -p windows --vs=2026 -y
xmake -y
```

The first build is long, since LeviLamina is built from source. The mod ends up in `bin/PatPat/`, with a zip for
LeviLauncher and `PatPat.mcpack` next to it.

To release a version, change it in `lip.toml` and `xmake.lua` and push the tag `v<version>`: CI builds the mod and
the plugin and makes the release.

## Known issues

- With Vibrant Visuals the hand is drawn too dark.

## Credits and license

- [PatPat](https://github.com/LopyMine/PatPat) by LopyMine: the original mod, the hand texture and the sounds.
- Animations of the collection are by the PatPat community on Modrinth, under CC0 and MIT; authors are listed in
  [`NOTICE.txt`](resource_pack/patpat/collection/NOTICE.txt).

LGPL-3.0, like the original mod.
