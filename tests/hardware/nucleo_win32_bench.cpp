#include "uartlink/uartlink.hpp"
#include "win32_serial_port.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {

using Clock = std::chrono::steady_clock;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void requireStatus(uartlink::Status status, const char* operation) {
    if (status != uartlink::Status::ok) {
        throw std::runtime_error(std::string(operation) + " failed: " +
                                 uartlink::statusMessage(status));
    }
}

double requireIdle(uartlink::Win32SerialPort& serial, uint32_t timeout_ms) {
    uint8_t byte = 0U;
    const auto started = Clock::now();
    const auto result = serial.read(&byte, 1U, timeout_ms);
    require(result.status == uartlink::IoStatus::timeout && result.transferred == 0U,
            "Idle read did not time out without data.");
    return std::chrono::duration<double, std::milli>(Clock::now() - started).count();
}

void sendBytes(uartlink::Win32SerialPort& serial, const uint8_t* bytes, size_t length) {
    while (length != 0U) {
        const auto sent = serial.write(bytes, length, 250U);
        require(sent.status == uartlink::IoStatus::ok && sent.transferred > 0U &&
                    sent.transferred <= length,
                "Could not send test fixture bytes.");
        bytes += sent.transferred;
        length -= sent.transferred;
    }
}

void verifyDemo(uartlink::Win32SerialPort& serial) {
    const double immediate_ms = requireIdle(serial, 0U);
    const double finite_ms = requireIdle(serial, 50U);
    // Include room for Windows scheduling jitter while catching a wrong timeout mode.
    require(immediate_ms < 250.0 && finite_ms >= 20.0 && finite_ms < 1000.0,
            "Observed read timeout is outside the bench bounds.");
    std::printf("Win32 idle reads | zero %.3f ms | configured 50 ms %.3f ms\n",
                immediate_ms, finite_ms);

    uartlink::Client client(serial, nullptr, uartlink::Options(250U, 0U));
    requireStatus(client.writeValue(1U, 3.75F), "configured-zero Win32 write");
    float count = 0.0F;
    requireStatus(client.readValue(4U, count), "demo accepted count read");

    // Reject corrupt checksums independently of the production frame encoder.
    constexpr uint8_t bad_header[] = {0x24U, 0x21U, 0x04U, 0x24U};
    sendBytes(serial, bad_header, sizeof(bad_header));
    (void)requireIdle(serial, 100U);
    constexpr uint8_t bad_payload[] = {
        0x24U, 0x21U, 0x04U, 0x25U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0x80U, 0x3FU};
    sendBytes(serial, bad_payload, sizeof(bad_payload));
    (void)requireIdle(serial, 100U);

    float readback = 0.0F;
    requireStatus(client.readValue(2U, readback), "same-session read after corrupt frames");
    require(readback == 3.75F, "Corrupt frame changed the setpoint.");
    requireStatus(client.readValue(4U, readback), "demo post-error count read");
    require(readback == count, "Corrupt frame changed the accepted-write count.");
    std::printf("Win32 demo passed configured-zero write and recovery after corrupt frames.\n");
}

void verifyEcho(uartlink::Win32SerialPort& serial) {
    uartlink::Client client(serial, nullptr, uartlink::Options(500U, 250U));
    requireStatus(client.write(0U, {nullptr, 0U}), "empty write");
    requireStatus(client.read(0U, {nullptr, 0U}), "empty read");

    std::array<uint8_t, uartlink::kMaxPayloadSize> bytes = {};
    std::array<uint8_t, uartlink::kMaxPayloadSize> readback = {};
    for (size_t length = 1U; length <= bytes.size(); ++length) {
        for (size_t index = 0U; index < length; ++index) {
            bytes[index] = static_cast<uint8_t>((index + length) * 71U);
        }
        requireStatus(client.write(15U, {bytes.data(), length}), "variable-width write");
        requireStatus(client.read(15U, {readback.data(), length}), "variable-width read");
        require(std::memcmp(bytes.data(), readback.data(), length) == 0,
                "Variable-width echo differs byte for byte.");
    }
    std::printf("Win32 echo passed all 256 byte payload lengths (0 through 255).\n");
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 3 || (std::strcmp(argv[1], "demo") != 0 && std::strcmp(argv[1], "echo") != 0)) {
        std::fprintf(stderr, "Usage: nucleo_win32_bench demo|echo PORT_NUMBER\n");
        return 2;
    }
    try {
        size_t parsed = 0U;
        const unsigned long port = std::stoul(argv[2], &parsed);
        require(parsed == std::strlen(argv[2]) && port > 0UL && port <= 65535UL,
                "Invalid numeric COM suffix.");
        uartlink::Win32SerialPort serial;
        requireStatus(serial.open(static_cast<uint32_t>(port), 250000U), "open bench VCP");
        if (std::strcmp(argv[1], "demo") == 0) {
            verifyDemo(serial);
        } else {
            verifyEcho(serial);
        }
        return 0;
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
        return 1;
    }
}
