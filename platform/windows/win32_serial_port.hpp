#ifndef UARTLINK_WIN32_SERIAL_PORT_HPP
#define UARTLINK_WIN32_SERIAL_PORT_HPP

/**
 * @file win32_serial_port.hpp
 * @brief RAII Windows COM-port implementation of ByteStream.
 */

#if !defined(_WIN32)
#error "Win32SerialPort is available only on Windows"
#endif

#include <stdint.h>

#include "uartlink/byte_stream.hpp"

namespace uartlink {

/**
 * @brief Exclusive, synchronous RAII adapter for a Windows COM port.
 * @ingroup uartlink_platform
 *
 * `open()` configures 8 data bits, no parity, one stop bit, binary mode, no
 * hardware/software flow control, and enabled DTR/RTS. Ports use the canonical
 * `\\.\COMn` path, so port numbers above nine are supported. Opening is exclusive.
 *
 * The class owns the native handle from a successful open until close() or
 * destruction. It is not thread-safe; serialize reads, writes, open, and close.
 */
class Win32SerialPort final : public ByteStream {
public:
    /** @brief Constructs a closed serial-port adapter. */
    Win32SerialPort() noexcept;

    /** @brief Closes the port if necessary and releases its native handle. */
    ~Win32SerialPort() override;

    /** @brief Serial-port adapters cannot share ownership by copying. */
    Win32SerialPort(const Win32SerialPort&) = delete;

    /** @brief Serial-port adapters cannot be copy-assigned. */
    Win32SerialPort& operator=(const Win32SerialPort&) = delete;

    /**
     * @brief Opens and configures a COM port, replacing any current connection.
     *
     * Existing ownership is closed before opening the requested port. On any
     * configuration failure, the newly opened native handle is closed and the
     * object remains closed. Receive and transmit queues are purged on success.
     *
     * @param port_number Numeric suffix of `COMn`, in the range `1..65535`.
     * @param baud_rate Nonzero baud rate accepted by the Windows driver.
     * @retval Status::ok Port was opened, configured, and purged.
     * @retval Status::invalid_argument Port number or baud rate is outside its range.
     * @retval Status::io_error A Win32 open/configuration operation failed; call
     *         lastSystemError() immediately for the native error code.
     */
    Status open(uint32_t port_number, uint32_t baud_rate) noexcept;

    /**
     * @brief Closes the native handle.
     *
     * The operation is idempotent. Pending synchronous operations must not be
     * running concurrently. CloseHandle failures cannot be reported by this API.
     */
    void close() noexcept;

    /**
     * @brief Tests whether this object currently owns a native COM handle.
     * @return `true` after a successful open and before close/destruction.
     */
    bool isOpen() const noexcept;

    /**
     * @brief Returns the most recently recorded Win32 error code.
     * @return Value from `GetLastError()` captured by the latest failing native
     *         operation, or `ERROR_SUCCESS` after a successful open.
     * @note The value is meaningful when the immediately preceding API result was
     *       Status::io_error or IoStatus::error; successful transfers do not clear it.
     */
    uint32_t lastSystemError() const noexcept { return last_system_error_; }

    /**
     * @brief Performs one synchronous `ReadFile()` operation.
     *
     * @param destination Writable storage; non-null for nonzero requests.
     * @param requested Maximum byte count for this native call.
     * @param timeout_ms First-byte timeout in milliseconds. Finite reads return
     *        available bytes promptly; kInfiniteTimeoutMs requests a blocking read.
     * @return Successful byte count, `IoStatus::timeout` when no byte arrives in
     *         time, `IoStatus::closed` for an invalid/aborted handle, or
     *         `IoStatus::error` for other native failures.
     */
    IoResult read(
        uint8_t* destination,
        size_t requested,
        uint32_t timeout_ms) noexcept override;

    /**
     * @brief Performs one synchronous `WriteFile()` operation.
     *
     * @param source Readable storage; non-null for nonzero requests.
     * @param requested Maximum byte count for this native call.
     * @param timeout_ms Total write timeout in milliseconds; zero requests a
     *        finite minimum driver timeout (1 ms), and kInfiniteTimeoutMs
     *        requests no driver write timeout.
     * @return Successful byte count, `IoStatus::timeout` for zero progress,
     *         `IoStatus::closed` for an invalid/aborted handle, or
     *         `IoStatus::error` for other native failures.
     * @note The method does not call `FlushFileBuffers()`; protocol handshakes
     *       provide ordering without imposing a potentially unbounded driver drain.
     */
    IoResult write(
        const uint8_t* source,
        size_t requested,
        uint32_t timeout_ms) noexcept override;

private:
    bool configureTimeouts(uint32_t read_timeout_ms, uint32_t write_timeout_ms) noexcept;
    IoResult failedTransfer() noexcept;

    void* handle_;
    uint32_t read_timeout_ms_;
    uint32_t write_timeout_ms_;
    uint32_t last_system_error_;
};

}  // namespace uartlink

#endif  // UARTLINK_WIN32_SERIAL_PORT_HPP
