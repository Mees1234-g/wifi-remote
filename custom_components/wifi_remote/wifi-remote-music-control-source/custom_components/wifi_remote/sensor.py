"""Battery sensor for Wifi Remote."""
from homeassistant.components.sensor import SensorDeviceClass, SensorEntity, SensorStateClass
from homeassistant.const import PERCENTAGE
from homeassistant.core import callback
from homeassistant.helpers.dispatcher import async_dispatcher_connect

from .const import DOMAIN


async def async_setup_entry(hass, entry, async_add_entities):
    remote = hass.data[DOMAIN][entry.entry_id]
    async_add_entities([RemoteBattery(remote)])


class RemoteBattery(SensorEntity):
    _attr_has_entity_name = True
    _attr_name = "Battery"
    _attr_device_class = SensorDeviceClass.BATTERY
    _attr_state_class = SensorStateClass.MEASUREMENT
    _attr_native_unit_of_measurement = PERCENTAGE

    def __init__(self, remote):
        self.remote = remote
        self._attr_unique_id = f"{remote.device_id}_battery"
        self._attr_device_info = remote.device_info

    @property
    def native_value(self):
        return self.remote.state.get("battery")

    async def async_added_to_hass(self):
        await super().async_added_to_hass()
        self.async_on_remove(async_dispatcher_connect(
            self.hass, f"{DOMAIN}_{self.remote.device_id}_state", self._updated
        ))

    @callback
    def _updated(self):
        self.async_write_ha_state()
