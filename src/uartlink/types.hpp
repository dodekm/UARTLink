#ifndef UARTLINK_TYPES_HPP
#define UARTLINK_TYPES_HPP

/**
 * @file types.hpp
 * @brief Fundamental UARTLink types, limits, configuration, and status codes.
 */

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Backward-compatible framed byte-stream communication.
 *
 * The namespace contains the allocation-free protocol codec, synchronous
 * client/server endpoints, abstract transport contracts, and platform adapters.
 * Unless a declaration explicitly says otherwise, public functions are
 * non-throwing and do not allocate memory.
 */
namespace uartlink {

/**
 * @brief Logical stream number carried in the low nibble of a frame header.
 * @invariant Valid on-wire values are in the inclusive range `0..15`.
 * @ingroup uartlink_core
 */
using StreamId = uint8_t;

/**
 * @brief Timestamp representation used by the legacy wire protocol.
 *
 * Timestamps are serialized as an IEEE-754 binary32 value in little-endian byte
 * order. The numeric unit and epoch are selected by the TimestampSource.
 * @ingroup uartlink_core
 */
using Timestamp = float;

/**
 * @brief Maximum payload length representable by the legacy one-byte length field.
 * @ingroup uartlink_core
 */
constexpr size_t kMaxPayloadSize = 255U;

/**
 * @brief Default inactivity timeout for protocol reads, in milliseconds.
 * @ingroup uartlink_core
 */
constexpr uint32_t kDefaultReadTimeoutMs = 1000U;

/**
 * @brief Default inactivity timeout for protocol writes, in milliseconds.
 * @ingroup uartlink_core
 */
constexpr uint32_t kDefaultWriteTimeoutMs = 1000U;

/**
 * @brief Sentinel requesting an unbounded transport wait.
 * @warning A platform adapter may approximate this value if its native API has
 *          no truly infinite timeout representation.
 * @ingroup uartlink_core
 */
constexpr uint32_t kInfiniteTimeoutMs = UINT32_MAX;

/**
 * @brief Result of a protocol, endpoint, or platform operation.
 * @ingroup uartlink_core
 *
 * Functions return the most specific available status. No public protocol API
 * uses exceptions for ordinary failure reporting.
 */
enum class Status : uint8_t {
    ok = 0,                ///< Operation completed successfully.
    invalid_argument,      ///< A pointer, size, stream ID, or enum value is invalid.
    busy,                  ///< Reentrant operation attempted on an active endpoint.
    io_timeout,            ///< Transport made no required progress before its timeout.
    io_closed,             ///< Transport is closed or was closed during the operation.
    io_error,              ///< Unclassified transport or operating-system I/O failure.
    malformed_frame,       ///< Header marker or header size is invalid.
    checksum_mismatch,     ///< Header or payload XOR does not match the received bytes.
    unexpected_response,   ///< Response stream ID, operation, or payload size differs.
    unsupported_operation, ///< Header contains an operation not defined by the protocol.
    handler_error          ///< Server-side application handler rejected the request.
};

/**
 * @brief Returns a stable English description of a Status.
 *
 * @param status Status to describe, including values not currently enumerated.
 * @return Pointer to a process-lifetime, null-terminated string. The caller must
 *         not modify or free it. Unknown values return `"unknown error"`.
 * @ingroup uartlink_core
 */
const char* statusMessage(Status status) noexcept;

/**
 * @brief Per-endpoint transport timeout configuration.
 * @ingroup uartlink_endpoints
 *
 * A timeout applies to each underlying transport call, not necessarily to the
 * complete multi-frame transaction. The protocol engine repeats calls after a
 * short successful transfer. Use kInfiniteTimeoutMs for an unbounded wait where
 * supported, or `0` to request an immediate/non-blocking attempt.
 */
struct Options {
    /** @brief Timeout supplied to transport reads, in milliseconds. */
    uint32_t read_timeout_ms;

    /** @brief Timeout supplied to transport writes, in milliseconds. */
    uint32_t write_timeout_ms;

    /**
     * @brief Constructs endpoint timeout options.
     * @param read_timeout Read inactivity timeout in milliseconds.
     * @param write_timeout Write inactivity timeout in milliseconds.
     */
    constexpr Options(
        uint32_t read_timeout = kDefaultReadTimeoutMs,
        uint32_t write_timeout = kDefaultWriteTimeoutMs) noexcept
        : read_timeout_ms(read_timeout), write_timeout_ms(write_timeout) {}
};

/**
 * @brief Non-owning writable byte range.
 * @ingroup uartlink_core
 *
 * The pointed-to storage must remain valid for the duration of the receiving
 * call. `data` may be null only when `size == 0`.
 */
struct MutableBuffer {
    /** @brief First writable byte, or null for an empty range. */
    uint8_t* data;

    /** @brief Number of writable bytes beginning at data. */
    size_t size;
};

/**
 * @brief Non-owning read-only byte range.
 * @ingroup uartlink_core
 *
 * The pointed-to storage must remain valid for the duration of the sending
 * call. `data` may be null only when `size == 0`.
 */
struct ConstBuffer {
    /** @brief First readable byte, or null for an empty range. */
    const uint8_t* data;

    /** @brief Number of readable bytes beginning at data. */
    size_t size;
};

}  // namespace uartlink

#endif  // UARTLINK_TYPES_HPP
