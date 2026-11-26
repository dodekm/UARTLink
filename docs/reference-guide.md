# C++ contract reference {#cpp_contract_reference}

This page collects the guarantees that span more than one class. The declaration
pages remain authoritative for individual parameters and return values.

## Architecture and ownership

UARTLink separates the wire state machine from operating-system and application
code:

```text
Application
   |                                  TimestampSource
   | RequestHandler (server only)            |
   v                                         v
Client or Server  --------------------- timestamp value
   |
   | ByteStream calls
   v
ArduinoStream / Win32SerialPort / custom transport
```

`Client` and `Server` are non-owning. A referenced `ByteStream`,
`RequestHandler`, and optional `TimestampSource` must remain alive and unmoved
for the endpoint's complete lifetime. `Win32SerialPort` is different: it owns
only its native Windows handle and closes it through RAII.

The portable protocol engine does not allocate, use exceptions, invoke global
state, or expose its staging storage. A `Client` or `Server` stores one
`kPayloadPrefixSize + kMaxPayloadSize` byte buffer.

## Wire representation

All multibyte protocol fields have explicit encoding. Raw C++ structs are never
transmitted.

### Header

| Offset | Bytes | Definition |
|---:|---:|---|
| 0 | 1 | `kFrameMarker` (`0x24`, ASCII `$`) |
| 1 | 1 | `(operation << 4) \| stream_id` |
| 2 | 1 | application payload length |
| 3 | 1 | `byte[1] ^ byte[2]` |

Stream IDs therefore range from 0 through 15. Operation values are 1 for read,
2 for write, and 3 for response. The length field ranges from 0 through 255.

### Data phase

| Offset | Bytes | Definition |
|---:|---:|---|
| 0 | 4 | IEEE-754 binary32 timestamp, little-endian |
| 4 | 1 | XOR of application payload bytes only |
| 5 | N | opaque application payload |

The checksum is zero for an empty payload. XOR is retained solely for backward
compatibility; it is not cryptographic integrity or authentication.

## Transaction state machines

### Client write

```text
Client                              Server
  | -- WRITE header ----------------> |
  | -- timestamp + XOR + payload ---> |
  | <--------------- RESPONSE header- |
```

Success requires the response operation, stream ID, size, and header checksum to
match the request.

### Client read

```text
Client                              Server
  | -- READ header -----------------> |
  | <--- timestamp + XOR + payload -- |
  | -- RESPONSE header -------------> |
```

The client stages the received data and verifies its XOR before changing caller
storage. The server waits for the matching response before completing the call.

## Transport progress contract

A `ByteStream` may return fewer bytes than requested with `IoStatus::ok`.
Endpoints repeat the call for the remaining bytes. The following mapping is
applied consistently:

| Transport result | Endpoint result/behavior |
|---|---|
| positive count, `IoStatus::ok` | continue until the current field is complete |
| zero count, `IoStatus::ok`, nonempty request | `Status::io_timeout` |
| `IoStatus::timeout` | `Status::io_timeout` |
| `IoStatus::closed` | `Status::io_closed` |
| `IoStatus::error` | `Status::io_error` |
| count greater than requested | `Status::io_error` |

The configured timeout is an inactivity limit for each transport call, not a
transaction-wide deadline. A peer that continually makes small progress can
therefore extend total transaction duration.

Header reception scans past up to 1024 non-marker bytes to recover after
line noise. A 1025th non-marker byte triggers `Status::malformed_frame`. A marker
followed by a bad header returns the corresponding validation error; the next
operation resumes marker scanning.

## Status applicability

| Status | Typical producers | Meaning and recovery |
|---|---|---|
| `ok` | all APIs | requested operation completed |
| `invalid_argument` | codec, client, Win32 open | fix the caller-supplied value; no transaction begins |
| `busy` | client, server | same endpoint was re-entered; serialize access |
| `io_timeout` | endpoints | peer/driver made insufficient progress; retry only when application policy permits |
| `io_closed` | endpoints | reopen or replace the transport |
| `io_error` | endpoints, Win32 adapter | inspect platform diagnostics and reset the session if needed |
| `malformed_frame` | codec, header reader | reject input; subsequent server calls resume scanning |
| `checksum_mismatch` | codec, endpoints | reject data; no acknowledgement is sent for a corrupt payload |
| `unexpected_response` | client, server | peer response does not belong to the active transaction; reset/resynchronize |
| `unsupported_operation` | codec, server | peer used an undefined operation or sent a response as a request |
| `handler_error` | server | local application rejected a valid request; legacy wire format cannot report this to the peer |

## Threading and reentrancy

An endpoint's `busy` flag prevents same-instance reentrancy but is not atomic and
is not a mutex. Use an external lock if multiple host threads can access the same
endpoint or transport. Never let two protocol engines independently consume the
same byte stream.

Handlers execute synchronously inside `Server::serveOne()`. They must not retain
buffer views, re-enter the server, or throw across the `noexcept` boundary.

## Payload type policy

The protocol treats payloads as opaque bytes. `Client::writeValue()` and
`Client::readValue()` require a trivially copyable type, but intentionally retain
its native object representation for compatibility. They do not normalize:

- integer byte order;
- floating-point representation;
- structure padding;
- compiler-specific layout;
- semantic versioning of application data.

Use an application codec for heterogeneous peers. The protocol timestamp is the
only payload-adjacent value whose IEEE-754 representation and little-endian order
are specified by UARTLink itself.

## Failure and recovery policy

The legacy protocol has no error response. When a server handler fails, the
server returns `Status::handler_error` locally and the client eventually observes
a timeout. When payload validation fails, no acknowledgement is sent. Higher
layers should close/purge and reopen the serial session after ambiguous partial
transactions rather than retrying blindly and potentially duplicating a write.
