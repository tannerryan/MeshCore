# Atlavox M1 power checks

1. Connect USB power and retry startup. Use a data cable if you also need the
   console.
2. On a repeater, room server or sensor, run `power` for battery voltage and
   available power indicators. Check `get bootloader.ver` if the installed
   bootloader is detectable.
3. Run `get pwrmgt.support`. Standard targets leave the optional
   `NRF52_POWER_MANAGEMENT` flag off.

With the flag enabled, a battery reading below 3.3 V at boot shuts the M1 down
before radio startup. USB power bypasses this check. The low-power comparator
can wake the board as the battery recovers. This threshold applies at boot only.

| Command | Reading |
| --- | --- |
| `get pwrmgt.source` | Battery or external power |
| `get pwrmgt.bootreason` | Reset and shutdown reasons |
| `get pwrmgt.bootmv` | Boot voltage in millivolts |

See [M1 recovery](installation.md#m1-recovery) if USB startup fails.
