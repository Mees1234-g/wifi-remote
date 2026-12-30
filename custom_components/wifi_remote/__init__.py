"""Wifi Remote integration."""
from __future__ import annotations

import asyncio
import json
import logging
import math
from datetime import timedelta
from ipaddress import AddressValueError, IPv4Address
from typing import Any

from homeassistant.components import mqtt
from homeassistant.config_entries import ConfigEntry
from homeassistant.core import HomeAssistant, callback
from homeassistant.exceptions import HomeAssistantError
from homeassistant.helpers import device_registry as dr
from homeassistant.helpers.device_registry import DeviceInfo
from homeassistant.helpers.dispatcher import async_dispatcher_send
from homeassistant.helpers.event import (
    async_call_later,
    async_track_point_in_utc_time,
    async_track_state_change_event,
)
from homeassistant.helpers.storage import Store
from homeassistant.util import dt as dt_util

from .const import ALLOWED_DOMAINS, CONF_DEVICE_ID, DOMAIN, INFO_FIELDS

_LOGGER = logging.getLogger(__name__)
PLATFORMS = ["sensor", "event"]
MEDIA_ACTIONS = {
    "media_play", "media_pause", "media_play_pause", "media_stop",
    "volume_up", "volume_down", "media_next_track", "media_previous_track",
}
# Wat een speler moet kunnen (bits van supported_features).
CAN_PAUSE, CAN_SEEK, CAN_VOLUME_SET, CAN_STOP, CAN_PLAY = 1, 2, 4, 4096, 16384
NEEDS = {"media_previous_track": 16, "media_next_track": 32, "media_play": CAN_PLAY, "media_pause": CAN_PAUSE,
         "media_stop": CAN_STOP, "volume_set": CAN_VOLUME_SET, "media_seek_by": CAN_SEEK}
# Was Home Assistant uit toen een timer afliep, dan de lamp alsnog uitzetten, maar niet uren later.
TIMER_GRACE = timedelta(hours=1)
# Zo lang wachten we tot een lamp zijn nieuwe stand meldt, en daarna op het zelf opvragen ervan.
# Samen korter dan de 8 seconden die de afstandsbediening op antwoord wacht.
CONFIRM_SECONDS = 2.5
UPDATE_SECONDS = 2.5


