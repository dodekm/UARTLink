# UARTLink

[![Native tests](https://github.com/dodekm/UARTLink/actions/workflows/ci.yml/badge.svg)](https://github.com/dodekm/UARTLink/actions/workflows/ci.yml)

UARTLink exchanges timestamped data between an Arduino board and a host over
UART. It provides a C++ client and server, an Arduino `Stream` adapter, and
MATLAB and Simulink interfaces for Windows. The protocol engine uses fixed-size
buffers and handles partial transport reads and writes.

Version 2.1.0 preserves the legacy four-byte header, binary32 timestamp, XOR
checksums, and acknowledgement sequence. This lets applications migrate one
endpoint at a time when both endpoints use that frame variant. Stream IDs,
units, field order, and payload types remain application contracts. [Wire
protocol and migration guide](docs/migration-guide.md)

## Run the Arduino and MATLAB demo

1. Download `UARTLink-2.1.0.zip` from the release and import it through
   **Sketch → Include Library → Add .ZIP Library** in the Arduino IDE.
   [Version 2.1.0 release](https://github.com/dodekm/UARTLink/releases/tag/v2.1.0)
2. Open and upload the `UARTLinkServer` example. It uses the board's default
   `Serial` port at 250,000 baud and exposes a simulated measurement and
   setpoint on stream 1.
3. Extract the archive and set the MATLAB current folder to its `UARTLink`
   directory. The host build requires MATLAB and Simulink on Windows.
   Configure a supported Windows C++ compiler
   with `mex -setup C++` if needed, then build the host modules.

```matlab
addpath(fullfile(pwd, "matlab"))
build_uart_link
```

Set `portNumber` in the demo to the numeric suffix of the board's COM port.
Run the demo script to send a setpoint and collect timestamped measurements.
[Arduino sketch](https://github.com/dodekm/UARTLink/blob/main/examples/UARTLinkServer/UARTLinkServer.ino) ·
[MATLAB demo](https://github.com/dodekm/UARTLink/blob/main/examples/MATLAB/UARTLinkDemo.m)

For an existing application, use one `uartlink.Connection` per port.

```matlab
link = uartlink.Connection(5, 250000);  % Replace 5 with your COM-port number.
cleanup = onCleanup(@() delete(link));

link.write(1, single(2.5));
[measurement, deviceTime] = link.read(1, 1);

link.close();
clear cleanup
```

The example uses a scalar. A logical stream can also carry a vector when both
ends agree on the element count and field order. MATLAB sends up to 63
`single` values per transaction. The C++ protocol accepts up to 255 payload
bytes, including an empty payload.

## Simulink

Build the MEX modules and open `UARTLinkSimulink`. Add a **UARTLink Read** or
**UARTLink Write** block. In its mask, enter the live connection's
`link.Token`, a stream ID from 0 to 15, and an element count from 1 to 63.
Use a positive sample period in seconds for a fixed communication rate.
Set the period to `-1` to inherit the model's sample time.

The read block outputs a `single` vector and a device timestamp. The write
block takes a fixed-width `single` signal. Keep the MATLAB connection open
through the simulation. The blocks support normal simulation on Windows.
[MATLAB and Simulink reference](docs/matlab-reference.md)

## Native C++

Include `<UartLink.h>` and use `uartlink::Client` or `uartlink::Server` with
a `uartlink::ByteStream`. The repository provides adapters for Arduino
`Stream` and Windows serial ports. On Arduino, implement
`uartlink::RequestHandler` and let one task call `Server::serveOne()` on the
protocol UART. Keep diagnostic text on a separate channel.
[C++ API and protocol reference](docs/reference-guide.md)

Build the core and run the native regression tests with CMake 3.16 or later
and a C++17 compiler.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Verification and documentation

The native suite covers golden frames, buffer limits, and transport failures.
The release was also exercised with MATLAB and Simulink R2025b and a
NUCLEO-H723ZG at 250,000 baud. The bench included a separate legacy wire
exchange and bit-for-bit tests over all payload lengths from 0 to 255 bytes.
[Verification results and reproduction steps](docs/validation.md)

Build the searchable C++ API reference and open `build/doxygen/html/index.html`.

```sh
cmake -E make_directory build
doxygen Doxyfile
```

[Legacy implementation audit](docs/legacy-audit.md)

## Issues and licensing

When reporting a problem, include the UARTLink version, board and core,
host OS, baud rate, and the stream ID and payload size. For MATLAB or
Simulink, also include the release and exact error message.
[Report an issue](https://github.com/dodekm/UARTLink/issues/new)

The source is public on GitHub. No open-source license has been granted.
