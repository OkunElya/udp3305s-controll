# UDP3305S-E controller

The project contains a Dear ImGui desktop prototype and a C++ communication library with a command-line executable for the UNI-T UDP3305S-E. See [PLAN.md](PLAN.md) for the desktop scope.

## Run the desktop prototype

The prototype uses sample output readings. Setpoint edits, protection changes and output buttons update only the prototype.

Build with CMake 3.20 or newer, C and C++20 compilers, and OpenGL and desktop development headers. The default GLFW build enables X11 and Wayland. On Debian or Ubuntu, the desktop build dependencies include `libgl-dev`, `xorg-dev`, `libwayland-dev`, `libxkbcommon-dev` and `pkg-config`. Use `-DGLFW_BUILD_WAYLAND=OFF` for an X11-only build or `-DGLFW_BUILD_X11=OFF` for a Wayland-only build. Dear ImGui and GLFW sources are vendored for offline builds.

```sh
cmake -S . -B .scratch/gui-build -DCMAKE_BUILD_TYPE=Release
cmake --build .scratch/gui-build --target udp3305s_control
.scratch/gui-build/udp3305s_control
```

Drag any part of the window without a control to move it. Use the minus button to collapse an output and click its vertical bar to reopen it. OVP and OCP stay visible whenever an output is expanded.

Click a digit and scroll to adjust that place. Clicking the field label restores the last selected place for its unit. Voltage fields share one remembered place and current fields share another across outputs and modes. Left and Right choose a digit, and Up and Down adjust it. Typing a numeral replaces the selected digit. Use Ctrl+A to select the whole value and type a replacement. Ctrl+C and Ctrl+V copy and paste whole values.

Use Apply or Enter to commit the local draft. Each output has an auto-apply checkbox beside Apply. Its fill tracks two seconds without edits before committing. IND, PAR and SER switch the simulated output layout, and CV and CC switch each output's simulated regulation state. Pin keeps the window above others on X11.

### Key sequences

Press the keys in order. On a Russian layout, press the keys at the corresponding Latin-letter positions. The toolbar shows the selected output and field, and keeps that context after Apply or Enter. Esc cancels an unfinished sequence.

| Keys | Action |
| --- | --- |
| `O1`, `O2`, `O3` | Select and expand Out1, Out2 or Out3. O1 and O2 use independent mode. O3 works in the current mode. |
| `OP`, `OS` | Switch to parallel or series and select the combined output. |
| `V`, `C` | Select all text in the selected output’s voltage or current limit field. Arrow keys or the wheel resume digit editing at the remembered place. |
| `PV`, `PC` | Select overvoltage or overcurrent protection. Follow with E to enable, D to disable, or T, Enter, or Space to toggle its draft checkbox. |
| `O1 E`, `O1 D`, `O1 T` | Enable, disable, or toggle the selected output. |
| `E`, `D`, `T` | Enable all visible outputs, disable all outputs, or turn everything off if any visible output is on and turn the visible outputs on otherwise. |

For example, type `O1V3.2` and press Enter. Then type `C 4.5` and press Enter to set the current limit on Out1.

Install the prototype as a single executable with embedded dependency notices.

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

`status` reads each active logical output in sequence. It reports programmed setpoints, measured voltage/current/power, output and CV/CC state, protection settings and available condition flags. Independent CH1/CH2 setpoint writes allow up to 33 V and 5.2 A each. CH3 uses 6 V and 3 A limits. Coupled modes support readback and output disable while their setting limits are pending verification.

Setpoints apply immediately to an enabled output. Measurements can take a moment to settle after switching an output on. Each write is verified against the device. If a transaction fails, run `status` again after the connection is available to see what the instrument applied. Closing the CLI leaves the supply in instrument control.
