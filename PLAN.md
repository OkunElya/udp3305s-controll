# UNI-T UDP3305S-E desktop controller

The proposed first release is a standalone C++ Dear ImGui application for one USB-connected UDP3305S-E. It will cover day-to-day control of CH1–CH3, including the supply’s internal series and parallel modes. The application will show what the instrument reports, including any outputs that were already active when the user connected.

## What the hardware and API support

The PC connects to the rear USB Device port. On the connected Linux host, the instrument’s USB product string is `UNI-T DC Power Supply`, with VID:PID `0483:5740`. Its interface descriptor identifies USBTMC and Linux binds it to `usbtmc`. A live SCPI session as a regular user identified the UDP3305S-E and firmware 2.00 and confirmed the query framing. [UNI-T programming manual, p. 5][scpi-usb]

| Output | Proposed first-release limits | Control |
| --- | --- | --- |
| CH1, CH2 | 0–33 V, 0–5.2 A each | Independent setpoints, output switching, measurements and protection |
| CH3 | 0–6 V, 0–3 A | Independent setpoints, output switching, measurements and protection in all supply modes |
| Series | Pending verification | CH1 and CH2 form one logical output |
| Parallel | Pending verification | CH1 and CH2 form one logical output |
| CH4 | Fixed 5 V USB output, rated 2 A | Reference label only. The published SCPI output and measurement commands address CH1–CH3, series and parallel |

Use the model’s 10 mV voltage and 1 mA current resolution for nominal setpoints. The owner specified 33 V and 5.2 A as the independent CH1 and CH2 entry limits for this unit. Readbacks outside the entry limits remain visible at their reported values. Verify series and parallel limits, steps and terminal labels against the unit before enabling combined-output setpoint writes. [UNI-T UDP3305S-E specifications][model] [UNI-T user manual, pp. 5–7 and 16–19][user-manual] [UNI-T programming manual, pp. 16–19][scpi-output]

## First-release workflows

| Workflow | Planned behavior | Documented SCPI |
| --- | --- | --- |
| Connect and identify | List USBTMC candidates, let the user connect to one, and identify it by manufacturer, model, serial and firmware. Enable control for the verified UDP3305S-E. Show connection state, timeouts and permission errors. | `*IDN?`, `:SOUR:MODE?` |
| View channels | Show output state, programmed voltage and current limit, measured voltage, current and power, and CV or CC while active. Refresh measurements in the background. Mark missing or stale data and reconcile front-panel changes. | `:SOUR<n>:VOLT?`, `:SOUR<n>:CURR?`, `:OUTP:STAT? <channel>`, `:MEAS:ALL? <channel>`, `:OUTP:CVCC? <channel>` |
| Apply settings | Keep voltage and current edits as drafts until Apply. Validate limits and resolution, show whether the channel is energized, then send the requested values and read both back. Display partial success if the device accepts only part of the change. | `:APPL <channel>,<voltage>,<current>` and setpoint queries |
| Switch outputs | Provide separate per-channel output toggles and an **All outputs off** action for the controllable rails. Read each active logical output back after switching. Keep output enable separate from Apply. | `:OUTP:STAT <channel>,ON\|OFF`, `:OUTP:STAT ALL,OFF`, `:OUTP:STAT? <channel>` |
| Configure protection | Read and set OVP and OCP thresholds and enable flags. Show reported trips and overtemperature when firmware exposes the documented condition bits. Show the normal current limit as its own setting. | `:OUTP:OVP:VAL`, `:OUTP:OCP:VAL`, `:OUTP:OVP:STAT`, `:OUTP:OCP:STAT` and their queries, `:STAT:QUES:COND?`, `:STAT:QUES:INST:ISUM<n>:COND?` |
| Switch output mode | Display independent, series or parallel mode. Require confirmed off state on the affected outputs before a user-requested switch. Wait at least 500 ms after the mode write, then reread mode and output states before offering controls. Show the active combined output and its terminal labels alongside CH3. | `:SOUR:MODE NORM\|SER\|PARA` and its query |
| Diagnose a problem | Show last successful read, transaction errors and a bounded activity log. Offer an explicit instrument error-queue read because fetching the next error consumes it. | `:SYST:ERR:COUN?`, `:SYST:ERR?` |

Channel operands are `CH1`, `CH2`, `CH3`, `SER` and `PARA` as applicable. Numbered commands use 1, 2, 3, 5 and 6 respectively. Prefer explicit channel addressing so polling never relies on the selected front-panel channel. Use the channel selection command only for features whose API requires it. [UNI-T programming manual, pp. 10–19 and 42–45][scpi-core]

- Connect and reconnect begin with queries. Closing or disconnecting leaves the instrument’s outputs and settings under instrument control. On communication loss, mark output states unknown, discard pending writes and require a fresh read before accepting new changes.
- Keep USB I/O on one worker with bounded timeouts and one in-flight request. Prioritize user actions over background polls and verify changes by readback. After an ambiguous write failure, reread state when communication returns before offering a retry.
- The all-off action applies over a live USB session. Report any output whose off state cannot be confirmed. Any running instrument-side automation can affect subsequent output state.

