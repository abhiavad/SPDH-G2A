# Code style of the WP3 firmware

Version 1.0, 30 December 2026. Taken from the Python code in `SEDDP.zip`, so that WP3 reads like Abhi's own code.

**What was used:** only files that Abhi committed, or that those files import. Work of teammates and of the previous year in the same zip was left out: the Arduino sketches, the horizon detection code, `main_loop.c` and `CoG_MoM_calcs.py`. Nothing was copied from the zip into WP3.

**Uncertain:** `fsw_config.py`, `simulation_config.py`, `geometry_utils.py`, `mass_properties.py`, `Dipole_quantizer.py` and `Reference_vector.py` are in no commit, so their author is not recorded.

## Applied in WP3

| Pattern | Seen in | In WP3 |
| --- | --- | --- |
| Settings in central files with one owner per value, "single source of truth" | `fsw_config.py`, `simulation_config.py` | `icd.h` for fixed values, `wp3_config.h` for open ones |
| One job per file, and the file is named after it | `bdot_controller.py`, `mode_scheduler.py` | `tc_receiver`, `tm_sender`, `telemetry`, `command_executor`, `send_queue` |
| The main file only creates and connects modules | `run()` in `Code.py` | `wp3-arduino.ino`; `uno_node` holds the order of work |
| Modules know only their inputs and outputs | Message inputs and outputs in `bdot_controller.py` | The small interfaces in `interfaces.h` |
| A header that says what the file does, and what it does not do | `actuation_gate.py`, `simulation_config.py` | "Responsibilities", "Not here" and "Source" at the top of each file |
| Banner comments between main sections | `fsw_config.py`, `Code.py` | The same `====` banners; `----` inside long functions |
| Capitals and the unit in names of constants | `FSW_DT_S`, `MAX_DIPOLE_AM2` | `SEGMENT_ACK_MS`, `CAN_BITRATE_BPS` |
| Check for bad input first and return a safe value | `bdot_controller.py`, `horizon_comm.py` | Checks at the top of each function, then the normal path |
| Check the settings themselves | `assert` in `fsw_config.py` | `static_assert`: the build stops, and it costs no memory on the board |
| The reason stands next to the choice | "WHY" comments in `Code.py` | "Why / Who decides / To change" at every P-number |
| Small private helpers for repeated steps | `_normalize` in `triad_estimator.py` | `put16()`, `nack()`, `readRegister()` |

## Not applied, and why

| Pattern | Why not |
| --- | --- |
| Old code kept as comments (`Code.py`) | It would have no source next to it. Older versions are in the version zips, and later in git |
| Lists that grow while the program runs | The Uno has 2,048 bytes of RAM, and the WP3 page asks for fixed-size buffers |
| `__all__` lists | C++ has no such list. `public` and `private` do the same |
