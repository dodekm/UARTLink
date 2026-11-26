# Migrating an application to UARTLink {#uartlink_migration}

Record the stream ID, direction, payload layout, units, and timestamp origin
for each transaction before changing either endpoint. The legacy stream length
is in bytes. The MATLAB and Simulink APIs express it as a count of `single`
elements. A stream carrying `[y, y_ref, u]` has a 12-byte firmware payload and
an element count of 3 on the host.

Compare the old firmware's frame options with the format in the
@ref cpp_contract_reference. UARTLink implements the legacy variant with a
four-byte request or response header and a data phase containing the binary32
timestamp and XOR checksum. Both endpoints must agree on the variant for a
staged migration.

## Arduino

1. Include `<UartLink.h>` and wrap the existing `Serial` port in
   `uartlink::ArduinoStream`. Retain the original baud rate and pin setup.
2. Move the read and write callbacks into a `uartlink::RequestHandler`.
   Check the stream ID and exact payload length before copying data or
   issuing an actuator command. Keep the application's units, field order,
   and safety checks. Copy the bytes with `memcpy` to accommodate buffers
   without float alignment.
3. Pass the original timebase through `uartlink::TimestampSource`.
   `uartlink::ArduinoClock` is suitable for existing timestamps derived
   from milliseconds since boot. Use a custom source for sample-tick time.
4. Construct one `uartlink::Server` with the transport, handler, and optional
   clock. Call `serveOne()` in `loop()` or from the application task that
   owns the UART. A controller task can publish telemetry through a queue
   so the communication task leaves control timing and sample ownership intact.

The protocol UART carries binary frames. Keep debug prints and competing serial
readers off the same UART during binary transactions. A caller must account
for both transport waits and any additional blocking work performed by its
handler. See @ref cpp_contract_reference for timeout and recovery behavior.

## MATLAB and Simulink

Use one live `uartlink.Connection` per COM port. The opening call takes the
numeric port suffix and the baud rate. Pass the same connection to all code
that needs the session.

| Legacy operation | UARTLink equivalent |
|---|---|
| Open and retain the MEX value | `link = uartlink.Connection(port, baud)` |
| Read a float vector and device time | `[values, timestamp] = link.read(streamId, elementCount)` |
| Send a float vector | `link.write(streamId, single(values))` |
| End the session | `link.close()` |

For an S-Function block, select `uart_link_read_sfun` or
`uart_link_write_sfun` and enter `link.Token, streamId, elementCount, Ts`.
`Ts` is the transaction period in seconds. Keep the connection open while
the model runs. The read block returns the vector on its first output and
the device timestamp on its second output. The write block takes a
fixed-width `single` signal. Use a Data Type Conversion block when the
controller produces `double` data.

The @ref matlab_reference gives the build commands, valid argument ranges,
and the timing contract for models that use inherited sample times.

## Verify the migration

Review both ends of each stream for matching direction, length, units, and
field order. Run the native and MATLAB gateway tests for the library release.
For Simulink, check the compiled port widths, data types, and sample times.
Use an offline gateway or an isolated serial peer to exercise errors and
timeouts before relying on the interface to command hardware. Bench
verification should identify the firmware build, device, baud rate, measured
cadence, and expected state after communication loss.
