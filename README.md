# UDP3305S-E controller

The Linux communication milestone provides a C++ library and a command-line executable for the UNI-T UDP3305S-E. See [PLAN.md](PLAN.md) for the Dear ImGui desktop scope.

## Build offline

Use CMake 3.20 or newer, a C++20 compiler and Linux userspace headers. The CLI uses the kernel USBTMC driver and the platform C++ runtime.

```sh
cmake -S . -B .scratch/build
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
