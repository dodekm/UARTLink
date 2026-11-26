#ifndef UARTLINK_CLIENT_HPP
#define UARTLINK_CLIENT_HPP

/**
 * @file client.hpp
 * @brief Synchronous initiating endpoint for the UARTLink protocol.
 */

/** @cond UARTLINK_INTERNAL */
#if defined(ARDUINO_ARCH_AVR)
#define UARTLINK_IS_TRIVIALLY_COPYABLE(Type) __is_trivially_copyable(Type)
#else
#include <type_traits>
#define UARTLINK_IS_TRIVIALLY_COPYABLE(Type) std::is_trivially_copyable<Type>::value
#endif
/** @endcond */

#include "uartlink/byte_stream.hpp"
#include "uartlink/protocol.hpp"

namespace uartlink {

/**
 * @brief Synchronous client that initiates legacy read and write transactions.
 * @ingroup uartlink_endpoints
 *
 * Client owns no external resources. The referenced ByteStream and optional
 * TimestampSource must outlive it. The class keeps one fixed 260-byte staging
 * buffer, performs no dynamic allocation, and never exposes partially validated
 * received data to its caller.
 *
 * @par Transaction behavior
 * - write() sends a write header and data phase, then validates the server's
 *   response header.
 * - read() sends a read header, validates the returned data phase, copies the
 *   payload, then sends a response header.
 * - A null timestamp source emits `0.0F` for client write timestamps.
 *
 * @par Thread safety and reentrancy
 * One instance supports one operation at a time. It is not internally
 * thread-safe; callers must serialize access. A same-instance reentrant call is
 * rejected with Status::busy, but the `busy()` accessor is diagnostic rather
 * than a synchronization primitive.
 *
 * @par Wire compatibility
 * Payload bytes are opaque. Typed helpers copy the native object representation;
 * applications are responsible for payload type size, byte order, and ABI
 * agreement between peers.
 */
class Client final {
public:
    /**
     * @brief Constructs a client over an existing transport.
     *
     * @param transport Full-duplex transport used for every transaction. It must
     *        remain valid and must not be concurrently consumed elsewhere.
     * @param timestamp_source Optional source for timestamps attached to write
     *        payloads. Null selects the backward-compatible value `0.0F`.
     * @param options Read/write timeout configuration copied into the client.
     */
    explicit Client(
        ByteStream& transport,
        TimestampSource* timestamp_source = nullptr,
        Options options = Options()) noexcept;

    /** @brief Clients are non-copyable because they reference a live session transport. */
    Client(const Client&) = delete;

    /** @brief Clients are non-assignable because their transport reference is immutable. */
    Client& operator=(const Client&) = delete;

    /**
     * @brief Sends one payload to a server stream and waits for acknowledgement.
     *
     * @param stream_id Destination stream in the inclusive range `0..15`.
     * @param payload Opaque payload bytes. Maximum length is kMaxPayloadSize;
     *        `data` may be null only for an empty payload.
     * @retval Status::ok Data and matching response header were transferred.
     * @retval Status::invalid_argument Stream ID or payload view is invalid.
     * @retval Status::busy This client is already executing an operation.
     * @retval Status::io_timeout Required transport progress timed out.
     * @retval Status::io_closed Transport is closed.
     * @retval Status::io_error Transport violated its contract or reported an error.
     * @retval Status::malformed_frame Response header marker is invalid or frame
     *         resynchronization exceeded its bounded discard limit.
     * @retval Status::checksum_mismatch Response header checksum is invalid.
     * @retval Status::unsupported_operation Response operation nibble is unknown.
     * @retval Status::unexpected_response Response operation, stream, or size does
     *         not match this request.
     */
    Status write(StreamId stream_id, ConstBuffer payload) noexcept;