## Available features for later releases

| Feature | What could be exposed | Verification before inclusion |
| --- | --- | --- |
| Hardware list output | A voltage/current/dwell step editor, device-side execution, repeats, progress and stop behavior. The API documents up to 2,048 steps and built-in waveform templates under `:LIST`. | Verify timing limits, status responses, definite-length block reads and output state after Stop or completion. |
| Hardware delayer | A timed on/off step editor with repeats, end state and a voltage, current or power stop condition under `:DELAY`. | Verify end states and mutual exclusion with list mode on a channel. |
| Hardware monitor and digital I/O | Threshold rules and reactions under `:MONI`, plus digital input and output trigger configuration under `:TRIG`. | Verify firmware support and the way armed rules interact with manual control and sequencing. |
| Instrument presets and memory | Five parameter presets under `:PRES<n>`. Ten internal slots per state, list or delay type under `:MEM`. File operations on the instrument’s USB storage under `:MMEM`. | Determine which state a recall restores, including mode and output enable, and require explicit recall. |
| Bench telemetry | PC-side voltage, current and power trends and optional CSV capture from `:MEAS:ALL?`. The hardware has its own waveform and recorder functions. | Measure sustainable polling rate. Treat host samples as a time series with gaps on disconnect. The reviewed command reference gives no recorder readout or waveform export API. |

Sources for the feature map are the command families in the programming manual, the user manual’s advanced functions and UNI-T’s series documentation. [UNI-T programming manual, pp. 19–42][scpi-advanced] [UNI-T user manual, pp. 19–31][user-advanced] [UNI-T UDP3000S series page][series]

## Build and verification

- Target Linux first, using the kernel USBTMC driver and a dedicated transport module. Defer Windows. Use a single root CMake project, C++20, and Dear ImGui with GLFW and OpenGL for the desktop target `udp3305s_control`. Pin and vendor Dear ImGui and redistributable GUI dependencies for an offline build. Deliver a single runnable Linux executable using the host’s USB and graphics support. The supplied `UNI-T SDK/` stays a local reference. [Linux USBTMC interface][linux-tmc] [GLFW build requirements][glfw]
- Keep the UI, instrument command/state logic and USB transport separate. Use a simulated transport to exercise the UI, parsing and error paths without bench access. Keep build artifacts, captures and experiments under the ignored `.scratch/` directory.
- Start the implementation phase with a read-only bench check of `*IDN?`, operating mode, output states, setpoints, measurements and protection. Verify normal-user access, framing and timeout recovery. Follow with supervised low-voltage tests of setpoint readback, output switching, OVP/OCP reporting, front-panel changes, all-off and unplug/reconnect. Validate the coupled modes against the unit separately.
- Commit the build and simulator, real transport, channel-control UI, and verified mode/protection work in reviewable increments. Each increment should build and keep any available control usable.

## Communication milestone

Deliver the Linux USBTMC transport and typed instrument API with a small CMake-built CLI that reports the supply’s state. Verify setpoints and output switching on the connected supply. Leave system settings alone. The GUI, desktop packaging and optional features follow this milestone.

## Desktop layout prototype

Use the channel-card concept's side-by-side layout with thin dividers. Keep protection controls open on each expanded channel. A collapsed channel becomes a narrow vertical bar with its name and output state, and the window resizes to fit. The prototype uses local sample data and UI-only interactions.

[model]: https://uni-trendus.com/products/udp3305s-e
[series]: https://instruments.uni-trend.com.cn/cate/98.html
[scpi-usb]: https://storage.googleapis.com/uni-tdocuments/Library/UDP3000S%20Series%20DC%20Power%20Supplies%20-%20Programming%20Manual.pdf#page=5
[scpi-core]: https://storage.googleapis.com/uni-tdocuments/Library/UDP3000S%20Series%20DC%20Power%20Supplies%20-%20Programming%20Manual.pdf#page=10
[scpi-output]: https://storage.googleapis.com/uni-tdocuments/Library/UDP3000S%20Series%20DC%20Power%20Supplies%20-%20Programming%20Manual.pdf#page=16
[scpi-advanced]: https://storage.googleapis.com/uni-tdocuments/Library/UDP3000S%20Series%20DC%20Power%20Supplies%20-%20Programming%20Manual.pdf#page=19
[user-manual]: https://storage.googleapis.com/uni-tdocuments/Library/UDP3000S%20Series%20DC%20Power%20Supplies%20-%20User%20Manual.pdf#page=5
[user-advanced]: https://storage.googleapis.com/uni-tdocuments/Library/UDP3000S%20Series%20DC%20Power%20Supplies%20-%20User%20Manual.pdf#page=19
[linux-tmc]: https://github.com/torvalds/linux/blob/master/include/uapi/linux/usb/tmc.h
[glfw]: https://www.glfw.org/docs/latest/compile.html
