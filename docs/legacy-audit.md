# Legacy implementation audit

This audit covers the superseded C core, Windows callbacks, MATLAB MEX files,
Simulink S-functions, and Arduino example. The legacy sources were removed from
the active tree after their behavior was captured by compatibility tests.

## Critical and high-risk findings

| Finding | Impact | Resolution |
|---|---|---|
| A native allocation address was returned as `uint64` and accepted by unrelated MEX binaries without provenance checks. | Forged/stale handles, arbitrary dereference, use-after-free, double free, and module-lifetime hazards. | A single locked MEX owns an internal `unique_ptr` registry. MATLAB receives only validated opaque tokens. `mexAtExit`, RAII, stale-token checks, and idempotent MATLAB destruction control lifetime. |
| MATLAB payload type and length were not validated before casting `mxGetData` to `float*`; byte counts narrowed implicitly to `uint8_t`. | Type confusion, out-of-bounds reads, silent size wrap (for example, 64 floats becoming zero bytes), excessive allocations, and corrupt transactions. | Only real `single` payloads are accepted natively. Counts are range checked before multiplication/narrowing and capped at 63 floats. The MATLAB class performs an explicit conversion. |
| C bitfields, `packed`, native float memory, and conditional macros defined the wire ABI. | Header nibbles, structure size, alignment, and byte order could change by compiler or build flags. | Every byte is encoded/decoded explicitly. Float timestamps use specified IEEE-754 little-endian encoding with compile-time representation checks. Golden-byte tests lock the format. |
| Serial callbacks ignored timeout parameters and assumed one `ReadFile`/`WriteFile` call completed an entire frame. | Premature failures, truncated frames, hangs, and desynchronization under normal serial fragmentation. | The protocol loops over short successful transfers. The Win32 adapter configures read/write timeouts and distinguishes timeout, closed, and I/O failure. |
| COM paths used a five-byte buffer and `COMn` syntax. | Truncation and inability to open ports `COM10` and above. | The RAII transport validates the numeric port and uses bounded wide formatting with `\\.\COMn`. |
| Setup failures did not consistently close the Windows handle or free persistent MATLAB memory. The creating MEX was not locked. | Resource leaks and executable code unloading while objects remained live. | `Win32SerialPort`, `Connection`, registry ownership, `mexLock`/`mexUnlock`, and exit cleanup provide deterministic teardown on every path. |
| Server application callbacks could be null and payload pointers/sizes were not consistently checked. | Null calls and invalid memory access. | Construction requires a `RequestHandler` reference. Every public buffer and stream ID is validated before transport access, and handlers receive bounded views. |
| Stream IDs larger than 15 were silently truncated by a four-bit field. | Requests could target the wrong stream. | IDs outside `0..15` return `invalid_argument` in C++ and a named MATLAB error. |
| Corrupt input left the parser at an arbitrary position. | Persistent loss of framing after UART noise. | Header reads scan for the `$` marker with a bounded discard limit and validate the remaining header before dispatch. |

## Additional correctness findings

- The Arduino example did not compile (missing semicolon) and copied `float`
  values without checking the requested byte count. The new handler requires an
  exact four-byte payload before copying.
- The Windows callback flushed the serial driver after every write, which can
  add unbounded latency. The new adapter relies on acknowledged protocol flow
  and does not force a driver drain for every fragment.
- The old public state structs exposed mutable parser buffers and state flags.
  New endpoint state is private and a scope guard restores reentrancy state on
  every return path.
- Generic checksum failures and malformed metadata were conflated. The new API
  returns distinct strongly typed status values.
- S-functions advertised exception-free behavior while calling blocking code
  and performing weak parameter validation. New blocks validate token, stream,
  and width at model setup and do not claim exception-free/code-generation
  compatibility.
- No tests protected the actual frame layout or handshake. Native tests now
  cover both roles, both operations, exact bytes, fragmented I/O, validation,
  and checksum failure behavior.

## Limits retained for compatibility

The one-byte XOR detects some transmission errors but is not collision resistant
and provides no authenticity. The fixed legacy frame also cannot report a server
handler error to the peer, negotiate a version, or carry more than 255 bytes.
Changing any of these would break the required wire compatibility. Applications
must use a trusted physical link or add security outside this protocol; a future
version should use a distinct marker/version and a stronger integrity design.
