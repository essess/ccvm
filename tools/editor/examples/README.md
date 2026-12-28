# ccvm editor examples

Automotive-themed example graphs, one per RMB-menu node kind (49 total; typeless nodes over i32/u32 and signed fixed point — Q16.16 by default, with FX8/FX24 presets shown in `mul`/`scale`).
Each file is named after the node kind it focuses on, and the editor's Load picker opens this
directory by default when started from `tools/editor`.

Every example has a matching `.csv` scenario (`# graph: <name>.json`) with rows that drive
the graph over time. `dt_us`, `tau_us` and time parameters are in microseconds; slew rates
are per millisecond; parameters are raw 32-bit values (Q16.16 for FX params, integer
microseconds for time params, raw ints for counts). Signal values are signed fixed point
(Q16.16 default; FX8/FX24 presets in `mul`/`scale`) unless noted.

| Graph | Scenario | Focus node | Automotive use |
|---|---|---|---|
| `input.json` | `input.csv` | `input` | Accelerator pedal position (Input) feeds a scaled torque request. |
| `output.json` | `output.csv` | `output` | Clamped throttle command published on an Output channel. |
| `const.json` | `const.csv` | `const` | MAF sensor voltage is scaled by a Const calibration factor to g/s. |
| `add.json` | `add.csv` | `add` | Combines driver torque demand with boost/hybrid assist torque. |
| `sub.json` | `sub.csv` | `sub` | Turbo boost error = target manifold pressure minus measured pressure. |
| `mul.json` | `mul.csv` | `mul` | Engine power proportional to torque times RPM (Q24.8 FX8 inputs -> FX8 result). |
| `div.json` | `div.csv` | `div` | Gear ratio computed as engine RPM divided by wheel RPM. |
| `neg.json` | `neg.csv` | `neg` | Electric power steering applies the opposite of the sensed torque. |
| `abs.json` | `abs.csv` | `abs` | Magnitude of the left/right pedal sensor mismatch for plausibility checking. |
| `mod.json` | `mod.csv` | `mod` | Wraps a continuous crank angle into the 0..719 degree four-stroke cycle. |
| `min.json` | `min.csv` | `min` | Rev/protection limiter: requested fuel is capped by a ceiling constant. |
| `max.json` | `max.csv` | `max` | Cold-start idle target takes the larger of base idle and cold boost. |
| `clamp.json` | `clamp.csv` | `clamp` | Clamps a noisy throttle pedal reading into the valid 0..100% range. |
| `scale.json` | `scale.csv` | `scale` | Scales a Q8.24 (FX24) MAF voltage by an FX16 factor -> FX24 result. |
| `in_range.json` | `in_range.csv` | `in_range` | Checks whether coolant temperature is inside the normal operating band. |
| `mux.json` | `mux.csv` | `mux` | Selects 1st or 2nd gear ratio based on the gear selector input (0/1). |
| `cmp_eq.json` | `cmp_eq.csv` | `cmp_eq` | Detects exactly third gear from a raw gear selector value. |
| `cmp_ne.json` | `cmp_ne.csv` | `cmp_ne` | Flags a cam sensor fault whenever the fault code is non-zero. |
| `cmp_lt.json` | `cmp_lt.csv` | `cmp_lt` | Raises a warning when oil pressure drops below 150 kPa. |
| `cmp_le.json` | `cmp_le.csv` | `cmp_le` | True while vehicle speed is at or below the speed limit. |
| `cmp_gt.json` | `cmp_gt.csv` | `cmp_gt` | Turns on the shift light once engine RPM exceeds the shift point. |
| `cmp_ge.json` | `cmp_ge.csv` | `cmp_ge` | Flags overheating when coolant reaches 100 C or more. |
| `and.json` | `and.csv` | `and` | Brake pressed AND speed below 5 kph arms the launch-hold request. |
| `or.json` | `or.csv` | `or` | Door open OR hood open triggers the vehicle open alert. |
| `xor.json` | `xor.csv` | `xor` | Two redundant cruise buttons: exactly one pressed requests a toggle. |
| `not.json` | `not.csv` | `not` | Launch control is enabled only when the clutch is NOT pressed. |
| `shl.json` | `shl.csv` | `shl` | i32-typed Const/Input infer SHL; builds a bit mask (1 << bit_index). |
| `shr.json` | `shr.csv` | `shr` | u32-typed Input/Const infer logical SHR_U32; extracts the high nibble. |
| `bit_and.json` | `bit_and.csv` | `bit_and` | u32-typed bitwise AND masks the low nibble of a CAN status word. |
| `bit_or.json` | `bit_or.csv` | `bit_or` | u32-typed bitwise OR merges CAN status flags. |
| `bit_xor.json` | `bit_xor.csv` | `bit_xor` | u32-typed bitwise XOR computes a simple CAN payload checksum. |
| `bit_not.json` | `bit_not.csv` | `bit_not` | u32-typed bitwise NOT; 0 becomes 0xFFFFFFFF (4294967295). |
| `table1d.json` | `table1d.csv` | `table1d` | 1D fixed-point lookup: maps throttle position to ignition advance degrees. |
| `hyst.json` | `hyst.csv` | `hyst` | Radiator fan switches on at 98 C and off at 92 C (hysteresis); init seeds state. |
| `edge_rise.json` | `edge_rise.csv` | `edge_rise` | Detects the ignition switch rising edge; init sets the previous state. |
| `edge_fall.json` | `edge_fall.csv` | `edge_fall` | Detects the brake pedal falling edge to release hill-hold. |
| `delay_on.json` | `delay_on.csv` | `delay_on` | Oil pressure must stay valid for 500 ms before oil_ready asserts. |
| `delay_off.json` | `delay_off.csv` | `delay_off` | Keeps the cooling fan relay on for 3 s after the request drops. |
| `sr_latch.json` | `sr_latch.csv` | `sr_latch` | Engine-running latch: set by start condition, cleared by stall/shutdown. |
| `toggle.json` | `toggle.csv` | `toggle` | Cruise button edge toggles the cruise-active state. |
| `changed.json` | `changed.csv` | `changed` | Fires a 50 ms knock event when knock amplitude changes by >= 1.5. |
| `flash.json` | `flash.csv` | `flash` | Flashes the hazard lamp 200 ms on / 200 ms off while warning is active. |
| `pulse.json` | `pulse.csv` | `pulse` | Horn button rising edge plays a 3-pulse horn pattern. |
| `lpf.json` | `lpf.csv` | `lpf` | First-order one-pole low-pass filter (`LPF_1P`, tau_us=100000, using eval dt_us) smooths MAP readings. |
| `slew.json` | `slew.csv` | `slew` | Rate-limits throttle changes: 0.5%/ms opening, 1%/ms closing. |
| `min_hold.json` | `min_hold.csv` | `min_hold` | Tracks the lowest boost pressure seen; init seeds the hold value. |
| `max_hold.json` | `max_hold.csv` | `max_hold` | Tracks peak brake-booster vacuum since the hold was reset. |
| `counter.json` | `counter.csv` | `counter` | Counts ABS wheel pulses (i32 state) and emits an i32 output slot. |
| `timer_us.json` | `timer_us.csv` | `timer_us` | Accumulates engine runtime in microseconds while engine_run is true. |
