#include "win32_serial_port.hpp"
#include "win32_timeout_config.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <wchar.h>

namespace uartlink {
namespace {

HANDLE nativeHandle(void* handle) noexcept {
    return static_cast<HANDLE>(handle);
}

DWORD boundedDword(size_t value) noexcept {
    const size_t maximum = static_cast<size_t>(MAXDWORD);
    return static_cast<DWORD>(value > maximum ? maximum : value);
}

}  // namespace

Win32SerialPort::Win32SerialPort() noexcept
    : handle_(INVALID_HANDLE_VALUE),
      read_timeout_ms_(0U),
      write_timeout_ms_(0U),
      last_system_error_(ERROR_SUCCESS) {}

Win32SerialPort::~Win32SerialPort() {
    close();
}

Status Win32SerialPort::open(uint32_t port_number, uint32_t baud_rate) noexcept {
    if (port_number == 0U || port_number > 65535U || baud_rate == 0U) {
        return Status::invalid_argument;
    }

    close();

    wchar_t path[32] = {};
    const int characters =
        swprintf(
            path,
            sizeof(path) / sizeof(path[0]),
            L"\\\\.\\COM%lu",
            static_cast<unsigned long>(port_number));
    if (characters <= 0 || static_cast<size_t>(characters) >= sizeof(path) / sizeof(path[0])) {
        return Status::invalid_argument;
    }

    HANDLE handle = CreateFileW(
        path,
        GENERIC_READ | GENERIC_WRITE,
        0U,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        last_system_error_ = GetLastError();
        return Status::io_error;
    }
    handle_ = handle;

    if (!SetupComm(handle, 4096U, 4096U)) {
        last_system_error_ = GetLastError();
        close();
        return Status::io_error;
    }

    DCB settings = {};
    settings.DCBlength = sizeof(settings);
    if (!GetCommState(handle, &settings)) {
        last_system_error_ = GetLastError();
        close();
        return Status::io_error;
    }

    settings.BaudRate = static_cast<DWORD>(baud_rate);
    settings.ByteSize = 8U;
    settings.Parity = NOPARITY;
    settings.StopBits = ONESTOPBIT;
    settings.fBinary = TRUE;
    settings.fParity = FALSE;
    settings.fOutxCtsFlow = FALSE;
    settings.fOutxDsrFlow = FALSE;
    settings.fDtrControl = DTR_CONTROL_ENABLE;
    settings.fDsrSensitivity = FALSE;
    settings.fTXContinueOnXoff = TRUE;
    settings.fOutX = FALSE;
    settings.fInX = FALSE;
    settings.fErrorChar = FALSE;
    settings.fNull = FALSE;
    settings.fRtsControl = RTS_CONTROL_ENABLE;
    settings.fAbortOnError = FALSE;

    if (!SetCommState(handle, &settings)) {
        last_system_error_ = GetLastError();
        close();
        return Status::io_error;
    }

    read_timeout_ms_ = UINT32_MAX - 1U;
    write_timeout_ms_ = UINT32_MAX - 1U;
    if (!configureTimeouts(kDefaultReadTimeoutMs, kDefaultWriteTimeoutMs)) {
        close();
        return Status::io_error;
    }

    if (!PurgeComm(handle, PURGE_RXABORT | PURGE_RXCLEAR | PURGE_TXABORT | PURGE_TXCLEAR)) {
        last_system_error_ = GetLastError();
        close();
        return Status::io_error;
    }

    last_system_error_ = ERROR_SUCCESS;
    return Status::ok;
}

void Win32SerialPort::close() noexcept {
    if (isOpen()) {
        CloseHandle(nativeHandle(handle_));
    }
    handle_ = INVALID_HANDLE_VALUE;
}

bool Win32SerialPort::isOpen() const noexcept {
    return nativeHandle(handle_) != INVALID_HANDLE_VALUE && handle_ != nullptr;
}

bool Win32SerialPort::configureTimeouts(
    uint32_t read_timeout_ms,
    uint32_t write_timeout_ms) noexcept {
    if (!isOpen()) {
        return false;
    }
    if (read_timeout_ms == read_timeout_ms_ && write_timeout_ms == write_timeout_ms_) {
        return true;
    }

    const Win32TimeoutConfig config =
        makeWin32TimeoutConfig(read_timeout_ms, write_timeout_ms);
    COMMTIMEOUTS timeouts = {};
    timeouts.ReadIntervalTimeout = static_cast<DWORD>(config.read_interval);
    timeouts.ReadTotalTimeoutMultiplier = static_cast<DWORD>(config.read_multiplier);
    timeouts.ReadTotalTimeoutConstant = static_cast<DWORD>(config.read_constant);
    timeouts.WriteTotalTimeoutMultiplier = static_cast<DWORD>(config.write_multiplier);
    timeouts.WriteTotalTimeoutConstant = static_cast<DWORD>(config.write_constant);

    if (!SetCommTimeouts(nativeHandle(handle_), &timeouts)) {
        last_system_error_ = GetLastError();
        return false;
    }
    read_timeout_ms_ = read_timeout_ms;
    write_timeout_ms_ = write_timeout_ms;
    return true;
}

IoResult Win32SerialPort::failedTransfer() noexcept {
    last_system_error_ = GetLastError();
    if (last_system_error_ == ERROR_INVALID_HANDLE ||
        last_system_error_ == ERROR_OPERATION_ABORTED) {
        return IoResult(0U, IoStatus::closed);
    }
    return IoResult(0U, IoStatus::error);
}

IoResult Win32SerialPort::read(
    uint8_t* destination,
    size_t requested,
    uint32_t timeout_ms) noexcept {
    if ((requested != 0U && destination == nullptr) || !isOpen()) {
        return IoResult(0U, isOpen() ? IoStatus::error : IoStatus::closed);
    }
    if (requested == 0U) {
        return IoResult();
    }
    if (!configureTimeouts(timeout_ms, write_timeout_ms_)) {
        return IoResult(0U, IoStatus::error);
    }

    DWORD transferred = 0U;
    if (!ReadFile(
            nativeHandle(handle_),
            destination,
            boundedDword(requested),
            &transferred,
            nullptr)) {
        return failedTransfer();
    }
    if (transferred == 0U) {
        return IoResult(0U, timeout_ms == kInfiniteTimeoutMs ? IoStatus::closed : IoStatus::timeout);
    }
    return IoResult(static_cast<size_t>(transferred), IoStatus::ok);
}

IoResult Win32SerialPort::write(
    const uint8_t* source,
    size_t requested,
    uint32_t timeout_ms) noexcept {
    if ((requested != 0U && source == nullptr) || !isOpen()) {
        return IoResult(0U, isOpen() ? IoStatus::error : IoStatus::closed);
    }
    if (requested == 0U) {
        return IoResult();
    }
    if (!configureTimeouts(read_timeout_ms_, timeout_ms)) {
        return IoResult(0U, IoStatus::error);
    }

    DWORD transferred = 0U;
    if (!WriteFile(
            nativeHandle(handle_),
            source,
            boundedDword(requested),
            &transferred,
            nullptr)) {
        return failedTransfer();
    }
    if (transferred == 0U) {
        return IoResult(0U, IoStatus::timeout);
    }
    return IoResult(static_cast<size_t>(transferred), IoStatus::ok);
}

}  // namespace uartlink
