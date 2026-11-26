#ifndef UARTLINK_BYTE_STREAM_HPP
#define UARTLINK_BYTE_STREAM_HPP

/**
 * @file byte_stream.hpp
 * @brief Abstract byte transport and timestamp provider contracts.
 */

#include "uartlink/types.hpp"

namespace uartlink {

/**
 * @brief Outcome reported by a single ByteStream operation.
 * @ingroup uartlink_transport
 */
enum class IoStatus : uint8_t {
    ok = 0, ///< Call succeeded; zero progress is valid only for a zero-byte request.
    timeout, ///< Requested progress did not complete within the supplied timeout.
    closed, ///< Transport is not open or became unavailable permanently.
    error ///< Transport encountered an implementation- or platform-specific failure.
};

/**
 * @brief Byte count and status returned by ByteStream implementations.
 * @ingroup uartlink_transport
 *
 * `transferred` must never exceed the corresponding requested byte count. An
 * implementation may report a positive count together with a non-success status
 * when the native operation made partial progress before failing. UARTLink treats
 * that status as the transaction result and does not silently discard it.
 */
struct IoResult {
    /** @brief Number of bytes read into or written from the caller's buffer. */
    size_t transferred;

    /** @brief Outcome of the transport call. */
    IoStatus status;

    /**
     * @brief Constructs a transport result.
     * @param count Number of bytes transferred; must not exceed the request size.
     * @param result Outcome associated with the transfer.
     */
    constexpr IoResult(size_t count = 0U, IoStatus result = IoStatus::ok) noexcept
        : transferred(count), status(result) {}
};

/**
 * @brief Abstract full-duplex byte transport used by protocol endpoints.
 * @ingroup uartlink_transport
 *
 * Implementations may return short successful transfers; Client and Server
 * automatically continue until their current protocol field is complete. A
 * transport object is non-owning from an endpoint's perspective and must outlive
 * every endpoint that references it.
 *
 * @par Required implementation invariants
 * - Never access bytes outside the supplied range.
 * - Never return `transferred > requested`.
 * - Return `{0, IoStatus::ok}` only for a zero-byte request.
 * - Accept a null data pointer only when `requested == 0`.
 * - Do not throw exceptions through this interface.
 *
 * @par Thread safety
 * The interface does not provide synchronization. Unless a concrete adapter
 * explicitly documents stronger guarantees, serialize access to one instance.
 */
class ByteStream {
public:
    /** @brief Enables destruction through a ByteStream pointer or reference. */
    virtual ~ByteStream() {}

    /**
     * @brief Attempts to receive up to `requested` bytes.
     *
     * @param destination Writable storage for the received bytes. Must be non-null
     *        when `requested != 0`.
     * @param requested Maximum number of bytes to receive.
     * @param timeout_ms Adapter-specific inactivity timeout in milliseconds;
     *        kInfiniteTimeoutMs requests an unbounded wait where supported.
     * @return Transfer count and transport status. Short successful transfers are
     *         permitted and will be retried by the protocol engine.
     */
    virtual IoResult read(
        uint8_t* destination,
        size_t requested,
        uint32_t timeout_ms) noexcept = 0;

    /**
     * @brief Attempts to transmit up to `requested` bytes.
     *
     * @param source Readable storage containing bytes to transmit. Must be
     *        non-null when `requested != 0`.
     * @param requested Maximum number of bytes to transmit.
     * @param timeout_ms Adapter-specific inactivity timeout in milliseconds;
     *        kInfiniteTimeoutMs requests an unbounded wait where supported.
     * @return Transfer count and transport status. Short successful transfers are
     *         permitted and will be retried by the protocol engine.
     */
    virtual IoResult write(
        const uint8_t* source,
        size_t requested,
        uint32_t timeout_ms) noexcept = 0;
};

/**
 * @brief Abstract provider for timestamps embedded in outgoing data phases.
 * @ingroup uartlink_transport
 *
 * The protocol does not prescribe an epoch or unit. Both peers must agree on the
 * interpretation. ArduinoClock, for example, reports seconds since boot.
 */
class TimestampSource {
public:
    /** @brief Enables destruction through a TimestampSource pointer or reference. */
    virtual ~TimestampSource() {}

    /**
     * @brief Obtains the timestamp for the next outgoing data phase.
     * @return Value serialized as IEEE-754 binary32 little-endian.
     */
    virtual Timestamp now() noexcept = 0;
};

}  // namespace uartlink

#endif  // UARTLINK_BYTE_STREAM_HPP
