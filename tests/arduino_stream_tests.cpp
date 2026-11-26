#include "uartlink/arduino_stream.hpp"

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void testReadRestoresTimeoutAndBounds() {
    Stream stream;
    stream.input = {1U, 2U, 3U};
    uartlink::ArduinoStream adapter(stream);
    uint8_t guarded[] = {0xA5U, 0U, 0U, 0U, 0x5AU};

    const uartlink::IoResult result = adapter.read(&guarded[1], 3U, 25U);
    expect(result.status == uartlink::IoStatus::ok && result.transferred == 3U,
           "full read should succeed");
    expect(guarded[0] == 0xA5U && guarded[4] == 0x5AU,
           "read must preserve surrounding sentinels");
    expect(guarded[1] == 1U && guarded[2] == 2U && guarded[3] == 3U,
           "read should copy input bytes");
    expect(stream.timeout_ == 100UL && stream.set_timeout_calls == 2U,
           "read should restore the borrowed stream timeout");
}

void testSameTimeoutAndShortRead() {
    Stream stream;
    stream.input = {7U};
    stream.timeout_ = 40UL;
    uartlink::ArduinoStream adapter(stream);
    uint8_t destination[] = {0U, 0xCCU};

    const uartlink::IoResult result = adapter.read(destination, 2U, 40U);
    expect(result.status == uartlink::IoStatus::timeout && result.transferred == 1U,
           "short read should report timeout and its byte count");
    expect(destination[0] == 7U && destination[1] == 0xCCU,
           "short read should not overwrite beyond transferred data");
    expect(stream.timeout_ == 40UL && stream.set_timeout_calls == 0U,
           "equal timeout should not call setTimeout");
}

void testEmptyAndNullReads() {
    Stream stream;
    uartlink::ArduinoStream adapter(stream);
    expect(adapter.read(nullptr, 0U, 20U).status == uartlink::IoStatus::ok,
           "empty read should succeed");
    expect(adapter.read(nullptr, 1U, 20U).status == uartlink::IoStatus::error,
           "null nonempty read should fail");
    expect(stream.set_timeout_calls == 0U,
           "empty and invalid reads must not mutate stream timeout");
}

void testWriteCopyAndBounds() {
    Stream stream;
    stream.maximum_write = 2U;
    uartlink::ArduinoStream adapter(stream);
    const uint8_t guarded[] = {0xE1U, 4U, 5U, 6U, 0x1EU};

    const uartlink::IoResult result = adapter.write(&guarded[1], 3U, 999U);
    expect(result.status == uartlink::IoStatus::ok && result.transferred == 2U,
           "short nonempty write should report accepted bytes");
    expect(stream.output == std::vector<uint8_t>({4U, 5U}),
           "write should copy only the requested source range");
    expect(guarded[0] == 0xE1U && guarded[4] == 0x1EU,
           "write must not modify surrounding sentinels");
    expect(adapter.write(nullptr, 0U, 0U).status == uartlink::IoStatus::ok,
           "empty write should succeed");
    expect(adapter.write(nullptr, 1U, 0U).status == uartlink::IoStatus::error,
           "null nonempty write should fail");
}

}  // namespace

int main() {
    testReadRestoresTimeoutAndBounds();
    testSameTimeoutAndShortRead();
    testEmptyAndNullReads();
    testWriteCopyAndBounds();
    return 0;
}
