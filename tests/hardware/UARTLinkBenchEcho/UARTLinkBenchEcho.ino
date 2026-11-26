#include <Arduino.h>
#include <string.h>
#include <UartLink.h>

namespace {

// The bench fixture exposes one zero-length stream and one byte echo stream.
// It does not control any peripherals other than the UART.
class EchoStreams final : public uartlink::RequestHandler {
public:
    uartlink::Status read(uartlink::StreamId id,
                          uartlink::MutableBuffer payload) noexcept override {
        if (id == 0U && payload.size == 0U) {
            return uartlink::Status::ok;
        }
        if (id != 15U || payload.size != size_) {
            return uartlink::Status::handler_error;
        }
        ::memcpy(payload.data, bytes_, size_);
        return uartlink::Status::ok;
    }

    uartlink::Status write(uartlink::StreamId id, uartlink::ConstBuffer payload,
                           uartlink::Timestamp) noexcept override {
        if (id == 0U && payload.size == 0U) {
            return uartlink::Status::ok;
        }
        if (id != 15U) {
            return uartlink::Status::handler_error;
        }
        size_ = payload.size;
        ::memcpy(bytes_, payload.data, size_);
        return uartlink::Status::ok;
    }

private:
    uint8_t bytes_[uartlink::kMaxPayloadSize] = {};
    size_t size_ = 0U;
};

uartlink::ArduinoStream transport(Serial);
uartlink::ArduinoClock clock_source;
EchoStreams streams;
uartlink::Server server(transport, streams, &clock_source, uartlink::Options(250U, 250U));

}  // namespace

void setup() {
    Serial.begin(250000UL);
}

void loop() {
    (void)server.serveOne(20U);
}
