#include "win32_timeout_config.hpp"

#include <stdexcept>
#include <iostream>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void testReadModes() {
    const uartlink::Win32TimeoutConfig zero =
        uartlink::makeWin32TimeoutConfig(0U, uartlink::kInfiniteTimeoutMs);
    expect(zero.read_interval == uartlink::kInfiniteTimeoutMs &&
               zero.read_multiplier == 0U && zero.read_constant == 0U,
           "zero read must return buffered bytes immediately");

    const uartlink::Win32TimeoutConfig finite =
        uartlink::makeWin32TimeoutConfig(25U, uartlink::kInfiniteTimeoutMs);
    expect(finite.read_interval == uartlink::kInfiniteTimeoutMs &&
               finite.read_multiplier == uartlink::kInfiniteTimeoutMs &&
               finite.read_constant == 25U,
           "positive read must wait for its first byte");

    const uartlink::Win32TimeoutConfig infinite =
        uartlink::makeWin32TimeoutConfig(
            uartlink::kInfiniteTimeoutMs, uartlink::kInfiniteTimeoutMs);
    expect(infinite.read_interval == 0U && infinite.read_multiplier == 0U &&
               infinite.read_constant == 0U,
           "infinite read must leave native timeout fields clear");
}

void testWriteModes() {
    const uartlink::Win32TimeoutConfig zero =
        uartlink::makeWin32TimeoutConfig(uartlink::kInfiniteTimeoutMs, 0U);
    expect(zero.write_multiplier == 0U && zero.write_constant == 1U,
           "finite zero write must not become an unbounded native write");

    const uartlink::Win32TimeoutConfig finite =
        uartlink::makeWin32TimeoutConfig(uartlink::kInfiniteTimeoutMs, 37U);
    expect(finite.write_multiplier == 0U && finite.write_constant == 37U,
           "positive write timeout mapping changed");

    const uartlink::Win32TimeoutConfig infinite =
        uartlink::makeWin32TimeoutConfig(
            uartlink::kInfiniteTimeoutMs, uartlink::kInfiniteTimeoutMs);
    expect(infinite.write_multiplier == 0U && infinite.write_constant == 0U,
           "infinite write must leave native timeout fields clear");
}

}  // namespace

int main() {
    try {
        testReadModes();
        testWriteModes();
        std::cout << "Win32 timeout configuration tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Win32 timeout test failure: " << error.what() << '\n';
        return 1;
    }
}
