#include "win32_serial_port.hpp"
#include "windows.h"

#include <cwchar>
#include <stdexcept>
#include <iostream>

namespace {

using uartlink::IoStatus;
using uartlink::Win32SerialPort;

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool sameTimeouts(const COMMTIMEOUTS& a, const COMMTIMEOUTS& b) {
    return a.ReadIntervalTimeout == b.ReadIntervalTimeout &&
           a.ReadTotalTimeoutMultiplier == b.ReadTotalTimeoutMultiplier &&
           a.ReadTotalTimeoutConstant == b.ReadTotalTimeoutConstant &&
           a.WriteTotalTimeoutMultiplier == b.WriteTotalTimeoutMultiplier &&
           a.WriteTotalTimeoutConstant == b.WriteTotalTimeoutConstant;
}

COMMTIMEOUTS expectedTimeouts(
    DWORD read_interval, DWORD read_multiplier, DWORD read_constant,
    DWORD write_multiplier, DWORD write_constant) {
    return {read_interval, read_multiplier, read_constant, write_multiplier, write_constant};
}

void testOpenConfigurationDefaultsAndClose() {
    Win32Mock::reset();
    {
        Win32SerialPort port;
        expect(port.open(12U, 115200U) == uartlink::Status::ok,
               "open should configure the mock COM port");
        expect(port.isOpen() && port.lastSystemError() == ERROR_SUCCESS,
               "successful open state or error code is wrong");
        const Win32Mock::State& s = Win32Mock::state();
        expect(std::wcscmp(s.last_path, L"\\\\.\\COM12") == 0,
               "port path should use canonical syntax for COM numbers above nine");
        expect(s.create_calls == 1 && s.setup_calls == 1 && s.get_state_calls == 1 &&
                   s.set_state_calls == 1,
               "open should perform each setup operation once");
        expect(s.configured_dcb.BaudRate == 115200U && s.configured_dcb.ByteSize == 8U &&
                   s.configured_dcb.Parity == NOPARITY && s.configured_dcb.StopBits == ONESTOPBIT &&
                   s.configured_dcb.fBinary == TRUE && s.configured_dcb.fDtrControl == DTR_CONTROL_ENABLE &&
                   s.configured_dcb.fRtsControl == RTS_CONTROL_ENABLE,
               "serial configuration fields are incorrect");
        expect(s.purge_calls == 1 &&
                   s.purge_flags == (PURGE_RXABORT | PURGE_RXCLEAR | PURGE_TXABORT | PURGE_TXCLEAR),
               "open should purge receive and transmit queues");
        expect(sameTimeouts(s.configured_timeouts, expectedTimeouts(
                   MAXDWORD, MAXDWORD, uartlink::kDefaultReadTimeoutMs,
                   0U, uartlink::kDefaultWriteTimeoutMs)),
               "open should configure the default first-byte read and finite write timeout");
        port.close();
        port.close();
        expect(!port.isOpen() && Win32Mock::state().close_calls == 1,
               "close must release the handle once and remain idempotent");
    }
    expect(Win32Mock::state().close_calls == 1, "destruction after close must not close twice");
}

void testOpenValidationAndRollback() {
    Win32Mock::reset();
    Win32SerialPort invalid;
    expect(invalid.open(0U, 9600U) == uartlink::Status::invalid_argument &&
               invalid.open(1U, 0U) == uartlink::Status::invalid_argument &&
               Win32Mock::state().create_calls == 0,
           "invalid open arguments must not call Win32");

    Win32Mock::reset();
    Win32Mock::fail(Win32Mock::Api::purge, 1234U);
    {
        Win32SerialPort port;
        expect(port.open(4U, 9600U) == uartlink::Status::io_error && !port.isOpen(),
               "purge failure must roll back the open handle");
        expect(port.lastSystemError() == 1234U && Win32Mock::state().close_calls == 1,
               "purge rollback must preserve the native error and close the handle");
    }
    expect(Win32Mock::state().close_calls == 1,
           "destruction after rollback must not close the failed handle twice");

    Win32Mock::reset();
    Win32Mock::fail(Win32Mock::Api::set_timeouts, 4321U);
    Win32SerialPort timeout_failure;
    expect(timeout_failure.open(2U, 9600U) == uartlink::Status::io_error &&
               !timeout_failure.isOpen() && timeout_failure.lastSystemError() == 4321U,
           "timeout configuration failure must roll back and retain its error");
    expect(Win32Mock::state().close_calls == 1,
           "timeout configuration rollback must close the native handle");
}

void testTimeoutTransitionsAndCache() {
    Win32Mock::reset();
    Win32SerialPort port;
    expect(port.open(1U, 9600U) == uartlink::Status::ok, "mock port open failed");
    const int initial_calls = Win32Mock::state().timeout_calls;

    expect(port.read(nullptr, 0U, 0U).status == IoStatus::ok,
           "zero-byte read should succeed without reconfiguration");
    expect(port.read(nullptr, 1U, 0U).status == IoStatus::error,
           "nonempty null read should be rejected");

    uint8_t byte = 0U;
    Win32Mock::nextTransfer(TRUE, 1U);
    expect(port.read(&byte, 1U, 0U).status == IoStatus::ok,
           "zero-timeout read should complete with buffered data");
    expect(sameTimeouts(Win32Mock::state().configured_timeouts,
               expectedTimeouts(MAXDWORD, 0U, 0U, 0U, uartlink::kDefaultWriteTimeoutMs)),
           "zero read timeout fields are wrong");
    const int after_zero_read = Win32Mock::state().timeout_calls;
    Win32Mock::nextTransfer(TRUE, 1U);
    expect(port.read(&byte, 1U, 0U).status == IoStatus::ok &&
               Win32Mock::state().timeout_calls == after_zero_read,
           "identical read timeouts should use the cached configuration");

    Win32Mock::nextTransfer(TRUE, 1U);
    expect(port.read(&byte, 1U, 23U).status == IoStatus::ok,
           "positive-timeout read failed");
    expect(sameTimeouts(Win32Mock::state().configured_timeouts,
               expectedTimeouts(MAXDWORD, MAXDWORD, 23U, 0U, uartlink::kDefaultWriteTimeoutMs)),
           "positive read must retain first-byte timeout fields");

    Win32Mock::nextTransfer(TRUE, 1U);
    expect(port.write(&byte, 1U, 0U).status == IoStatus::ok,
           "zero-timeout write with progress failed");
    expect(sameTimeouts(Win32Mock::state().configured_timeouts,
               expectedTimeouts(MAXDWORD, MAXDWORD, 23U, 0U, 1U)),
           "zero finite write must configure a 1 ms driver timeout");
    Win32Mock::nextTransfer(TRUE, 1U);
    expect(port.write(&byte, 1U, uartlink::kInfiniteTimeoutMs).status == IoStatus::ok,
           "infinite write failed");
    expect(Win32Mock::state().configured_timeouts.WriteTotalTimeoutMultiplier == 0U &&
               Win32Mock::state().configured_timeouts.WriteTotalTimeoutConstant == 0U,
           "infinite write must disable driver timeout fields");
    Win32Mock::nextTransfer(TRUE, 1U);
    expect(port.read(&byte, 1U, uartlink::kInfiniteTimeoutMs).status == IoStatus::ok,
           "infinite read failed");
    expect(Win32Mock::state().configured_timeouts.ReadIntervalTimeout == 0U &&
               Win32Mock::state().configured_timeouts.ReadTotalTimeoutMultiplier == 0U &&
               Win32Mock::state().configured_timeouts.ReadTotalTimeoutConstant == 0U,
           "infinite read must disable read timeout fields");
    expect(Win32Mock::state().timeout_calls > initial_calls,
           "timeout transitions should reconfigure the handle");
}

void testTransferStatusesAndPartialCounts() {
    Win32Mock::reset();
    Win32SerialPort port;
    expect(port.open(3U, 9600U) == uartlink::Status::ok, "mock port open failed");
    uint8_t bytes[4] = {};

    Win32Mock::nextTransfer(TRUE, 2U);
    uartlink::IoResult result = port.read(bytes, sizeof(bytes), 10U);
    expect(result.transferred == 2U && result.status == IoStatus::ok,
           "short reads should return the actual successful byte count");
    Win32Mock::nextTransfer(TRUE, 0U);
    result = port.read(bytes, sizeof(bytes), 10U);
    expect(result.transferred == 0U && result.status == IoStatus::timeout,
           "zero progress on finite read should report timeout");
    Win32Mock::nextTransfer(TRUE, 0U);
    result = port.read(bytes, sizeof(bytes), uartlink::kInfiniteTimeoutMs);
    expect(result.transferred == 0U && result.status == IoStatus::closed,
           "zero progress on infinite read should report closed");

    Win32Mock::nextTransfer(TRUE, 3U);
    result = port.write(bytes, sizeof(bytes), 100U);
    expect(result.transferred == 3U && result.status == IoStatus::ok,
           "short writes should return the actual successful byte count");
    Win32Mock::nextTransfer(TRUE, 0U);
    result = port.write(bytes, sizeof(bytes), 100U);
    expect(result.transferred == 0U && result.status == IoStatus::timeout,
           "zero progress write should report timeout");

    Win32Mock::nextTransfer(FALSE, 0U, ERROR_INVALID_HANDLE);
    result = port.read(bytes, sizeof(bytes), 100U);
    expect(result.status == IoStatus::closed && port.lastSystemError() == ERROR_INVALID_HANDLE,
           "invalid handle read should map to closed and preserve error");
    Win32Mock::nextTransfer(FALSE, 0U, ERROR_OPERATION_ABORTED);
    result = port.write(bytes, sizeof(bytes), 100U);
    expect(result.status == IoStatus::closed && port.lastSystemError() == ERROR_OPERATION_ABORTED,
           "aborted write should map to closed and preserve error");
    Win32Mock::nextTransfer(FALSE, 0U, 77U);
    result = port.read(bytes, sizeof(bytes), 100U);
    expect(result.status == IoStatus::error && port.lastSystemError() == 77U,
           "other native failures should map to error and preserve code");

    port.close();
    expect(port.read(bytes, sizeof(bytes), 0U).status == IoStatus::closed &&
               port.write(bytes, sizeof(bytes), 0U).status == IoStatus::closed,
           "transfers on a closed port must report closed");
}

}  // namespace

int main() {
    try {
        testOpenConfigurationDefaultsAndClose();
        testOpenValidationAndRollback();
        testTimeoutTransitionsAndCache();
        testTransferStatusesAndPartialCounts();
        std::cout << "Win32 serial port shim tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Win32 serial port shim test failure: " << error.what() << '\n';
        return 1;
    }
}
