"""Tests for the tank-gain correction in energy.py (no Home Assistant needed).

Run: python3 -m unittest discover -s tests -v

Background (owner's heat pump, bus data 2026-12-09..11): in varme mode with the 3-way
valve on the heating side the 165 L tank still heats when the supply is well above the
tank (bottom +2 C per 10 min with the supply 10+ C above it). That heat is hot water, so
it moves from the central-heating counters to the hot-water counters.
"""
import importlib.util
import pathlib
import sys
import unittest

_SPEC = importlib.util.spec_from_file_location(
    "energy", pathlib.Path(__file__).parent.parent
    / "custom_components" / "klimadan_nordic_modbus_bridge" / "energy.py")
energy = importlib.util.module_from_spec(_SPEC)
sys.modules["energy"] = energy      # dataclasses looks its module up here (Python 3.13)
_SPEC.loader.exec_module(energy)

Sample, TankGain = energy.Sample, energy.TankGain
KWH_PER_C = 165 * 4.186 / 3600          # 165 L of water


def run(tank, seconds, *, avg0, avg1, supply=50.0, bottom_offset=-4.0, status="varme",
        valve=False, power=8.0, cop=3.4, t0=0.0, step=10.0):
    """Feed one sample per `step` s; the tank average rises linearly avg0 -> avg1.
    Returns (sum of heat, sum of el) the tank reported."""
    heat = el = 0.0
    n = int(seconds / step)
    for i in range(n + 1):
        avg = avg0 + (avg1 - avg0) * i / n
        h, e = tank.update(Sample(
            t0 + i * step, power, cop, status, valve=valve, supply=supply,
            top=avg + 1, middle=avg, bottom=avg + bottom_offset))
        heat, el = heat + h, el + e
    return heat, el


class TankGainTest(unittest.TestCase):
    def test_a_rising_tank_with_a_hot_supply_moves_heat(self):
        # supply 50, tank bottom ~36..38: well above the 5 C gap; average +2 C in 10 min
        heat, el = run(TankGain(165), 600, avg0=40.0, avg1=42.0)
        self.assertAlmostEqual(heat, 2.0 * KWH_PER_C, delta=0.03)   # edge averages cost ~3 %
        self.assertAlmostEqual(el, heat / 3.4, delta=0.01)

    def test_noise_below_the_deadband_moves_nothing(self):
        heat, el = run(TankGain(165), 600, avg0=40.0, avg1=40.2)
        self.assertEqual((heat, el), (0.0, 0.0))

    def test_a_supply_close_to_the_tank_moves_nothing(self):
        # supply 38 vs bottom ~36..38: less than 5 C above, so not the loop's doing
        heat, el = run(TankGain(165), 600, avg0=40.0, avg1=42.0, supply=38.0)
        self.assertEqual((heat, el), (0.0, 0.0))

    def test_a_falling_tank_moves_nothing(self):
        self.assertEqual(run(TankGain(165), 600, avg0=45.0, avg1=42.0), (0.0, 0.0))

    def test_hot_water_production_is_not_a_correction(self):
        # the valve on the hot-water side, or status brugsvand: already counted as hot water
        self.assertEqual(run(TankGain(165), 600, avg0=40, avg1=44, valve=True), (0.0, 0.0))
        self.assertEqual(run(TankGain(165), 600, avg0=40, avg1=44, status="brugsvand"),
                         (0.0, 0.0))
        self.assertEqual(run(TankGain(165), 600, avg0=40, avg1=44, status="standby"),
                         (0.0, 0.0))

    def test_unknown_valve_falls_back_to_the_status(self):
        heat, _ = run(TankGain(165), 600, avg0=40.0, avg1=42.0, valve=None)
        self.assertGreater(heat, 0.0)

    def test_it_never_moves_more_than_the_heating_counted_in_the_window(self):
        # 0.2 kW of heat for 10 min is 0.033 kWh; the tank "gained" 0.38 kWh (other source)
        heat, el = run(TankGain(165), 600, avg0=40.0, avg1=42.0, power=0.2)
        self.assertAlmostEqual(heat, 0.2 * 600 / 3600, delta=0.002)
        self.assertLessEqual(el, 0.2 * 600 / 3600 / 3.4 + 1e-9)

    def test_a_gap_in_the_readings_restarts_the_window(self):
        tank = TankGain(165)
        h1, _ = run(tank, 300, avg0=40.0, avg1=41.0)
        # 5 minutes without a reading, then the second half of the rise
        h2, _ = run(tank, 300, avg0=41.0, avg1=42.0, t0=600.0)
        self.assertEqual((h1, h2), (0.0, 0.0))   # neither half is a full 10 minute window

    def test_a_missing_temperature_ends_the_window(self):
        tank = TankGain(165)
        run(tank, 300, avg0=40.0, avg1=41.0)
        self.assertEqual(tank.update(Sample(310.0, 8.0, 3.4, "varme", valve=False,
                                            supply=50.0, top=None, middle=None, bottom=None)),
                         (0.0, 0.0))
        self.assertEqual(run(tank, 300, avg0=41.0, avg1=42.0, t0=320.0), (0.0, 0.0))

    def test_every_ten_minutes_counts_once(self):
        # 30 minutes at +2 C per 10 minutes: three windows
        heat, _ = run(TankGain(165), 1800, avg0=40.0, avg1=46.0)
        self.assertAlmostEqual(heat, 6.0 * KWH_PER_C, delta=0.08)

    def test_a_tank_volume_of_zero_switches_it_off(self):
        self.assertEqual(run(TankGain(0), 600, avg0=40.0, avg1=42.0), (0.0, 0.0))

    def test_reset_drops_the_window(self):
        tank = TankGain(165)
        run(tank, 300, avg0=40.0, avg1=41.0)
        tank.reset()
        self.assertEqual(run(tank, 300, avg0=41.0, avg1=42.0, t0=310.0), (0.0, 0.0))


class ShiftTest(unittest.TestCase):
    def test_heating_counters_lose_and_hot_water_counters_gain(self):
        gain = (0.4, 0.12)
        self.assertEqual(energy.shifted_kwh("heat", "varme", gain), -0.4)
        self.assertEqual(energy.shifted_kwh("el", "varme", gain), -0.12)
        self.assertEqual(energy.shifted_kwh("heat", "brugsvand", gain), 0.4)
        self.assertEqual(energy.shifted_kwh("el", "brugsvand", gain), 0.12)

    def test_the_totals_do_not_change(self):
        self.assertEqual(energy.shifted_kwh("heat", None, (0.4, 0.12)), 0.0)
        self.assertEqual(energy.shifted_kwh("el", None, (0.4, 0.12)), 0.0)


if __name__ == "__main__":
    unittest.main()
