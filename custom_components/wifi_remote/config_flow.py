"""Set up Wifi Remote and edit its device assignments."""
from __future__ import annotations

import asyncio
import re
from typing import Any

import voluptuous as vol

from homeassistant import config_entries
from homeassistant.components import mqtt
from homeassistant.core import callback
from homeassistant.helpers import selector

from .const import CONF_DEVICE_ID, DOMAIN, INFO_FIELDS, MAX_DEVICES

ID_PATTERN = re.compile(r"wifiremote_[0-9a-f]{6}")


class WifiRemoteConfigFlow(config_entries.ConfigFlow, domain=DOMAIN):
    """Choose a remote that has published its configuration."""

    VERSION = 1

    async def async_step_user(self, user_input: dict[str, Any] | None = None):
        errors = {}
        if user_input is not None:
            device_id = user_input[CONF_DEVICE_ID].strip().lower()
            if not ID_PATTERN.fullmatch(device_id):
                errors[CONF_DEVICE_ID] = "invalid_id"
            else:
                await self.async_set_unique_id(device_id)
                self._abort_if_unique_id_configured()
                return self.async_create_entry(
                    title=f"Wifi Remote {device_id[-6:]}", data={CONF_DEVICE_ID: device_id}
                )

        if not hasattr(self, "_found"):
            self._found = set()

            @callback
            def found(message: mqtt.ReceiveMessage) -> None:
                parts = message.topic.split("/")
                if len(parts) == 3 and ID_PATTERN.fullmatch(parts[1]):
                    self._found.add(parts[1])

            unsubscribe = await mqtt.async_subscribe(self.hass, "wifiremote/+/config", found)
            try:
                await asyncio.sleep(2)
            finally:
                unsubscribe()

        if self._found:
            field = selector.SelectSelector(selector.SelectSelectorConfig(
                options=sorted(self._found), mode=selector.SelectSelectorMode.DROPDOWN
            ))
        else:
            field = selector.TextSelector()
        return self.async_show_form(
            step_id="user", data_schema=vol.Schema({vol.Required(CONF_DEVICE_ID): field}),
            errors=errors,
        )

    @staticmethod
    @callback
    def async_get_options_flow(config_entry):
        return WifiRemoteOptionsFlow()


def _short(name: Any) -> str:
    """The remote stores at most 23 bytes; never cut a character in half."""
    return str(name).strip().encode("utf-8")[:23].decode("utf-8", "ignore")


class WifiRemoteOptionsFlow(config_entries.OptionsFlow):
    """Save assignments to the remote, including its four shortcuts and names."""

    async def async_step_names(self, user_input: dict[str, Any] | None = None):
        """Choose how every device is called on the small display."""
        remote = self.hass.data[DOMAIN][self.config_entry.entry_id]
        errors = {}
        if user_input is not None or not self._names:
            for entity_id in self._names:
                # Leeg gelaten: de naam uit Home Assistant.
                state = self.hass.states.get(entity_id)
                own = _short((user_input or {}).get(entity_id) or "")
                self._names[entity_id] = own or _short(state.name if state else entity_id)
            config = {
                "entities": list(self._names), "names": list(self._names.values()),
                "favorites": self._favorites,
            }
            if config == remote.config or await remote.async_apply(config):
                return self.async_create_entry(title="", data=self._info)
            errors["base"] = "device_unavailable"
        schema = vol.Schema({vol.Optional(entity_id): selector.TextSelector() for entity_id in self._names})
        return self.async_show_form(
            step_id="names", data_schema=self.add_suggested_values_to_schema(schema, self._names), errors=errors,
        )

    async def async_step_init(self, user_input: dict[str, Any] | None = None):
        remote = self.hass.data[DOMAIN][self.config_entry.entry_id]
        errors = {}
        if user_input is not None:
            devices = list(dict.fromkeys(user_input.get("devices", [])))
            favorites = [user_input.get(f"f{i}") for i in range(1, 5)]
            for entity_id in favorites:
                if entity_id and entity_id not in devices:
                    devices.append(entity_id)
            if len(devices) > MAX_DEVICES:
                errors["base"] = "too_many"
            elif any(not self.hass.states.get(e) for e in devices):
                errors["base"] = "unknown_entity"
            else:
                names = {}
                # Zelfgekozen namen van lampen die er al op stonden blijven bewaard.
                current = dict(zip(remote.config.get("entities", []), remote.config.get("names", [])))
                for entity_id in devices:
                    if current.get(entity_id):
                        names[entity_id] = current[entity_id]
                        continue
                    state = self.hass.states.get(entity_id)
                    name = state.attributes.get("friendly_name", entity_id)
                    names[entity_id] = _short(name)
                self._names = names
                self._favorites = [devices.index(e) if e in devices else -1 for e in favorites]
                self._info = {key: user_input[key] for key in INFO_FIELDS if user_input.get(key)}
                return await self.async_step_names()

        entities = remote.config.get("entities", [])
        favorites = remote.config.get("favorites", [-1] * 4)
        defaults = {"devices": entities, **self.config_entry.options}
        for i in range(4):
            index = favorites[i] if i < len(favorites) else -1
            if isinstance(index, int) and 0 <= index < len(entities):
                defaults[f"f{i+1}"] = entities[index]
        if user_input is not None:
            defaults.update(user_input)
        single = selector.EntitySelector(selector.EntitySelectorConfig(domain=["light", "switch"]))
        multiple = selector.EntitySelector(selector.EntitySelectorConfig(
            domain=["light", "switch"], multiple=True
        ))
        schema = {vol.Optional("devices"): multiple}
        for i in range(1, 5):
            schema[vol.Optional(f"f{i}")] = single
        for key in INFO_FIELDS:
            domain = "media_player" if key == "media_player" else "sensor"
            schema[vol.Optional(key)] = selector.EntitySelector(
                selector.EntitySelectorConfig(domain=domain)
            )
        return self.async_show_form(
            step_id="init",
            data_schema=self.add_suggested_values_to_schema(vol.Schema(schema), defaults),
            errors=errors,
        )
