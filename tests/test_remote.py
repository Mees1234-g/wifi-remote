"""Tests voor de Home Assistant-integratie (pytest-homeassistant-custom-component)."""
import json
from datetime import timedelta

import pytest
from homeassistant.exceptions import HomeAssistantError
from homeassistant.util import dt as dt_util
from pytest_homeassistant_custom_component.common import (
    MockConfigEntry, async_fire_mqtt_message, async_fire_time_changed, async_mock_service,
)

ID = "wifiremote_a1b2c3"
BASE = f"wifiremote/{ID}"
CONFIG = {"entities": ["light.kamer", "switch.tuin"], "names": ["Kamer", "Tuin"], "favorites": [0, -1, -1, -1]}


@pytest.fixture(autouse=True)
def _custom(enable_custom_integrations, monkeypatch):
    monkeypatch.setattr("custom_components.wifi_remote.CONFIRM_SECONDS", 0.05)
    monkeypatch.setattr("custom_components.wifi_remote.UPDATE_SECONDS", 0.05)
    yield


@pytest.fixture
async def remote(hass, mqtt_mock):
    hass.states.async_set("light.kamer", "on", {"brightness": 128, "supported_color_modes": ["brightness"]})
    hass.states.async_set("switch.tuin", "off")
    hass.states.async_set("sensor.stroom", "unavailable")
    hass.states.async_set("media_player.sonos", "playing", {"volume_level": 0.35, "media_title": "Lied"})
    entry = MockConfigEntry(domain="wifi_remote", data={"device_id": ID}, unique_id=ID, options={
        "power_sensor": "sensor.stroom", "media_player": "media_player.sonos"})
    entry.add_to_hass(hass)
    assert await hass.config_entries.async_setup(entry.entry_id)
    await hass.async_block_till_done()
    async_fire_mqtt_message(hass, f"{BASE}/config", json.dumps(CONFIG))
    await hass.async_block_till_done()
    return hass.data["wifi_remote"][entry.entry_id]


def last(mqtt_mock, topic):
    found = [c.args[1] for c in mqtt_mock.async_publish.call_args_list if c.args[0] == f"{BASE}/{topic}"]
    return json.loads(found[-1]) if found else None


async def cmd(hass, **data):
    async_fire_mqtt_message(hass, f"{BASE}/cmd", json.dumps({"id": 7, **data}))
    await hass.async_block_till_done()


async def test_states_on_wake(hass, remote, mqtt_mock):
    kamer, tuin = last(mqtt_mock, "devices")
    assert kamer == {"entity_id": "light.kamer", "state": "on", "dimmable": True, "brightness": 50}
    assert tuin == {"entity_id": "switch.tuin", "state": "off"}
    assert last(mqtt_mock, "info/energy") == {"power": None, "today": None}
    assert last(mqtt_mock, "info/media")["volume"] == 35


async def test_switch_is_confirmed(hass, remote, mqtt_mock):
    calls = async_mock_service(hass, "homeassistant", "turn_off")
    await cmd(hass, action="turn_off", entity_id="light.kamer")
    assert calls[0].data["entity_id"] in ("light.kamer", ["light.kamer"])
    # De lamp zelf meldt niets: dat moet de afstandsbediening eerlijk te horen krijgen.
    assert last(mqtt_mock, "ack") == {"id": 7, "ok": True, "confirmed": False, "state": "on"}


async def test_real_state_is_awaited(hass, remote, mqtt_mock):
    """The new state arrives later than the service call returns."""
    async def slow(call):
        hass.loop.call_later(0.02, hass.states.async_set, "switch.tuin", "on")

    hass.services.async_register("homeassistant", "toggle", slow)
    await cmd(hass, action="toggle", entity_id="switch.tuin")
    for _ in range(10):
        await __import__("asyncio").sleep(0.01)
    await hass.async_block_till_done()
    assert last(mqtt_mock, "ack") == {"id": 7, "ok": True, "confirmed": True, "state": "on"}


async def test_silent_device_is_asked(hass, remote, mqtt_mock):
    """Polled devices report nothing until Home Assistant asks for it."""
    async_mock_service(hass, "homeassistant", "turn_on")

    async def update(call):
        hass.states.async_set("switch.tuin", "on")

    hass.services.async_register("homeassistant", "update_entity", update)
    await cmd(hass, action="turn_on", entity_id="switch.tuin")
    assert last(mqtt_mock, "ack") == {"id": 7, "ok": True, "confirmed": True, "state": "on"}


@pytest.mark.parametrize("entity", ["lock.voordeur", "automation.alarm", "light.anders"])
async def test_other_entities_are_refused(hass, remote, mqtt_mock, entity):
    calls = async_mock_service(hass, "homeassistant", "toggle")
    if not entity.startswith("light"):   # ook als iemand hem via MQTT in de lijst zet
        async_fire_mqtt_message(hass, f"{BASE}/config", json.dumps({**CONFIG, "entities": [entity]}))
    hass.states.async_set(entity, "on")
    await cmd(hass, action="toggle", entity_id=entity)
    assert not calls
    assert last(mqtt_mock, "ack") == {"id": 7, "ok": False, "why": "Niet gekozen in HA"}


async def test_unavailable_and_bad_input(hass, remote, mqtt_mock):
    hass.states.async_set("light.kamer", "unavailable")
    await cmd(hass, action="toggle", entity_id="light.kamer")
    assert last(mqtt_mock, "ack") == {"id": 7, "ok": False, "why": "Niet bereikbaar in HA"}
    for bad in ({"action": "timer_off_at", "time": "25:99"}, {"action": "timer_off_in", "minutes": 9999},
                {"action": "timer_off_in"}, {"action": "onzin"}):
        await cmd(hass, entity_id="switch.tuin", **bad)
        assert last(mqtt_mock, "ack")["ok"] is False
    assert not remote.timers


