"""Tests for the CT002 discharge cutoff: the batteries stop while household
demand (the grid reading plus what the steered batteries deliver) is above a
configured level, such as while an electric water heater runs, and resume once
it is back below a lower one."""

import logging

import pytest

from astrameter.ct002.balancer import split_balancer_knobs
from astrameter.ct002.ct002 import CT002, DISCHARGE_CUTOFF_MIN_HOLD_SECONDS


class _Clock:
    def __init__(self) -> None:
        self.now = 1_000.0

    def __call__(self) -> float:
        return self.now


def _ct002(clock: _Clock, **kwargs) -> CT002:
    kwargs.setdefault("pace_base_step", 0)
    kwargs.setdefault("active_control", True)
    kwargs.setdefault("fair_distribution", False)
    balancer, other = split_balancer_knobs(kwargs)
    return CT002(balancer=balancer, clock=clock, **other)


def _target(device: CT002, battery_power: int, grid: int) -> float:
    """The grid total handed to the balancer while battery "a" delivers
    *battery_power* and the meter reads *grid*."""
    device._update_consumer_report("a", "A", battery_power)
    return device._discharge_cutoff(float(grid))[0]


def test_the_balancer_stops_the_battery() -> None:
    """End to end: the target battery "a" is handed while it covers 800 W of
    a 3 kW heater on top of a 300 W base load is minus what it delivers."""
    device = _ct002(_Clock(), discharge_cutoff=2000.0)
    device._update_consumer_report("a", "A", 800)
    assert device._compute_smooth_target([2500, 0, 0], "a")[0] == -800


def test_off_by_default() -> None:
    device = _ct002(_Clock())
    assert _target(device, 0, 5000) == 5000


def test_demand_at_or_below_the_cutoff_is_covered_as_usual() -> None:
    device = _ct002(_Clock(), discharge_cutoff=2000.0)
    # 1200 W from the battery plus 800 W from the grid: exactly 2000 W.
    assert _target(device, 1200, 800) == 800


def test_demand_above_the_cutoff_drives_the_battery_to_zero() -> None:
    """A 3 kW heater on top of a 300 W base load, with the battery already
    covering 800 W of it: the target is minus what it delivers, so it stops."""
    device = _ct002(_Clock(), discharge_cutoff=2000.0)
    assert _target(device, 800, 2500) == -800


def test_the_battery_stepping_back_does_not_release_it() -> None:
    """The grid takes over what the battery drops, so demand stays put."""
    device = _ct002(_Clock(), discharge_cutoff=2000.0)
    _target(device, 800, 2500)
    assert _target(device, 0, 3300) == 0


def test_it_holds_through_the_meter_lagging_behind_the_battery() -> None:
    """The battery's fresh 0 W can arrive before the meter shows the grid
    taking over, which reads as demand far under the resume level."""
    clock = _Clock()
    device = _ct002(clock, discharge_cutoff=2000.0)
    _target(device, 800, 2500)
    clock.now += 1
    assert _target(device, 0, 300) == 0


def test_it_resumes_below_the_resume_level_after_the_hold() -> None:
    clock = _Clock()
    device = _ct002(clock, discharge_cutoff=2000.0)
    _target(device, 800, 2500)
    _target(device, 0, 3300)
    clock.now += DISCHARGE_CUTOFF_MIN_HOLD_SECONDS
    # The heater is off: a 300 W base load, well under 2000 W - 20%.
    assert _target(device, 0, 300) == 300


def test_it_says_whether_it_holds() -> None:
    clock = _Clock()
    device = _ct002(clock, discharge_cutoff=2000.0)
    assert not device.discharge_cutoff_active
    _target(device, 0, 2500)
    assert device.discharge_cutoff_active
    clock.now += DISCHARGE_CUTOFF_MIN_HOLD_SECONDS
    _target(device, 0, 300)
    assert not device.discharge_cutoff_active


def test_between_the_resume_level_and_the_cutoff_it_stays_off() -> None:
    clock = _Clock()
    device = _ct002(clock, discharge_cutoff=2000.0)
    _target(device, 0, 2500)
    clock.now += DISCHARGE_CUTOFF_MIN_HOLD_SECONDS
    # Above the default resume level of 1600 W.
    assert _target(device, 0, 1700) == 0
    # Below it.
    assert _target(device, 0, 1500) == 1500


def test_the_hysteresis_sets_the_resume_level() -> None:
    clock = _Clock()
    device = _ct002(clock, discharge_cutoff=2000.0, discharge_cutoff_hysteresis=1000.0)
    assert device.discharge_cutoff_resume == 1000.0
    _target(device, 0, 2500)
    clock.now += DISCHARGE_CUTOFF_MIN_HOLD_SECONDS
    assert _target(device, 0, 1200) == 0
    assert _target(device, 0, 900) == 900


@pytest.mark.parametrize(
    ("cutoff", "hysteresis", "resume"),
    [(2000.0, None, 1600.0), (2000.0, 0.0, 2000.0), (2000.0, 5000.0, 0.0)],
)
def test_the_resume_level(
    cutoff: float, hysteresis: float | None, resume: float
) -> None:
    device = _ct002(
        _Clock(), discharge_cutoff=cutoff, discharge_cutoff_hysteresis=hysteresis
    )
    assert device.discharge_cutoff_resume == resume


def test_it_takes_precedence_over_peak_shaving() -> None:
    """Peak shaving would have the battery cover what is above its threshold;
    the cutoff stops it altogether."""
    device = _ct002(_Clock(), discharge_cutoff=2000.0, peakshaving_threshold=500.0)
    device._update_consumer_report("a", "A", 800)
    assert device._compute_smooth_target([2500, 0, 0], "a")[0] == -800


def test_a_manual_battery_counts_like_solar() -> None:
    """A battery on a manual setpoint is not ours to stop; its output lowers
    demand rather than adding to it, as under peak shaving."""
    device = _ct002(_Clock(), discharge_cutoff=2000.0)
    device._update_consumer_report("m", "B", 1000)
    device.set_consumer_auto_target("m", False)
    device.set_consumer_manual_target("m", 1000)
    # 1500 W from the grid with a 1000 W manual battery: 1500 W of demand.
    assert _target(device, 0, 1500) == 1500


def test_it_logs_when_it_stops_and_resumes_the_batteries(
    caplog: pytest.LogCaptureFixture,
) -> None:
    clock = _Clock()
    device = _ct002(clock, discharge_cutoff=2000.0)
    with caplog.at_level(logging.INFO, logger="astrameter"):
        _target(device, 0, 2500)
        _target(device, 0, 2500)
        clock.now += DISCHARGE_CUTOFF_MIN_HOLD_SECONDS
        _target(device, 0, 300)
    messages = [r.getMessage() for r in caplog.records]
    assert sum("stopping the batteries" in m for m in messages) == 1
    assert sum("resuming the batteries" in m for m in messages) == 1
