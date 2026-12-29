"""Constants for Wifi Remote."""
DOMAIN = "wifi_remote"
CONF_DEVICE_ID = "device_id"
MAX_DEVICES = 16
ALLOWED_DOMAINS = ("light", "switch")
KEYS = ("f1", "f2", "f3", "f4", "ok", "up", "down", "left", "right")
EVENT_TYPES = tuple(f"{key}_{press}" for key in KEYS for press in ("short", "long"))
INFO_FIELDS = (
    "power_sensor", "energy_sensor", "temp_sensor",
    "humidity_sensor", "outside_sensor", "media_player",
)
