"""PatPat for Endstone: shares pats between the players who have the PatPat mod.

Port of the server side of PatPat (https://github.com/LopyMine/PatPat): the mod tells the server who it
patted, the server checks the pat (distance, rate limit, player list) and tells the other players with the
mod nearby, whose mods then play the pat too.
"""

# No "from __future__ import annotations" here: Endstone reads the event type of a handler from its
# annotation at runtime, and string annotations make it reject the handler.
import math
import uuid

from endstone import ColorFormat, Player
from endstone.actor import Actor, Mob
from endstone.command import Command, CommandSender
from endstone.event import PacketReceiveEvent, PlayerQuitEvent, event_handler
from endstone.plugin import Plugin

from . import protocol

PLUGIN_VERSION = "1.0.3"
LIST_MODES = ("disabled", "whitelist", "blacklist")


def _distance(a: Actor, b: Actor) -> float:
    la, lb = a.location, b.location
    return math.sqrt((la.x - lb.x) ** 2 + (la.y - lb.y) ** 2 + (la.z - lb.z) ** 2)


class PatPatPlugin(Plugin):
    prefix = "PatPat"
    api_version = "0.11"

    commands = {
        "patpat": {
            "description": "Manage PatPat",
            "usages": [
                "/patpat (info|reload|test)<action: PatPatAction>",
                "/patpat (ratelimit|debug)<option: PatPatOption> (on|off)<state: PatPatState>",
                # Each usage names its "list" literal differently: Endstone warns about a reused enum name.
                "/patpat (list)<list: PatPatListEdit> (add|remove)<action: PatPatListAction> <player: str>",
                "/patpat (list)<list: PatPatListSet> (mode)<mode: PatPatListModeWord>"
                " (disabled|whitelist|blacklist)<value: PatPatListMode>",
                "/patpat (list)<list: PatPatListShow>",
            ],
            "permissions": ["patpat.command"],
        },
    }

    permissions = {
        "patpat.command": {
            "description": "Allows managing PatPat with /patpat.",
            "default": "op",
        },
        "patpat.bypass": {
            "description": "Pats of this player are not rate limited.",
            "default": "op",
        },
    }

    def on_enable(self) -> None:
        self.save_default_config()
        self.reload_config()
        self.modded: dict[uuid.UUID, str] = {}  # players with the mod -> mod version
        self.tokens: dict[uuid.UUID, int] = {}  # rate limit buckets, only players below the limit
        self.register_events(self)
        self.server.scheduler.run_task(self, self._refill_tokens, delay=20, period=20)
        self._refill_ticks = 0
        self.logger.info(f"PatPat {PLUGIN_VERSION} enabled, protocol {protocol.PROTOCOL_VERSION}")

    # ------------------------------------------------------------------------------------------------
    # Config

    def _setting(self, key: str, default):
        return self.config.get(key, default)

    def _rate_limit(self, key: str, default):
        return self.config.get("rate_limit", {}).get(key, default)

    # ------------------------------------------------------------------------------------------------
    # Network

    def _send(self, player: Player, message_id: str, value: str) -> None:
        player.send_packet(protocol.SCRIPT_MESSAGE_PACKET, protocol.encode(message_id, value))

    @event_handler
    def on_packet_receive(self, event: PacketReceiveEvent) -> None:
        if event.packet_id != protocol.SCRIPT_MESSAGE_PACKET:
            return
        message = protocol.decode(event.payload)
        if self._setting("debug", False):
            who = event.player.name if event.player else f"unknown player ({event.address})"
            self.logger.info(f"script message from {who}: {message or event.payload.hex()}")
        if message is None or not message[0].startswith("patpat:") or event.player is None:
            return
        event.is_cancelled = True  # ours: vanilla doesn't need to see it
        message_id, value = message
        if message_id == protocol.HELLO:
            self._on_hello(event.player, value)
        elif message_id == protocol.PAT:
            self._on_pat(event.player, value)

    @event_handler
    def on_player_quit(self, event: PlayerQuitEvent) -> None:
        self.modded.pop(event.player.unique_id, None)
        self.tokens.pop(event.player.unique_id, None)

    def _on_hello(self, player: Player, value: str) -> None:
        version = value.split("|", 1)[1] if "|" in value else "?"
        self.modded[player.unique_id] = version
        self._send(player, protocol.HELLO, f"{protocol.PROTOCOL_VERSION}|{PLUGIN_VERSION}")
        self.logger.info(f"{player.name} has PatPat {version}")

    def _on_pat(self, sender: Player, value: str) -> None:
        if sender.unique_id not in self.modded:
            if self._setting("debug", False):
                self.logger.info(f"pat from {sender.name} ignored: no hello from this player")
            return
        try:
            target_id = int(value)
        except ValueError:
            return
        if not self._may_pat(sender) or not self._take_token(sender):
            return

        target = self._find_actor(sender, target_id)
        if target is None or not isinstance(target, Mob):
            return
        if _distance(sender, target) > float(self._setting("max_pat_distance", 8.0)):
            return

        broadcast = float(self._setting("broadcast_distance", 64.0))
        payload = f"{target.runtime_id}|{sender.runtime_id}|{sender.name}"
        for player in self.server.online_players:
            if player.unique_id == sender.unique_id or player.unique_id not in self.modded:
                continue
            if player.dimension.name != target.dimension.name or _distance(player, target) > broadcast:
                continue
            self._send(player, protocol.PATTED, payload)

    @staticmethod
    def _find_actor(near: Player, runtime_id: int) -> Actor | None:
        for actor in near.dimension.actors:
            if actor.runtime_id == runtime_id:
                return actor
        return None

    # ------------------------------------------------------------------------------------------------
    # Checks

    def _may_pat(self, player: Player) -> bool:
        mode = str(self._setting("list_mode", "disabled")).lower()
        if mode not in ("whitelist", "blacklist"):
            return True
        listed = player.name.lower() in {str(name).lower() for name in self._setting("players", [])}
        return listed if mode == "whitelist" else not listed

    def _take_token(self, player: Player) -> bool:
        if not self._rate_limit("enabled", False):
            return True
        if player.has_permission(str(self._rate_limit("permission_bypass", "patpat.bypass"))):
            return True
        limit = int(self._rate_limit("token_limit", 20))
        available = self.tokens.get(player.unique_id, limit) - 1
        if available < 0:
            return False
        self.tokens[player.unique_id] = available
        return True

    def _refill_tokens(self) -> None:
        self._refill_ticks += 1
        if self._refill_ticks < max(1, int(self._rate_limit("token_increment_interval", 1))):
            return
        self._refill_ticks = 0
        limit = int(self._rate_limit("token_limit", 20))
        increment = int(self._rate_limit("token_increment", 1))
        for key in list(self.tokens):
            value = self.tokens[key] + increment
            if value >= limit:
                del self.tokens[key]
            else:
                self.tokens[key] = value

    # ------------------------------------------------------------------------------------------------
    # Command

    def on_command(self, sender: CommandSender, command: Command, args: list[str]) -> bool:
        if command.name != "patpat":
            return False
        if not args or args[0] == "info":
            self._info(sender)
            return True
        if args[0] == "reload":
            self.reload_config()
            self.tokens.clear()
            sender.send_message(f"{ColorFormat.GREEN}PatPat: config reloaded")
            return True
        if args[0] == "debug" and len(args) >= 2:
            self.config["debug"] = args[1] == "on"
            self.save_config()
            sender.send_message(f"PatPat: debug log {self._on_off(args[1] == 'on')}")
            return True
        if args[0] == "ratelimit" and len(args) >= 2:
            self.config.setdefault("rate_limit", {})["enabled"] = args[1] == "on"
            self.save_config()
            self.tokens.clear()
            sender.send_message(f"PatPat: rate limit {self._on_off(args[1] == 'on')}")
            return True
        if args[0] == "list":
            return self._list_command(sender, args[1:])
        if args[0] == "test" and isinstance(sender, Player):
            # Pats the sender "by themselves": checks that their mod gets pats from the server.
            if sender.unique_id not in self.modded:
                sender.send_message(f"{ColorFormat.RED}PatPat: your client didn't say hello, is the mod installed?")
                return True
            self._send(sender, protocol.PATTED, f"{sender.runtime_id}|{sender.runtime_id}|{sender.name}")
            sender.send_message("PatPat: test pat sent")
            return True
        return False

    def _list_command(self, sender: CommandSender, args: list[str]) -> bool:
        players = [str(name) for name in self._setting("players", [])]
        if not args:
            mode = self._setting("list_mode", "disabled")
            sender.send_message(f"PatPat: list mode {mode}, players: {', '.join(players) or '-'}")
            return True
        if args[0] == "mode" and len(args) >= 2 and args[1] in LIST_MODES:
            self.config["list_mode"] = args[1]
            self.save_config()
            sender.send_message(f"PatPat: list mode set to {args[1]}")
            return True
        if args[0] in ("add", "remove") and len(args) >= 2:
            name = args[1]
            lowered = [p.lower() for p in players]
            if args[0] == "add" and name.lower() not in lowered:
                players.append(name)
            elif args[0] == "remove" and name.lower() in lowered:
                players.pop(lowered.index(name.lower()))
            self.config["players"] = players
            self.save_config()
            sender.send_message(f"PatPat: players: {', '.join(players) or '-'}")
            return True
        return False

    def _info(self, sender: CommandSender) -> None:
        names = [p.name for p in self.server.online_players if p.unique_id in self.modded]
        sender.send_message(
            f"{ColorFormat.GREEN}PatPat {PLUGIN_VERSION}{ColorFormat.RESET}, protocol {protocol.PROTOCOL_VERSION}\n"
            f" players with the mod: {', '.join(names) or '-'}\n"
            f" rate limit: {self._on_off(bool(self._rate_limit('enabled', False)))}"
            f" ({self._rate_limit('token_limit', 20)} pats,"
            f" +{self._rate_limit('token_increment', 1)} every {self._rate_limit('token_increment_interval', 1)} s)\n"
            f" list mode: {self._setting('list_mode', 'disabled')}\n"
            f" debug log: {self._on_off(bool(self._setting('debug', False)))}"
        )

    @staticmethod
    def _on_off(value: bool) -> str:
        return f"{ColorFormat.GREEN}on{ColorFormat.RESET}" if value else f"{ColorFormat.RED}off{ColorFormat.RESET}"
