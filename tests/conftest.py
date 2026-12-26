"""Laat Home Assistant de integratie uit deze map gebruiken."""
from pathlib import Path

import custom_components

ROOT = str(Path(__file__).parent.parent / "custom_components")
if ROOT not in list(custom_components.__path__):
    custom_components.__path__ = [ROOT, *custom_components.__path__]