class Remote:
    """Keep the latest settings and state received from one remote."""

    def __init__(self, hass: HomeAssistant, entry: ConfigEntry) -> None:
        self.hass = hass
        self.entry = entry
        self.device_id = device_id = entry.data[CONF_DEVICE_ID]
        self.base = f"wifiremote/{device_id}"
        self.config: dict[str, Any] = {}
        self.state: dict[str, Any] = {}
        self.unsubs: list = []
        self.waiter: asyncio.Future | None = None
        self.expected: dict | None = None
        self.lock = asyncio.Lock()
        self.store = Store(hass, 1, f"{DOMAIN}.{device_id}.timer")
        self.timers: dict[str, Any] = {}          # entity_id -> tijdstip (UTC)
        self.timer_cancels: dict[str, Any] = {}
        self.track_cancel = None
        self.publish_cancel = None
        self.device_info = DeviceInfo(
            identifiers={(DOMAIN, device_id)},
            name=f"Wifi Remote {device_id[-6:]}",
            manufacturer="DIY",
            model="XIAO ESP32-S3",
        )

    @property
    def entities(self) -> list[str]:
        """Return assigned lights and switches; anything else is ignored for safety."""
        found = self.config.get("entities")
        if not isinstance(found, list):
            return []
        return [e for e in found if isinstance(e, str) and e.split(".", 1)[0] in ALLOWED_DOMAINS]

    @callback
    def receive(self, message: mqtt.ReceiveMessage) -> None:
        """Handle state, configuration and button messages."""
        topic = message.topic
        if topic == f"{self.base}/action":
            async_dispatcher_send(self.hass, f"{DOMAIN}_{self.device_id}_action", message.payload)
            return
        try:
            data = json.loads(message.payload)
        except (ValueError, TypeError):
            return
        if not isinstance(data, dict):
            return
        if topic == f"{self.base}/config":
            self.config = data
            if self.waiter and not self.waiter.done() and data == self.expected:
                self.waiter.set_result(True)
            self.track()
            # De afstandsbediening stuurt dit bij elke keer wakker worden: meteen antwoorden.
            self.hass.async_create_task(self.async_publish_data())
        elif topic == f"{self.base}/cmd":
            if not message.retain:
                self.hass.async_create_task(self.async_handle_command(data))
        elif topic == f"{self.base}/state":
            self.state = data
            try:
                address = IPv4Address(data.get("ip", ""))
            except (AddressValueError, TypeError):
                pass
            else:
                url = f"http://{address}/"
                self.device_info["configuration_url"] = url
                registry = dr.async_get(self.hass)
                device = registry.async_get_device(identifiers={(DOMAIN, self.device_id)})
                if device and device.configuration_url != url:
                    registry.async_update_device(device.id, configuration_url=url)
            async_dispatcher_send(self.hass, f"{DOMAIN}_{self.device_id}_state")

    @callback
    def track(self) -> None:
        """Follow every entity shown on the display."""
        if self.track_cancel:
            self.track_cancel()
            self.track_cancel = None
        wanted = set(self.entities)
        wanted.update(self.entry.options[key] for key in INFO_FIELDS if self.entry.options.get(key))
        if wanted:
            self.track_cancel = async_track_state_change_event(self.hass, wanted, self._changed)

    @callback
    def _changed(self, _event) -> None:
        """Combine quick changes into one message."""
        if self.publish_cancel is None:
            self.publish_cancel = async_call_later(self.hass, 0.05, self._publish_later)

    @callback
    def _publish_later(self, _now) -> None:
        self.publish_cancel = None
        self.hass.async_create_task(self.async_publish_data())

    async def async_apply(self, config: dict) -> bool:
        """Wait for the remote to confirm its saved settings."""
        async with self.lock:
            self.expected = config
            self.waiter = self.hass.loop.create_future()
            try:
                await mqtt.async_publish(self.hass, f"{self.base}/config/set", json.dumps(config))
                await asyncio.wait_for(self.waiter, timeout=10)
                return True
            except (TimeoutError, RuntimeError, HomeAssistantError):
                return False
            finally:
                self.waiter = None
                self.expected = None

    def device_state(self, entity: str) -> dict[str, Any]:
        """Describe one light or switch for the display."""
        state = self.hass.states.get(entity)
        data: dict[str, Any] = {"entity_id": entity, "state": state.state if state else "unavailable"}
        if state and entity.startswith("light."):
            modes = state.attributes.get("supported_color_modes") or []
            data["dimmable"] = any(str(mode) not in ("onoff", "unknown") for mode in modes)
            if (level := state.attributes.get("brightness")) is not None:
                data["brightness"] = max(1, round(level * 100 / 255))
        if when := self.timers.get(entity):
            data["timer"] = int(when.timestamp())
        return data

    def number(self, key: str) -> float | None:
        """Return a finite sensor value, or None when there is none."""
        state = self.hass.states.get(self.entry.options.get(key) or "")
        try:
            value = float(state.state) if state else math.nan
        except (ValueError, TypeError):
            return None
        return round(value, 2) if math.isfinite(value) else None

    async def async_publish_data(self) -> None:
        """Send device states and optional information to the display."""
        opts = self.entry.options
        messages = {"devices": [self.device_state(entity) for entity in self.entities]}
        if opts.get("power_sensor") or opts.get("energy_sensor"):
            messages["info/energy"] = {
                "power": self.number("power_sensor"), "today": self.number("energy_sensor"),
            }
        if any(opts.get(k) for k in ("temp_sensor", "humidity_sensor", "outside_sensor")):
            messages["info/climate"] = {
                "temp": self.number("temp_sensor"), "humidity": self.number("humidity_sensor"),
                "outside": self.number("outside_sensor"),
            }
        if player := opts.get("media_player"):
            state = self.hass.states.get(player)
            attrs = state.attributes if state else {}
            volume = attrs.get("volume_level")
            messages["info/media"] = {
                "state": state.state if state else "idle",
                "title": str(attrs.get("media_title") or "")[:60],
                "artist": str(attrs.get("media_artist") or "")[:45],
                "volume": round(volume * 100) if isinstance(volume, (int, float)) else None,
            }
        try:
            for topic, data in messages.items():
                await mqtt.async_publish(
                    self.hass, f"{self.base}/{topic}", json.dumps(data, ensure_ascii=False), retain=topic == "devices"
                )
        except HomeAssistantError as err:
            _LOGGER.debug("Could not send data to the remote: %s", err)

    async def async_handle_command(self, command: dict) -> None:
        """Execute a command and tell the remote whether it worked."""
        result: dict[str, Any] = {}
        try:
            ok = await self.async_command(command, result)
        except (HomeAssistantError, KeyError, ValueError, TypeError) as err:
            _LOGGER.warning("Command from the remote failed: %s", err)
            ok = False
        if (number := command.get("id")) is not None:
            # confirmed = de lamp heeft de nieuwe stand echt gemeld; why = tekst voor op het scherm
            ack: dict[str, Any] = {"id": number, "ok": ok, **result}
            entity = command.get("entity_id")
            if ok and entity in self.entities and (state := self.hass.states.get(entity)):
                ack["state"] = state.state
            try:
                await mqtt.async_publish(self.hass, f"{self.base}/ack", json.dumps(ack))
            except HomeAssistantError:
                return
        await self.async_publish_data()

    async def async_wait_for(self, entity: str, target: str) -> bool:
        """Wait until the device itself reports the new state; ask for it when it stays silent."""

        def there() -> bool:
            state = self.hass.states.get(entity)
            return state is not None and state.state == target

        if there():
            return True
        changed = asyncio.Event()

        @callback
        def check(_event) -> None:
            if there():
                changed.set()

        cancel = async_track_state_change_event(self.hass, [entity], check)
        try:
            await asyncio.wait_for(changed.wait(), CONFIRM_SECONDS)
        except TimeoutError:
            pass
        finally:
            cancel()
        if not there() and self.hass.services.has_service("homeassistant", "update_entity"):
            try:
                await asyncio.wait_for(
                    self.hass.services.async_call(
                        "homeassistant", "update_entity", {"entity_id": entity}, blocking=True
                    ), UPDATE_SECONDS,
                )
            except (TimeoutError, HomeAssistantError) as err:
                _LOGGER.debug("Could not refresh %s: %s", entity, err)
        return there()

    async def async_command(self, command: dict, result: dict[str, Any]) -> bool:
        """Execute commands for devices assigned to this remote."""
        entity = command.get("entity_id")
        action = command.get("action")
        call = self.hass.services.async_call

        if entity == "media_player":
            return await self.async_media(command, result)

        if entity not in self.entities:
            result["why"] = "Niet gekozen in HA"
            return False
        if action == "timer_cancel":
            await self.async_clear_timer(entity)
            return True
        state = self.hass.states.get(entity)
        if not state or state.state == "unavailable":
            result["why"] = "Niet bereikbaar in HA"
            return False
        if action in ("toggle", "turn_on", "turn_off"):
            target = {"turn_on": "on", "turn_off": "off"}.get(action) or ("off" if state.state == "on" else "on")
            await call("homeassistant", action, {"entity_id": entity}, blocking=True)
            result["confirmed"] = await self.async_wait_for(entity, target)
            if target == "off" and result["confirmed"]:
                await self.async_clear_timer(entity)
        elif action == "brightness" and entity.startswith("light."):
            percent = max(1, min(100, int(command["percent"])))
            await call("light", "turn_on", {"entity_id": entity, "brightness_pct": percent}, blocking=True)
        elif action == "timer_off_in":
            minutes = int(command["minutes"])
            if not 1 <= minutes <= 480:
                return False
            await self.async_set_timer(entity, dt_util.utcnow() + timedelta(minutes=minutes))
        elif action == "timer_off_at":
            hour, minute = map(int, command["time"].split(":"))
            now = dt_util.now()
            when = now.replace(hour=hour, minute=minute, second=0, microsecond=0)
            if when <= now:
                when += timedelta(days=1)
            await self.async_set_timer(entity, dt_util.as_utc(when))
        else:
            return False
        return True

    async def async_media(self, command: dict, result: dict[str, Any]) -> bool:
        """Control the chosen media player and say why when it does not work."""
        action = command.get("action")
        player = self.entry.options.get("media_player")
        state = self.hass.states.get(player) if player else None
        if not player:
            result["why"] = "Kies speler in HA"
            return False
        if not state or state.state == "unavailable":
            result["why"] = "Speler niet bereikbaar"
            return False
        features = state.attributes.get("supported_features")
        if not isinstance(features, int):
            features = -1                               # onbekend: gewoon proberen
        playing = state.state in ("playing", "buffering")
        data: dict[str, Any] = {"entity_id": player}
        if action == "media_play_pause" and playing and not features & CAN_PAUSE and features & CAN_STOP:
            action = "media_stop"                       # radio kan vaak niet pauzeren, wel stoppen
        if (need := NEEDS.get(action)) and not features & need:
            result["why"] = "Spoelen kan hier niet" if action == "media_seek_by" else "Kan niet bij deze bron"
            return False
        if action == "volume_set":
            data["volume_level"] = max(0, min(100, int(command["percent"]))) / 100
        elif action == "media_seek_by":
            position = state.attributes.get("media_position")
            if not isinstance(position, (int, float)):
                result["why"] = "Spoelen kan hier niet"
                return False
            since = state.attributes.get("media_position_updated_at")
            if isinstance(since, str):
                since = dt_util.parse_datetime(since)
            if playing and since:
                position += max(0, (dt_util.utcnow() - since).total_seconds())
            position = max(0, position + max(-900, min(900, int(command["seconds"]))))
            duration = state.attributes.get("media_duration")
            if isinstance(duration, (int, float)) and duration > 0:
                position = min(position, max(0, duration - 2))
            action, data["seek_position"] = "media_seek", position
        elif action not in MEDIA_ACTIONS:
            return False
        try:
            await self.hass.services.async_call("media_player", action, data, blocking=True)
        except HomeAssistantError as err:
            _LOGGER.warning("Media player %s refused %s: %s", player, action, err)
            result["why"] = "Speler weigert dit" if state.state in ("playing", "buffering", "paused") else "Start eerst muziek"
            return False
        return True

    async def async_load_timers(self) -> None:
        """Restore timers after a restart."""
        stored = await self.store.async_load() or {}
        if "at" in stored:                              # opslag van versie 0.1.x: één timer
            stored = {stored.get("entity"): stored["at"]}
        now = dt_util.utcnow()
        for entity, at in stored.items():
            when = dt_util.parse_datetime(at) if isinstance(at, str) else None
            if entity and when and dt_util.as_utc(when) > now - TIMER_GRACE:
                self._schedule(entity, dt_util.as_utc(when))

    async def async_set_timer(self, entity: str, when) -> None:
        self._schedule(entity, when)
        await self._save_timers()

    async def async_clear_timer(self, entity: str) -> None:
        if cancel := self.timer_cancels.pop(entity, None):
            cancel()
        if self.timers.pop(entity, None):
            await self._save_timers()

    async def _save_timers(self) -> None:
        await self.store.async_save({entity: when.isoformat() for entity, when in self.timers.items()})

    @callback
    def _schedule(self, entity: str, when) -> None:
        if cancel := self.timer_cancels.pop(entity, None):
            cancel()
        self.timers[entity] = when

        @callback
        def fired(_now) -> None:
            self.timer_cancels.pop(entity, None)
            self.hass.async_create_task(self.async_timer_done(entity))

        self.timer_cancels[entity] = async_track_point_in_utc_time(
            self.hass, fired, max(when, dt_util.utcnow())
        )

    async def async_timer_done(self, entity: str) -> None:
        self.timers.pop(entity, None)
        await self._save_timers()
        if entity.split(".", 1)[0] in ALLOWED_DOMAINS:
            await self.hass.services.async_call("homeassistant", "turn_off", {"entity_id": entity}, blocking=True)
        await self.async_publish_data()

    @callback
    def stop(self) -> None:
        """Release all listeners."""
        for cancel in (*self.timer_cancels.values(), *self.unsubs, self.track_cancel, self.publish_cancel):
            if cancel:
                cancel()
        self.timer_cancels.clear()
        self.unsubs.clear()
        self.track_cancel = self.publish_cancel = None


async def async_setup_entry(hass: HomeAssistant, entry: ConfigEntry) -> bool:
    """Set up one remote."""
    remote = Remote(hass, entry)
    hass.data.setdefault(DOMAIN, {})[entry.entry_id] = remote
    await remote.async_load_timers()
    for suffix in ("config", "state", "action", "cmd"):
        unsub = await mqtt.async_subscribe(hass, f"{remote.base}/{suffix}", remote.receive)
        remote.unsubs.append(unsub)
    remote.track()
    await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)
    entry.async_on_unload(entry.add_update_listener(async_options_updated))
    return True


async def async_options_updated(hass: HomeAssistant, entry: ConfigEntry) -> None:
    """Refresh display information after options change."""
    remote = hass.data[DOMAIN][entry.entry_id]
    remote.track()
    await remote.async_publish_data()


async def async_unload_entry(hass: HomeAssistant, entry: ConfigEntry) -> bool:
    """Unload one remote."""
    if not await hass.config_entries.async_unload_platforms(entry, PLATFORMS):
        return False
    hass.data[DOMAIN].pop(entry.entry_id).stop()
    return True
