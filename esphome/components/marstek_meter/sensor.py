"""`sensor: - platform: marstek_meter` — see this package's docstring."""

from __future__ import annotations

import ipaddress
import re

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import (
    CONF_ID,
    CONF_PORT,
    CONF_POWER,
    DEVICE_CLASS_POWER,
    PLATFORM_ESP32,
    PLATFORM_HOST,
    STATE_CLASS_MEASUREMENT,
    UNIT_WATT,
)

DEPENDENCIES = ["network", "ct002"]
AUTO_LOAD = ["socket"]

marstek_meter_ns = cg.esphome_ns.namespace("marstek_meter")
MarstekMeterComponent = marstek_meter_ns.class_(
    "MarstekMeterComponent", cg.PollingComponent
)
CT002Component = cg.esphome_ns.namespace("ct002").class_("CT002Component", cg.Component)

CONF_CT002_ID = "ct002_id"
CONF_IP = "ip"
CONF_MAC = "mac"
CONF_CT_TYPE = "ct_type"
CONF_MAX_AGE = "max_age"
CONF_POWER_L1 = "power_l1"
CONF_POWER_L2 = "power_l2"
CONF_POWER_L3 = "power_l3"

# Mirrors CT_TYPES in src/astrameter/powermeter/marstek_meter.py: the original
# CT002, the newer CT002 (TPM2-100CT) and the CT003.
CT_TYPES = ("HME-4", "TPM2-0", "HME-3")

_SENSOR_SETTERS = {
    CONF_POWER: "set_power_sensor",
    CONF_POWER_L1: "set_power_l1_sensor",
    CONF_POWER_L2: "set_power_l2_sensor",
    CONF_POWER_L3: "set_power_l3_sensor",
}


def ct_ip(value) -> str:
    """The CT's IPv4 address. A name would be resolved anew on every poll,
    and the CT needs a fixed address in the router anyway."""
    value = cv.string_strict(value).strip()
    try:
        addr = ipaddress.IPv4Address(value)
    except ValueError as err:
        raise cv.Invalid(
            f"{value!r} is not an IPv4 address; give the CT a fixed address in "
            "your router and use that"
        ) from err
    if (
        addr.is_unspecified
        or addr.is_multicast
        or addr == ipaddress.IPv4Address("255.255.255.255")
    ):
        raise cv.Invalid(f"{value} is not the address of a single CT")
    return str(addr)


def ct_mac(value) -> str:
    """The CT's MAC as the Marstek app shows it, stored the way the CT names
    it: lowercase hex, no separators."""
    value = cv.string_strict(value)
    normalized = re.sub(r"[\s:-]", "", value).lower()
    if not re.fullmatch(r"[0-9a-f]{12}", normalized):
        raise cv.Invalid(f"{value!r} is not a MAC: use 12 hex digits")
    return normalized


def _power_sensor_schema():
    return sensor.sensor_schema(
        unit_of_measurement=UNIT_WATT,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_POWER,
        state_class=STATE_CLASS_MEASUREMENT,
    )


def _require_a_sensor(config):
    if not any(key in config for key in _SENSOR_SETTERS):
        raise cv.Invalid(
            "marstek_meter needs at least one of power, power_l1, power_l2, power_l3"
        )
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(MarstekMeterComponent),
            cv.GenerateID(CONF_CT002_ID): cv.use_id(CT002Component),
            cv.Required(CONF_IP): ct_ip,
            cv.Optional(CONF_MAC): ct_mac,
            cv.Optional(CONF_CT_TYPE): cv.one_of(*CT_TYPES, upper=True),
            # The CT always listens on 12345; another port is for tests.
            cv.Optional(CONF_PORT, default=12345): cv.port,
            # Mirrors DEFAULT_MAX_AGE_SECONDS: a CT answers about twice a
            # second, so ten silent seconds mean it is gone.
            cv.Optional(
                CONF_MAX_AGE, default="10s"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_POWER): _power_sensor_schema(),
            cv.Optional(CONF_POWER_L1): _power_sensor_schema(),
            cv.Optional(CONF_POWER_L2): _power_sensor_schema(),
            cv.Optional(CONF_POWER_L3): _power_sensor_schema(),
        }
    ).extend(cv.polling_component_schema("1s")),
    cv.only_on([PLATFORM_ESP32, PLATFORM_HOST]),
    _require_a_sensor,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    ct002 = await cg.get_variable(config[CONF_CT002_ID])
    cg.add(var.set_ct002(ct002))
    cg.add(var.set_ip(config[CONF_IP]))
    cg.add(var.set_port(config[CONF_PORT]))
    if CONF_MAC in config:
        cg.add(var.set_ct_mac(config[CONF_MAC]))
    if CONF_CT_TYPE in config:
        cg.add(var.set_ct_type(config[CONF_CT_TYPE]))
    cg.add(var.set_max_age_ms(config[CONF_MAX_AGE].total_milliseconds))

    for key, setter in _SENSOR_SETTERS.items():
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(getattr(var, setter)(sens))
