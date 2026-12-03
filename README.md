# UDP3305S-E controller

The project contains a Dear ImGui desktop controller, a C++ communication library and a command-line executable for the UNI-T UDP3305S-E. See [PLAN.md](PLAN.md) for the desktop scope.

## Screenshots

Both screenshots show the controller in Demo mode.

![Dark theme with all three outputs expanded](docs/screenshots/dark-independent.png)

![Light theme showing a locked, collapsed Out1 and a selected Out2 current-limit digit](docs/screenshots/light-compact.png)

## Run the desktop controller

Build with CMake 3.20 or newer, C and C++20 compilers, and OpenGL and desktop development headers. The default GLFW build enables X11 and Wayland. On Debian or Ubuntu, the desktop build dependencies include `libgl-dev`, `xorg-dev`, `libwayland-dev`, `libxkbcommon-dev` and `pkg-config`. Use `-DGLFW_BUILD_WAYLAND=OFF` for an X11-only build or `-DGLFW_BUILD_X11=OFF` for a Wayland-only build. Dear ImGui and GLFW sources are vendored for offline builds.

```sh
cmake -S . -B .scratch/gui-build -DCMAKE_BUILD_TYPE=Release
cmake --build .scratch/gui-build --target udp3305s_control
.scratch/gui-build/udp3305s_control
```

Open **Menu → Connection** and select the supply’s `/dev/usbtmcN` entry. The app identifies the supply and reads its current state before enabling controls. **Menu → Theme** offers Dark and Light. **Menu → Connection → Demo** opens the simulated outputs.

Open **Menu → Settings** to set the auto-apply delay and change output tints. Click an output’s swatch to open its picker. Use the alpha bar or the **A** field to adjust opacity. Zero alpha removes the tint. Out1 starts cyan, Out2 yellow, and Out3 magenta.

**Menu → Connection → Auto-connect on startup** controls whether the app reconnects to the last USB supply by serial number. It is checked by default. Disconnect ends the current session and keeps the remembered supply. Demo reopens if it was the last selected mode. Reconnecting reads the supply’s current state before enabling controls.

The app saves preferences in `~/.local/share/udp3305s_control/settings`. An absolute `XDG_DATA_HOME` overrides `~/.local/share`. On first use of the new location, the app imports its previous settings from beside the executable.

Drag any part of the window without a control to move it. Use the minus button to collapse an output and click its vertical bar to reopen it. OVP and OCP stay visible whenever an output is expanded.

Click a digit and scroll to adjust that place. Clicking the field label restores the last selected place for its unit. Voltage fields share one remembered place and current fields share another across outputs and modes. Left and Right choose a digit, and Up and Down adjust it. Typing a numeral replaces the selected digit. Use Ctrl+A to select the whole value and type a replacement. Ctrl+C and Ctrl+V copy and paste whole values.

Use **Apply** or Enter to send edited setpoints and protection settings. The auto-apply checkbox beside Apply uses the delay set in Settings. It defaults to two seconds and applies across outputs that have auto-apply enabled. Pending countdowns restart after closing Settings. The app verifies writes and refreshes the supply’s readings in the background. Output buttons switch the rails separately from Apply. CV and CC show the reported regulation state.

Use **IND**, **PAR** and **SER** to switch modes after turning all outputs off. **Pin** keeps the window above others on X11. Disconnecting or closing the app leaves the supply’s outputs and settings as they are.

### Key sequences

Press the keys in order. On a Russian layout, press the keys at the corresponding Latin-letter positions. The toolbar shows the selected channel and field, and keeps that context after Apply or Enter. Esc goes back one level in menus and shortcut selections. Leaving a numeric field with Esc discards its uncommitted numeric edit.

| Keys | Action |
| --- | --- |
| `CH1`, `CH2`, `CH3` | Select and expand Out1, Out2 or Out3. CH1 and CH2 use independent mode. CH3 works in the current mode. |
| `CHP`, `CHS` | Switch to parallel or series and select the combined output. |
| `V`, `C` | Select all text in the selected output’s voltage or current limit field. Arrow keys or the wheel resume digit editing at the remembered place. |
| `VP`, `CP` | Select overvoltage or overcurrent protection. Follow with E to enable, D to disable, or T, Enter, or Space to toggle its draft checkbox. The older PC order also works in Independent and Series. |
| `CH1 E`, `CH1 D`, `CH1 T` | Enable, disable, or toggle the selected output. |
| `E`, `D`, `T` | Use the selected channel or protection shown in the toolbar. With the selection cleared, these act on all unlocked outputs. T turns those outputs off if any of them are on and turns them on otherwise. |
| `Shift+L` | Lock or unlock the selected output for this session. A combined output’s lock covers Out1 and Out2. |

Type `CH1VPD` and press Enter to disable Out1’s overvoltage protection. Type `CH1C2` and press Enter to set Out1’s current limit to 2 A. With Out1 still selected, `C` can start another current edit.

Slide a channel’s padlock right to lock it or left to unlock it, then release. A locked output keeps its current state. Its controls are disabled, and the toolbar names any locked output that a command skips. This applies to **All off** and all-output shortcuts. Mode changes require the coupled outputs to be unlocked.

Install the controller as a single executable with embedded dependency notices.

```sh
cmake --install .scratch/gui-build --component prototype --prefix "$PWD/.scratch/prototype"
```

The executable uses the host’s desktop and OpenGL runtime. Pass `--licenses` to print the embedded notices.

## Build the CLI offline

Use CMake 3.20 or newer, a C++20 compiler and Linux userspace headers. The CLI uses the kernel USBTMC driver and the platform C++ runtime.

```sh
cmake -S . -B .scratch/build -DUDP3305S_BUILD_GUI=OFF
cmake --build .scratch/build --target udp3305s_cli
```

The CLI can also be installed as one executable under a directory of your choice.

```sh
cmake --install .scratch/build --prefix "$PWD/.scratch/package"
```

Run the scripted protocol tests without a connected instrument.

```sh
cmake --build .scratch/build --target udp3305s_tests
ctest --test-dir .scratch/build --output-on-failure
```

## Use with the supply

Connect the rear USB Device port and run as a user with read and write access to the matching `/dev/usbtmcN` node.

```sh
.scratch/build/udp3305s_cli list
.scratch/build/udp3305s_cli status
.scratch/build/udp3305s_cli set CH1 1.20 0.100
.scratch/build/udp3305s_cli output CH1 on
.scratch/build/udp3305s_cli output CH1 off
```

With multiple candidates, choose one with `--device /dev/usbtmcN` before the command. The controller checks `*IDN?` before any channel operation. Use `all-off` to disable and verify all controllable outputs.

`status` reads each active logical output in sequence. It reports programmed setpoints, measured voltage, current and power, output and CV/CC state, protection settings and available condition flags. The GUI and CLI use the unit’s verified entry limits. In independent mode, CH1 and CH2 each accept up to 33 V and 5.2 A. CH3 accepts up to 6.2 V and 3.2 A. Series accepts up to 66 V and 5.2 A, and Parallel up to 33 V and 10.4 A.

Setpoints apply immediately to an enabled output. Measurements can take a moment to settle after switching an output on. Each write is verified against the device. If a transaction fails, run `status` again after the connection is available to see what the instrument applied. Closing the CLI leaves the supply in instrument control.
