# PatPat for Minecraft Bedrock on Android

**[Русская версия](README.ru.md)**

Pat mobs in Minecraft on your phone. A port of the Java mod [PatPat](https://github.com/LopyMine/PatPat) by LopyMine,
made for [LeviLauncher](https://github.com/LiteLDev/LeviLauncher-Android). Playing on a computer? There is
[PatPat for Windows](../README.md).

**Sneak** and **tap** a mob with an empty hand. A hand appears above its head and pats it, and the mob squishes down a
little. Tap faster to pat faster.

**[Download](https://github.com/fruit-jazz/PatPat-Bedrock/releases?q=android&expanded=true)**

## Features

- **Pat any living mob**, and other players too.
- **11 animations** to pat with instead of the hand: explosion, bonk, metal pipe, piston, toy hammer, tickle,
  mwah, nuke, dripstone, mace and Loomian Ecstatic. Each has its own sound.
- **An animation for each mob**: bonk for creepers, the pipe for villagers, the hand for everyone else. Or turn patting
  off for some of them.
- **Pat series** (off by default): keep patting and the hand speeds up, the sound gets higher, and a counter
  grows next to it: `x10`, `x50`, `x100`.
- **Stats**: how many pats in total and by mob, your favourite and your best series.
- **Multiplayer**: on a server with the PatPat plugin, players on phones and computers see each other's pats.
- **Settings** in LeviLauncher's mod menu, in English or Russian, following the phone's language.

## Requirements

- Minecraft Bedrock **1.26.71**. The launcher loads the mod on any 1.26.7x, but it was only made for and tried on this one.
- A 64-bit ARM phone (`arm64-v8a`) with Android 9 or newer.
- [LeviLauncher](https://github.com/LiteLDev/LeviLauncher-Android/releases) for Android.

## Installation

1. Download `PatPat-Android-<version>.levipack` from [Releases](https://github.com/fruit-jazz/PatPat-Bedrock/releases?q=android&expanded=true).
2. Import it in LeviLauncher's mod manager and turn it on. Remove the older version first, if there is one.
3. Start Minecraft from LeviLauncher.

## Settings

Open LeviLauncher's mod menu in the game and pick PatPat. Changes are saved at once.

| Page | What's there |
| --- | --- |
| **Look** | the hand, its size and height, hiding it behind walls, squishing and how deep, pat length, arm swing, pat series |
| **Animation** | what to pat with: the PatPat hand or one of the collection |
| **Mobs** | an animation for each kind of mob, or "Don't pat" |
| **Statistics** | your pats in total, your favourite, your best series, by mob |
| **Sound** | the sound and its volume |
| **Controls** | how to pat: sneaking or not, empty hand only, pat players |
| **Other** | sharing pats with the server, status text |

## Multiplayer

On an [Endstone](https://github.com/EndstoneMC/endstone) server with the PatPat plugin, players with the mod see each
other's pats, on Android and on Windows alike. The plugin is `endstone_patpat-*.whl` in the
[releases of PatPat for Windows](https://github.com/fruit-jazz/PatPat-Bedrock/releases). On other servers everyone sees
only their own pats, while others see the arm swing.

## If something doesn't work

Turn on **Other → Status text**, pat a mob and take a screenshot: the lines on the screen say what works and what
doesn't. If the game crashed while patting, start it again: the mod turns off the part that crashed and shows where it
was. Open an issue with that screenshot, your phone's model and the version of Minecraft.

## Building

`scripts/build.ps1` makes `dist/PatPat-Android-<version>.levipack`. It needs Android NDK r28c (its folder in
`ANDROID_NDK_HOME` or given with `-Ndk`), CMake and Ninja; the libraries are downloaded by CMake.

`tools/make_animations.py` turns the pictures in `assets/` into `src/patpat/generated/`, `tools/make_mob_names.py` takes
the mobs' names from the game's language files.

## Credits and license

- [PatPat](https://github.com/LopyMine/PatPat) by LopyMine: the original mod, the hand texture and the sounds.
- Animations of the collection are by the PatPat community on Modrinth, under CC0 and MIT; authors are listed in
  [`NOTICE.txt`](assets/collection/NOTICE.txt).
- [BedrockTools](https://github.com/QYCottage/BedrockTools) (MIT, see [`LICENSE.BedrockTools`](LICENSE.BedrockTools)):
  the byte patterns, the offsets, and the way the game's renderer is called and packets are sent.
- [stb_vorbis](https://github.com/nothings/stb) (public domain) reads the sounds.

LGPL-3.0, like the original mod.