    /**
     * @brief Reads an exact-size payload from a server stream.
     *
     * Received bytes are staged and checksum-validated before `payload.data` is
     * modified. The acknowledgement is sent after the copy. If acknowledgement
     * transmission fails, the caller buffer contains valid received data but the
     * method returns the transport failure and does not update the timestamp
     * output or lastReceivedTimestamp().
     *
     * @param stream_id Source stream in the inclusive range `0..15`.
     * @param[out] payload Exact number of bytes requested. Maximum length is
     *        kMaxPayloadSize; `data` may be null only for an empty payload.
     * @param[out] timestamp Optional destination for the sender's timestamp. It is
     *        updated only when the complete transaction succeeds.
     * @retval Status::ok Data was validated, copied, and acknowledged.
     * @retval Status::invalid_argument Stream ID or payload view is invalid.
     * @retval Status::busy This client is already executing an operation.
     * @retval Status::io_timeout Required transport progress timed out.
     * @retval Status::io_closed Transport is closed.
     * @retval Status::io_error Transport violated its contract or reported an error.
     * @retval Status::checksum_mismatch Data-phase XOR is invalid.
     */
    Status read(StreamId stream_id, MutableBuffer payload, Timestamp* timestamp = nullptr) noexcept;

    /**
     * @brief Sends one trivially copyable object using its native representation.
     *
     * @tparam T Trivially copyable type no larger than kMaxPayloadSize.
     * @param stream_id Destination stream in the inclusive range `0..15`.
     * @param value Object whose bytes are sent.
     * @return The same status set as write().
     * @warning This helper does not normalize padding, integer byte order, or
     *          floating-point representation. Prefer explicit serialization when
     *          peers do not share an ABI.
     */
    template <typename T>
    Status writeValue(StreamId stream_id, const T& value) noexcept {
        static_assert(UARTLINK_IS_TRIVIALLY_COPYABLE(T),
                      "wire values must be trivially copyable");
        static_assert(sizeof(T) <= kMaxPayloadSize, "value exceeds the wire payload limit");
        const ConstBuffer payload = {
            reinterpret_cast<const uint8_t*>(&value), sizeof(T)};
        return write(stream_id, payload);
    }

    /**
     * @brief Receives one trivially copyable object using its native representation.
     *
     * @tparam T Trivially copyable type no larger than kMaxPayloadSize.
     * @param stream_id Source stream in the inclusive range `0..15`.
     * @param[out] value Object overwritten only after payload checksum validation.
     * @param[out] timestamp Optional successful-transaction timestamp output.
     * @return The same status set as read().
     * @warning This helper does not normalize padding, integer byte order, or
     *          floating-point representation. Prefer explicit deserialization when
     *          peers do not share an ABI.
     */
    template <typename T>
    Status readValue(StreamId stream_id, T& value, Timestamp* timestamp = nullptr) noexcept {
        static_assert(UARTLINK_IS_TRIVIALLY_COPYABLE(T),
                      "wire values must be trivially copyable");
        static_assert(sizeof(T) <= kMaxPayloadSize, "value exceeds the wire payload limit");
        const MutableBuffer payload = {reinterpret_cast<uint8_t*>(&value), sizeof(T)};
        return read(stream_id, payload, timestamp);
    }

    /**
     * @brief Reports whether this instance is currently inside an operation.
     * @return `true` during read()/write(), otherwise `false`.
     * @warning This unsynchronized observation is not a cross-thread lock.
     */
    bool busy() const noexcept { return busy_; }

    /**
     * @brief Returns the timestamp from the most recent successful read transaction.
     * @return Last successfully acknowledged read timestamp, initially `0.0F`.
     */
    Timestamp lastReceivedTimestamp() const noexcept { return last_received_timestamp_; }

private:
    ByteStream& transport_;
    TimestampSource* timestamp_source_;
    Options options_;
    bool busy_;
    Timestamp last_received_timestamp_;
    uint8_t payload_buffer_[kPayloadPrefixSize + kMaxPayloadSize];
};

}  // namespace uartlink

#undef UARTLINK_IS_TRIVIALLY_COPYABLE

#endif  // UARTLINK_CLIENT_HPP
