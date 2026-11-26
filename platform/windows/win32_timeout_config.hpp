#ifndef UARTLINK_WIN32_TIMEOUT_CONFIG_HPP
#define UARTLINK_WIN32_TIMEOUT_CONFIG_HPP

#include <stdint.h>

#include "uartlink/byte_stream.hpp"

namespace uartlink {

/** @brief Values assigned to the five fields of Win32 `COMMTIMEOUTS`. */
struct Win32TimeoutConfig {
    uint32_t read_interval; ///< Inter-byte read timeout or Win32 special-mode sentinel.
    uint32_t read_multiplier; ///< Per-byte read timeout or first-byte-mode sentinel.
    uint32_t read_constant; ///< Fixed component of the Win32 read timeout.
    uint32_t write_multiplier; ///< Per-byte write timeout, set to zero by UARTLink.
    uint32_t write_constant; ///< Fixed component of the Win32 write timeout.
};

/**
 * @brief Maps ByteStream timeout values to synchronous Win32 serial timeouts.
 * Finite zero writes use a 1 ms driver timeout because Win32 interprets a zero
 * write multiplier and constant as no write timeout. A zero read remains an
 * immediate buffered read; positive reads wait for the first byte; infinite
 * reads and writes leave the corresponding native timeout fields at zero.
 * @param read_timeout_ms ByteStream read timeout in milliseconds, or kInfiniteTimeoutMs.
 * @param write_timeout_ms ByteStream write timeout in milliseconds, or kInfiniteTimeoutMs.
 * @return Native interval, multiplier, and constant fields for both directions.
 */
constexpr Win32TimeoutConfig makeWin32TimeoutConfig(
    uint32_t read_timeout_ms,
    uint32_t write_timeout_ms) noexcept {
    const bool finite_read = read_timeout_ms != kInfiniteTimeoutMs;
    const bool finite_write = write_timeout_ms != kInfiniteTimeoutMs;
    return {
        finite_read ? kInfiniteTimeoutMs : 0U,
        finite_read && read_timeout_ms != 0U ? kInfiniteTimeoutMs : 0U,
        finite_read ? read_timeout_ms : 0U,
        0U,
        finite_write ? (write_timeout_ms == 0U ? 1U : write_timeout_ms) : 0U};
}

}  // namespace uartlink

#endif  // UARTLINK_WIN32_TIMEOUT_CONFIG_HPP
