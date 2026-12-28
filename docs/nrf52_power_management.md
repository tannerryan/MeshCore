# Atlavox M1 power checks

1. Connect USB power and retry startup. Use a data cable if you also need the
   console.
2. On a repeater, room server or sensor, run `power` for battery voltage
   and available power indicators. Use `get bootloader.ver` to check the
   bootloader version where available.
3. Run `get pwrmgt.support`. Standard builds report `unsupported`. For idle
   sleep, see [power saving](cli_commands.md#diagnostics-and-recovery).

The optional `NRF52_POWER_MANAGEMENT` build flag enables a battery check at
boot. On battery power, a reading above 1 V and below 3.3 V shuts the M1
down before radio startup. USB power bypasses the check. The low-power
comparator can wake the board as the battery recovers. Use the following
diagnostics on builds with this flag.

| Command | Reading |
| --- | --- |
| `get pwrmgt.source` | Battery or external power |
| `get pwrmgt.bootreason` | Reset and shutdown reasons |
| `get pwrmgt.bootmv` | Boot voltage in millivolts |

See [M1 recovery](installation.md#m1-recovery) if USB startup fails.
