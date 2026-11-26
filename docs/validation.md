# UARTLink 2.1.0 validation {#release_validation}

UARTLink 2.1.0 was validated with golden wire frames, native tests, MATLAB
and Simulink simulation, and a physical UART connection.

| Area | Coverage |
|---|---|
| Protocol | All 12,288 valid operation, stream ID, and payload-length combinations were checked. Regression tests exercise fragmented transfers, timeouts, invalid frames, and payloads from zero to 255 bytes. |
| Native toolchains | Four CTest targets passed with MSVC, MSVC AddressSanitizer, and MinGW-w64. |
| MATLAB and Simulink | The standalone suite covers session lifetime and isolation, publication rollback, fixed and inherited Simulink cadence, 63-element signals, and validation and gateway errors. |
| Documentation | Doxygen 1.18.0 produced HTML and XML with zero warnings. |

## NUCLEO-H723ZG bench results

The board was tested at 250,000 baud on its ST-LINK virtual COM port, using
Arduino STM32 core 3.0.0, the Windows adapter, and MATLAB R2025b. The board ran
the reference `UARTLinkServer` sketch first and the byte-echo fixture second.
STM32CubeProgrammer verified both downloads.

| Test | Observed result |
|---|---|
| MATLAB scalar demo | 1,000 write/read pairs passed, with a 1.696 ms median and 1.912 ms 95th percentile per pair. Setpoint readback, timestamps, exclusive connection ownership, application rejection, and recovery passed. |
| Simulink hardware loop | The two generated masks completed five reads and five accepted writes at 50 ms sample intervals in a model with continuous dynamics. A separate echo model verified both 63-element ports. The blocks now validate `1..63` because Simulink rejected zero-width fixed ports. |
| Win32 timeouts and error recovery | A zero-timeout idle read took 0.014 ms and a 50 ms idle read took 57.703 ms. A write configured with zero timeout succeeded. The board rejected a corrupt header and a corrupt payload without changing the setpoint or accepted-write count. The next valid read succeeded on the same session. |
| Raw byte echo | All 256 payload lengths from 0 through 255 bytes passed with exact comparisons. A separate serial client verified fixed legacy request, acknowledgement, checksum, and payload bytes independently of the C++ encoder. |
| MATLAB vector echo | Widths 0 through 63 passed with exact floating-point bit comparisons. The 500 repeated maximum-size pairs had a 21.625 ms median and a 22.167 ms 95th percentile. |

These are host-observed round-trip measurements for this board, USB path, and
driver. A pair comprises one complete write transaction and one complete read
transaction. The `tests/hardware` directory contains the test sources.

### Reproducing the Nucleo checks

Use a NUCLEO-H723ZG development board with the ST-LINK USB cable connected.
The default board wiring routes USART3 through the ST-LINK virtual COM port.
Each sketch upload replaces the board application. Use the selected test
board's COM number and release that port between the native and MATLAB tests.
[ST Nucleo-144 user manual](https://www.st.com/resource/en/user_manual/um2407-stm32h7-nucleo144-boards-mb1364-stmicroelectronics.pdf)

Build the Win32 bench executable explicitly. The CTest suite does not run it.

```powershell
cmake -S . -B build/bench
cmake --build build/bench --config Release --target nucleo_win32_bench
arduino-cli compile --fqbn STMicroelectronics:stm32:Nucleo_144:pnum=NUCLEO_H723ZG,upload_method=swdMethod --library . --build-path build/bench/demo examples/UARTLinkServer
arduino-cli compile --fqbn STMicroelectronics:stm32:Nucleo_144:pnum=NUCLEO_H723ZG,upload_method=swdMethod --library . --build-path build/bench/echo tests/hardware/UARTLinkBenchEcho
```

Flash `UARTLinkServer` first, then `UARTLinkBenchEcho`. For each image, run
the native executable with its corresponding mode and numeric COM suffix.
The example uses COM21 and the Visual Studio generator's output path.

```powershell
& build/bench/Release/nucleo_win32_bench.exe demo 21
& build/bench/Release/nucleo_win32_bench.exe echo 21
```

In a fresh MATLAB session, add the release's `matlab` directory and the
hardware test directory to the path. Run the corresponding test after each
upload with the port released by any other client.

```matlab
addpath('matlab', fullfile('tests', 'hardware'))
run_nucleo_bench(21, "demo")
run_nucleo_bench(21, "echo")
```

## Verification scope

The native tests exercise the protocol and scripted transport failures without
hardware. The Windows serial tests use an API fixture to check driver settings
and calls. MATLAB tests exercise the gateway with an in-memory peer. Simulink
tests use a mock gateway for scheduling and error cases. The Nucleo bench also
exercises the production driver and a real serial connection. Its measurements
apply to the tested board, driver, and USB path.