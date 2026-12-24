"""Wifi Remote integration."""
from __future__ import annotations

import asyncio
import json
import math
from ipaddress import IPv4Address, AddressValueError
from datetime import timedelta
from typing import Any

from homeassistant.components import mqtt
from homeassistant.config_entries import ConfigEntry
from homeassistant.core import HomeAssistant, callback
from homeassistant.exceptions import HomeAssistantError
from homeassistant.helpers import device_registry as dr
from homeassistant.helpers.dispatcher import async_dispatcher_send
from homeassistant.helpers.device_registry import DeviceInfo
from homeassistant.helpers.event import async_track_point_in_utc_time, async_track_time_interval
from homeassistant.helpers.storage import Store
from homeassistant.util import dt as dt_util

from .const import CONF_DEVICE_ID, DOMAIN

PLATFORMS = ["sensor", "event"]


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
        self.timer_cancel = None
        self.timer: dict | None = None
        self.interval_cancel = None
        self.device_info = DeviceInfo(
            identifiers={(DOMAIN, device_id)},
            name=f"Wifi Remote {device_id[-6:]}",
            manufacturer="DIY",
            model="XIAO ESP32-S3",
        )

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
            if self.timer and self.timer_cancel is None:
                if when := dt_util.parse_datetime(self.timer.get("at", "")):
                    self.schedule_timer(dt_util.as_utc(when))
            if self.waiter and not self.waiter.done() and data == self.expected:
                self.waiter.set_result(True)
            self.hass.async_create_task(self.async_publish_data())
        elif topic == f"{self.base}/cmd":
            self.hass.async_create_task(self.async_command(data))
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

    async def async_publish_data(self, _now=None):
        """Send device states and optional information to the display."""
        entities = self.config.get("entities", [])
        if not isinstance(entities, list):
            return
        states = []
        for entity in entities:
            if isinstance(entity, str):
                state = self.hass.states.get(entity)
                states.append({"entity_id": entity, "state": state.state if state else "unavailable"})
        await mqtt.async_publish(self.hass, f"{self.base}/devices", json.dumps(states), retain=True)
        opts = self.entry.options

        def number(key):
            state = self.hass.states.get(opts.get(key, ""))
            try:
                value = float(state.state) if state else 0
                return value if math.isfinite(value) else 0
            except (ValueError, TypeError):
                return 0

        if opts.get("power_sensor") or opts.get("energy_sensor"):
            await mqtt.async_publish(self.hass, f"{self.base}/info/energy", json.dumps({
                "power": number("power_sensor"), "today": number("energy_sensor")
            }))
        if any(opts.get(k) for k in ("temp_sensor", "humidity_sensor", "outside_sensor")):
            await mqtt.async_publish(self.hass, f"{self.base}/info/climate", json.dumps({
                "temp": number("temp_sensor"), "humidity": number("humidity_sensor"),
                "outside": number("outside_sensor")
            }))
        if player := opts.get("media_player"):
            state = self.hass.states.get(player)
            await mqtt.async_publish(self.hass, f"{self.base}/info/media", json.dumps({
                "state": state.state if state else "idle",
                "title": state.attributes.get("media_title", "") if state else "",
                "artist": state.attributes.get("media_artist", "") if state else "",
            }))

    async def async_command(self, command):
        """Execute commands for devices assigned to this remote."""
        entity = command.get("entity_id")
        action = command.get("action")
        media_player = self.entry.options.get("media_player")
        if media_player and entity in (media_player, "media_player") and action in (
            "media_play", "media_pause", "media_play_pause", "media_stop", "volume_up", "volume_down",
            "media_next_track", "media_previous_track",
        ):
            await self.hass.services.async_call(
                "media_player", action, {"entity_id": media_player}, blocking=True
            )
            await self.async_publish_data()
            return
        if entity not in self.config.get("entities", []):
            return
        if action in ("toggle", "turn_on", "turn_off"):
            await self.hass.services.async_call("homeassistant", action, {"entity_id": entity}, blocking=True)
        elif action == "brightness" and entity.startswith("light."):
            try:
                percent = max(1, min(100, int(command.get("percent", 80))))
            except (ValueError, TypeError):
                return
            await self.hass.services.async_call(
                "light", "turn_on", {"entity_id": entity, "brightness_pct": percent}, blocking=True
            )
        elif action in ("timer_off_in", "timer_off_at"):
            try:
                if action == "timer_off_in":
                    minutes = int(command["minutes"])
                    if not 1 <= minutes <= 480:
                        return
                    when = dt_util.utcnow() + timedelta(minutes=minutes)
                else:
                    hour, minute = map(int, command["time"].split(":"))
                    now = dt_util.now()
                    when = now.replace(hour=hour, minute=minute, second=0, microsecond=0)
                    if when <= now:
                        when += timedelta(days=1)
                    when = dt_util.as_utc(when)
            except (KeyError, ValueError, TypeError):
                return
            self.timer = {"entity": entity, "at": when.isoformat()}
            await self.store.async_save(self.timer)
            self.schedule_timer(when)
        await self.async_publish_data()

    def schedule_timer(self, when):
        if self.timer_cancel:
            self.timer_cancel()
        self.timer_cancel = async_track_point_in_utc_time(
            self.hass, self._timer_fired, max(when, dt_util.utcnow())
        )

    @callback
    def _timer_fired(self, _now):
        self.timer_cancel = None
        self.hass.async_create_task(self.async_finish_timer())

    async def async_finish_timer(self):
        timer, self.timer = self.timer, None
        await self.store.async_save(None)
        if timer and timer.get("entity") in self.config.get("entities", []):
            await self.hass.services.async_call(
                "homeassistant", "turn_off", {"entity_id": timer["entity"]}, blocking=True
            )
            await self.async_publish_data()


async def async_setup_entry(hass: HomeAssistant, entry: ConfigEntry) -> bool:
    """Set up one remote."""
    remote = Remote(hass, entry)
    hass.data.setdefault(DOMAIN, {})[entry.entry_id] = remote
    remote.timer = await remote.store.async_load()
    for suffix in ("config", "state", "action", "cmd"):
        unsub = await mqtt.async_subscribe(hass, f"{remote.base}/{suffix}", remote.receive)
        remote.unsubs.append(unsub)
    await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)
    remote.interval_cancel = async_track_time_interval(
        hass, remote.async_publish_data, timedelta(seconds=30)
    )
    entry.async_on_unload(entry.add_update_listener(async_options_updated))
    return True


async def async_options_updated(hass: HomeAssistant, entry: ConfigEntry):
    """Refresh display information after options change."""
    await hass.data[DOMAIN][entry.entry_id].async_publish_data()


async def async_unload_entry(hass: HomeAssistant, entry: ConfigEntry) -> bool:
    """Unload one remote."""
    if not await hass.config_entries.async_unload_platforms(entry, PLATFORMS):
        return False
    remote = hass.data[DOMAIN].pop(entry.entry_id)
    if remote.timer_cancel:
        remote.timer_cancel()
    if remote.interval_cancel:
        remote.interval_cancel()
    for unsub in remote.unsubs:
        unsub()
    return True