async def test_dim_and_volume(hass, remote, mqtt_mock):
    light = async_mock_service(hass, "light", "turn_on")
    volume = async_mock_service(hass, "media_player", "volume_set")
    await cmd(hass, action="brightness", entity_id="light.kamer", percent=70)
    await cmd(hass, action="volume_set", entity_id="media_player", percent=40)
    assert light[0].data["brightness_pct"] == 70
    assert volume[0].data["volume_level"] == 0.4


async def test_two_timers_cancel_and_fire(hass, remote, mqtt_mock):
    off = async_mock_service(hass, "homeassistant", "turn_off")
    await cmd(hass, action="timer_off_in", entity_id="light.kamer", minutes=30)
    await cmd(hass, action="timer_off_in", entity_id="switch.tuin", minutes=60)
    assert all("timer" in d for d in last(mqtt_mock, "devices"))
    await cmd(hass, action="timer_cancel", entity_id="switch.tuin")
    assert "timer" not in last(mqtt_mock, "devices")[1]
    async_fire_time_changed(hass, dt_util.utcnow() + timedelta(minutes=61))
    await hass.async_block_till_done()
    assert len(off) == 1
    assert not remote.timers


async def test_timer_survives_reload(hass, remote):
    await cmd(hass, action="timer_off_in", entity_id="light.kamer", minutes=30)
    await hass.config_entries.async_reload(remote.entry.entry_id)
    await hass.async_block_till_done()
    again = hass.data["wifi_remote"][remote.entry.entry_id]
    assert again is not remote
    assert list(again.timers) == ["light.kamer"]


async def test_change_elsewhere_is_shown(hass, remote, mqtt_mock):
    hass.states.async_set("switch.tuin", "on")
    await hass.async_block_till_done()
    async_fire_time_changed(hass, dt_util.utcnow() + timedelta(seconds=1))
    await hass.async_block_till_done()
    assert last(mqtt_mock, "devices")[1]["state"] == "on"


async def test_options_and_names(hass, remote, mqtt_mock):
    hass.states.async_set("light.gang", "off", {"friendly_name": "Ganglamp boven"})
    flow = await hass.config_entries.options.async_init(remote.entry.entry_id)
    step = await hass.config_entries.options.async_configure(
        flow["flow_id"], {"devices": ["light.kamer", "light.gang"], "f1": "light.gang"})
    assert step["step_id"] == "names"
    shown = {str(k): k.description["suggested_value"] for k in step["data_schema"].schema}
    assert shown == {"light.kamer": "Kamer", "light.gang": "Ganglamp boven"}      # eigen naam blijft staan
    task = hass.async_create_task(hass.config_entries.options.async_configure(
        flow["flow_id"], {"light.kamer": "Zithoek één met lange naam é", "light.gang": ""}))
    for _ in range(20):
        await __import__("asyncio").sleep(0)
    sent = last(mqtt_mock, "config/set")
    assert sent == {"entities": ["light.kamer", "light.gang"], "names": ["Zithoek één met lange", "Ganglamp boven"],
                    "favorites": [1, -1, -1, -1]}
    async_fire_mqtt_message(hass, f"{BASE}/config", json.dumps(sent))
    assert (await task)["type"] == "create_entry"


async def test_media_control(hass, remote, mqtt_mock):
    seek = async_mock_service(hass, "media_player", "media_seek")
    stop = async_mock_service(hass, "media_player", "media_stop")
    following = async_mock_service(hass, "media_player", "media_next_track")
    song = {"media_position": 60, "media_duration": 200, "supported_features": 1 | 2 | 32}
    since = dt_util.utcnow() - timedelta(seconds=10)
    hass.states.async_set("media_player.sonos", "playing", {**song, "media_position_updated_at": since})
    await cmd(hass, action="media_seek_by", entity_id="media_player", seconds=30)
    assert 99 <= seek[-1].data["seek_position"] <= 103
    await cmd(hass, action="media_seek_by", entity_id="media_player", seconds=-500)
    assert seek[-1].data["seek_position"] == 0
    await cmd(hass, action="media_seek_by", entity_id="media_player", seconds=500)
    assert seek[-1].data["seek_position"] == 198
    await cmd(hass, action="media_next_track", entity_id="media_player")
    assert len(following) == 1 and last(mqtt_mock, "ack")["ok"]
    # radio: niet pauzeren of verder, wel stoppen
    hass.states.async_set("media_player.sonos", "playing", {"supported_features": 4096 | 16384})
    await cmd(hass, action="media_play_pause", entity_id="media_player")
    assert len(stop) == 1
    for action, why in (("media_next_track", "Kan niet bij deze bron"), ("media_seek_by", "Spoelen kan hier niet")):
        await cmd(hass, action=action, entity_id="media_player", seconds=5)
        assert last(mqtt_mock, "ack") == {"id": 7, "ok": False, "why": why}


async def test_media_refused(hass, remote, mqtt_mock):
    async def refuse(call):
        raise HomeAssistantError("niets in de wachtrij")

    hass.services.async_register("media_player", "media_play_pause", refuse)
    hass.states.async_set("media_player.sonos", "idle", {"supported_features": 16384})
    await cmd(hass, action="media_play_pause", entity_id="media_player")
    assert last(mqtt_mock, "ack")["why"] == "Start eerst muziek"
    hass.states.async_set("media_player.sonos", "unavailable")
    await cmd(hass, action="media_play_pause", entity_id="media_player")
    assert last(mqtt_mock, "ack")["why"] == "Speler niet bereikbaar"
