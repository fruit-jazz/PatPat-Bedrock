# PatPat for Endstone

**[Русская версия](README.ru.md)**

The server side of [PatPat for Bedrock](https://github.com/fruit-jazz/PatPat-Bedrock): it shares pats between players
who have the PatPat client mod. Without the plugin everyone sees only their own pats; with it, players with the mod
see others patting, and the one being patted sees the hand right in front of them.

A port of the server side of [PatPat](https://github.com/LopyMine/PatPat) by LopyMine, LGPL-3.0.

## Installation

You need an [Endstone](https://github.com/EndstoneMC/endstone) 0.11 server on the same game version as the players.
Take `endstone_patpat-*.whl` from the [release](https://github.com/fruit-jazz/PatPat-Bedrock/releases/latest) and run:

```bash
pip install endstone_patpat-1.0.3-py3-none-any.whl
```

Or put the `.whl` into the server's `plugins/` folder. The config appears in `plugins/patpat/config.toml`.

## How it works

The mod and the plugin talk through `patpat:*` messages in `ScriptMessagePacket`:

1. On joining a world, the mod sends `patpat:hello` and the plugin answers the same: now it knows who has the mod.
2. A player pats a mob: the mod shows the pat at once and sends `patpat:pat` with the target's runtime ID.
3. The plugin checks the distance to the target, the player list and the rate limit, and sends `patpat:patted` to
   players with the mod near the target. Their mods show the same pat.

Vanilla clients and servers ignore these messages.

## Commands

They need the `patpat.command` permission (operators have it by default).

| Command | What it does |
| --- | --- |
| `/patpat info` | version, players with the mod, rate limit and list mode |
| `/patpat reload` | reload `config.toml` |
| `/patpat ratelimit on/off` | turn the rate limit on or off |
| `/patpat list` | show the list mode and the players |
| `/patpat list mode disabled/whitelist/blacklist` | who may pat: everyone, only those listed, everyone else |
| `/patpat list add/remove <player>` | change the list |
| `/patpat debug on/off` | log every `ScriptMessagePacket` from players (diagnostics) |
| `/patpat test` | send yourself a test pat, to check that the mod gets pats from the server |

The `patpat.bypass` permission lifts the rate limit.

## Building

```bash
pip install build
python -m build --wheel
```
