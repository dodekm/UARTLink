#ifndef UARTLINK_ARDUINO_STREAM_HPP
#define UARTLINK_ARDUINO_STREAM_HPP

/**
 * @file arduino_stream.hpp
 * @brief Arduino Stream and millisecond-clock adapters.
 */

#if !defined(ARDUINO)
#error "ArduinoStream is intended for Arduino builds"
#endif

#include <Arduino.h>
#include <limits.h>

#include "uartlink/byte_stream.hpp"

namespace uartlink {

/**
 * @brief Adapts an Arduino `Stream`, including `HardwareSerial`, to ByteStream.
 * @ingroup uartlink_platform
 *
 * The adapter is non-owning; the Arduino stream must outlive it. Each read
 * temporarily applies its requested timeout through `Stream::setTimeout()` and
 * restores the stream's prior timeout afterwards. Writes delegate to
 * `Stream::write()`.
 * The adapter is not thread-safe and should be accessed by one endpoint.
 */
class ArduinoStream final : public ByteStream {
public:
    /**
     * @brief Constructs an adapter for an existing Arduino stream.
     * @param stream Stream instance that must outlive this adapter.
     */
    explicit ArduinoStream(Stream& stream) noexcept : stream_(stream) {}

    /**
     * @brief Reads bytes using `Stream::readBytes()`.
     *
     * @param destination Writable storage; non-null for nonzero requests.
     * @param requested Number of bytes requested.
     * @param timeout_ms Timeout temporarily passed to `Stream::setTimeout()`.
     *        An infinite UARTLink timeout maps to `ULONG_MAX` and is therefore a
     *        long finite wait on typical Arduino targets. The stream's previous
     *        timeout is restored after the read.
     * @return `IoStatus::ok` only when every requested byte was received;
     *         otherwise `IoStatus::timeout`, or `IoStatus::error` for an invalid
     *         pointer. Zero-byte requests succeed immediately.
     */
    IoResult read(
        uint8_t* destination,
        size_t requested,
        uint32_t timeout_ms) noexcept override {
        if (requested != 0U && destination == nullptr) {
            return IoResult(0U, IoStatus::error);
        }
        if (requested == 0U) {
            return IoResult();
        }
        const unsigned long timeout =
            timeout_ms == kInfiniteTimeoutMs ? ULONG_MAX : static_cast<unsigned long>(timeout_ms);
        const unsigned long previous_timeout = stream_.getTimeout();
        if (timeout != previous_timeout) {
            stream_.setTimeout(timeout);
        }
        const size_t transferred = stream_.readBytes(
            reinterpret_cast<char*>(destination), requested);
        if (timeout != previous_timeout) {
            stream_.setTimeout(previous_timeout);
        }
        return IoResult(
            transferred,
            transferred == requested ? IoStatus::ok : IoStatus::timeout);
    }

    /**
     * @brief Writes bytes using `Stream::write()`.
     *
     * @param source Readable storage; non-null for nonzero requests.
     * @param requested Number of bytes requested.
     * @param timeout_ms Ignored because the base Arduino `Stream` write API has no
     *        portable per-call timeout parameter.
     * @return Number accepted by the stream and `IoStatus::ok`; a zero-byte result
     *         for a nonempty request returns `IoStatus::error`. Short successful
     *         writes are continued by the protocol engine.
     * @warning A concrete Arduino stream may block inside `write()` according to
     *          its own buffering and driver behavior.
     */
    IoResult write(
        const uint8_t* source,
        size_t requested,
        uint32_t timeout_ms) noexcept override {
        static_cast<void>(timeout_ms);
        if (requested != 0U && source == nullptr) {
            return IoResult(0U, IoStatus::error);
        }
        if (requested == 0U) {
            return IoResult();
        }
        const size_t transferred = stream_.write(source, requested);
        return IoResult(
            transferred,
            transferred == 0U ? IoStatus::error : IoStatus::ok);
    }

private:
    Stream& stream_;
};

/**
 * @brief Timestamp source returning fractional seconds since Arduino boot.
 * @ingroup uartlink_platform
 *
 * The value is `millis() * 0.001F`. Its resolution decreases as the float grows,
 * and it follows the target's `millis()` wrap behavior (commonly about 49.7 days
 * for a 32-bit unsigned millisecond counter).
 */
class ArduinoClock final : public TimestampSource {
public:
    /**
     * @brief Gets elapsed seconds derived from `millis()`.
     * @return Seconds since boot in the legacy binary32 timestamp representation.
     */
    Timestamp now() noexcept override {
        return static_cast<Timestamp>(millis()) * 0.001F;
    }
};

}  // namespace uartlink

#endif  // UARTLINK_ARDUINO_STREAM_HPP
