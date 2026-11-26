# MATLAB and Simulink reference {#matlab_reference}

The MATLAB integration is a Windows-host adapter over the same C++ `Client`. It
uses one locked MEX gateway and an internal registry; MATLAB never receives a
native address.

## Building

Add the `matlab` directory to the MATLAB path and run:

```matlab
build_uart_link
```

`build_uart_link(RunTests=false)` compiles without running the native tests.
`build_uart_link(OutputDirectory="path")` publishes to an existing directory.
The default output directory is the folder containing `build_uart_link.m`.
The build requires MATLAB's configured C++ compiler and supports MSVC and
MinGW on Windows. It produces the following four artifacts.

- `uart_link_mex` — session registry and protocol gateway;
- `uart_link_read_sfun` — Simulink read block;
- `uart_link_write_sfun` — Simulink write block;
- `uart_link_tests_mex` — native compatibility test entry point.

The builder compiles and tests a staged set before publishing it. Close users
of the destination MEX files before rebuilding. One build publishes at a time
to a given directory. A publication failure restores the previous artifacts.
If a file lock prevents recovery, MATLAB reports the path to the retained
backups with `uartlink:RollbackFailed`.

With the `matlab` directory on the path, run the gateway argument and session
tests against the built MEX. The tests do not open a COM port.

```matlab
matlabDirectory = fileparts(which("build_uart_link"));
results = runtests(fullfile(matlabDirectory, "tests", "test_uart_link_gateway.m"));
assertSuccess(results)
```

Run the full `tests` directory in a fresh MATLAB process for the staged
builder, in-memory session peer, S-function failures, mask publication, and
Simulink scheduling. The cadence tests measure calls from the generated
library in a continuous-state model. They verify transaction counts, stream
IDs, and payload shapes using the compiled S-functions and a mock gateway.

## `uartlink.Connection`

`uartlink.Connection` is a MATLAB handle class. Deleting it closes its native
connection. Assigning the object to another MATLAB variable shares ownership of
the same handle object; it does not clone the serial session.

### Constructor

```matlab
link = uartlink.Connection(portNumber, baudRate)
link = uartlink.Connection(portNumber, baudRate, ...
    ReadTimeoutMs=readMs, WriteTimeoutMs=writeMs)
```

| Argument | Contract |
|---|---|
| `portNumber` | positive integer from 1 through 65535; numeric COM suffix |
| `baudRate` | positive integer representable by the native gateway |
| `ReadTimeoutMs` | nonnegative integer, default 1000 |
| `WriteTimeoutMs` | nonnegative integer, default 1000 |

Construction either returns a fully open object or throws. Native partial
construction is released by RAII.

### `Token`

Read-only scalar `uint64` registry key. It is not a pointer and must not be
modified, persisted across MATLAB processes, or treated as authorization. It is
exposed only so Simulink block parameters can identify a live registry entry.
Closed, stale, and nonexistent tokens are rejected before native object access.
Each loaded gateway seeds its token sequence from Windows CNG and issues unique
nonzero tokens during its lifetime. Open a new connection and use its token
after a MATLAB restart or gateway reload.

### `write(streamId, values)`

`streamId` must be an integer from 0 through 15. `values` must be a full, real
numeric MATLAB array with at most 63 elements. The class converts it to `single`.
The MEX gateway transmits its linear column-major storage as opaque bytes. Dimensions are
not encoded. The call is synchronous and returns no value.

### `[values, timestamp] = read(streamId, elementCount)`

`streamId` must be in `0..15`; `elementCount` must be in `0..63`. The result is an
`elementCount`-by-1 `single` vector. `timestamp` is a scalar `double` converted
from the received binary32 timestamp. The call is synchronous.

### `isOpen()`

Returns true only when `Token` currently identifies an entry in the loaded MEX
registry. It does not probe remote hardware or guarantee that the next transfer
will succeed.

### `close()` and `delete()`

`close()` synchronously removes the registry entry, closes the COM handle, and
sets `Token` to zero. Explicit double-close is rejected by the gateway. The
MATLAB destructor performs best-effort cleanup and suppresses cleanup exceptions
so it cannot mask an active MATLAB exception.

## Native gateway contract

The command MEX is an implementation boundary, but its validated signatures are:

```matlab
token = uart_link_mex('open', port, baud)
token = uart_link_mex('open', port, baud, readTimeoutMs, writeTimeoutMs)
uart_link_mex('close', token)
tf = uart_link_mex('isvalid', token)
uart_link_mex('write', token, streamId, singlePayload)
[singleColumn, timestamp] = uart_link_mex('read', token, streamId, elementCount)
```

Each successful open calls `mexLock`; each close calls `mexUnlock`. `mexAtExit`
cleans the registry during MATLAB shutdown. Registry objects are held by
`std::unique_ptr`, and each connection serializes client calls with a mutex.

Stable error identifiers include:

| Identifier | Meaning |
|---|---|
| `uartlink:Arity` | wrong input/output count |
| `uartlink:InvalidCommand` | unknown or malformed command |
| `uartlink:InvalidArgument` | numeric scalar or range validation failed |
| `uartlink:InvalidSession` | token type is wrong, zero, stale, closed, or unknown |
| `uartlink:InvalidPayload` | payload lacks dense real `single` storage |
| `uartlink:PayloadTooLarge` | more than 63 single values were requested |
| `uartlink:TransferFailed` | native UARTLink status was not `ok` |
| `uartlink:AllocationFailure` | host allocation failed |
| `uartlink:InternalError` | unexpected native exception reached the gateway |

## Simulink S-functions

Both S-functions accept the following non-tunable parameters.

1. scalar `uint64` session token, normally `link.Token`;
2. integer stream ID in `0..15`;
3. integer element count in `1..63`;
4. optional positive finite sample period in seconds, or `-1` to inherit.

Specify the fourth parameter to match the device or controller period, e.g.,
`link.Token, 1, 1, Ts`. The blocks perform the transaction at discrete sample
hits with zero phase offset. This also permits a continuous controller elsewhere
in the model. With `-1` or three parameters, the blocks inherit the sample time
and hold their values during minor integration steps. The inherited rate
depends on how the block is connected. Set a positive period when the device
requires a fixed interval.

Run `create_uartlink_simulink_library` to generate the library. Its two masks
expose the token expression, stream ID, number of elements, and sample period.
The masks default to inherited timing. The library must be closed before it is
regenerated.

`uart_link_read_sfun` has no input ports. Its first output is a fixed-width
`single` vector and its second output is a scalar `double` timestamp.

`uart_link_write_sfun` has one contiguous, fixed-width `single` input and no
outputs. Its configured element count must match the connected signal width.
Fixed-width Simulink ports require at least one element. Empty payloads are
available through `uartlink.Connection` and the native protocol API.

The owning `uartlink.Connection` must remain alive and open for the complete
simulation. The blocks call the MEX registry through MATLAB and are for normal
host simulation only; they do not provide TLC or standalone code generation.
Transfer exceptions stop the simulation with an S-function error status.
