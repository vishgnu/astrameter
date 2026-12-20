"""Codegen unit tests for the marstek_meter ESPHome external component.

Exercise the sensor platform's validators directly, without the full ESPHome
pipeline. Skipped if ESPHome isn't installed in the venv; the YAML compile
matrix in CI is the integration-level guard.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

pytest.importorskip("esphome", reason="ESPHome not installed; skipping codegen tests")

import esphome.config_validation as cv

REPO_ROOT = Path(__file__).parent.parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "esphome" / "components"))

from marstek_meter import sensor as mm  # noqa: E402


def test_ip_takes_a_single_ipv4_address() -> None:
    assert mm.ct_ip(" 192.168.1.50 ") == "192.168.1.50"


@pytest.mark.parametrize(
    "raw", ["ct.local", "192.168.1", "0.0.0.0", "255.255.255.255", "224.0.0.1"]
)
def test_ip_refuses_anything_but_one_ct(raw: str) -> None:
    with pytest.raises(cv.Invalid):
        mm.ct_ip(raw)


@pytest.mark.parametrize(
    "raw", ["AA:BB:CC:DD:EE:FF", "aa-bb-cc-dd-ee-ff", "AABBCCDDEEFF"]
)
def test_mac_is_stored_the_way_the_ct_names_it(raw: str) -> None:
    assert mm.ct_mac(raw) == "aabbccddeeff"


@pytest.mark.parametrize("raw", ["", "AABBCCDDEE", "GGBBCCDDEEFF"])
def test_mac_refuses_anything_but_twelve_hex_digits(raw: str) -> None:
    with pytest.raises(cv.Invalid):
        mm.ct_mac(raw)


def test_ct_types_match_the_python_reader() -> None:
    """Restated, not imported: see test_tibber_pulse_codegen.py on why the
    esphome venv cannot import the astrameter package."""
    assert mm.CT_TYPES == ("HME-4", "TPM2-0", "HME-3")
