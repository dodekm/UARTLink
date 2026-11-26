#ifndef UARTLINK_TEST_ARDUINO_H
#define UARTLINK_TEST_ARDUINO_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

class Stream {
public:
    unsigned long getTimeout() const { return timeout_; }

    void setTimeout(unsigned long timeout) {
        timeout_ = timeout;
        ++set_timeout_calls;
    }

    size_t readBytes(char* destination, size_t requested) {
        const size_t available = input.size() - input_offset;
        const size_t count = std::min(requested, std::min(available, maximum_read));
        if (count != 0U) {
            std::memcpy(destination, input.data() + input_offset, count);
            input_offset += count;
        }
        return count;
    }

    size_t write(const uint8_t* source, size_t requested) {
        const size_t count = std::min(requested, maximum_write);
        output.insert(output.end(), source, source + count);
        return count;
    }

    unsigned long timeout_ = 100UL;
    size_t set_timeout_calls = 0U;
    size_t maximum_read = static_cast<size_t>(-1);
    size_t maximum_write = static_cast<size_t>(-1);
    std::vector<uint8_t> input;
    size_t input_offset = 0U;
    std::vector<uint8_t> output;
};

inline unsigned long millis() { return 0UL; }

#endif
