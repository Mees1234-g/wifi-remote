"""Button events for Wifi Remote."""
from homeassistant.components.event import EventEntity
from homeassistant.core import callback
from homeassistant.helpers.dispatcher import async_dispatcher_connect

from .const import DOMAIN, EVENT_TYPES


async def async_setup_entry(hass, entry, async_add_entities):
    remote = hass.data[DOMAIN][entry.entry_id]
    async_add_entities([RemoteButtons(remote)])


class RemoteButtons(EventEntity):
    _attr_has_entity_name = True
    _attr_name = "Buttons"
    _attr_event_types = list(EVENT_TYPES)

    def __init__(self, remote):
        self.remote = remote
        self._attr_unique_id = f"{remote.device_id}_buttons"
        self._attr_device_info = remote.device_info

    async def async_added_to_hass(self):
        await super().async_added_to_hass()
        self.async_on_remove(async_dispatcher_connect(
            self.hass, f"{DOMAIN}_{self.remote.device_id}_action", self._pressed
        ))

    @callback
    def _pressed(self, action):
        if action in EVENT_TYPES:
            self._trigger_event(action)
            self.async_write_ha_state()
