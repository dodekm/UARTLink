#include <Arduino.h>
#include <string.h>
#include <UartLink.h>

/*
 * UARTLink server example
 * -----------------------
 *
 * The server exposes application data as numbered logical streams. A client
 * can either write a complete payload to a stream or request a payload of a
 * known size from it. ApplicationStreams below maps those protocol requests
 * to ordinary application state.
 *
 * This sketch defines four streams, all carrying one IEEE-754 float. Payload
 * types are an application-level agreement; the protocol transports raw bytes.
 *
 *   Stream 1, write: update the simulated process setpoint.
 *   Stream 1, read:  read the changing simulated measurement.
 *   Stream 2, read:  read back the current setpoint.
 *   Stream 3, read:  read the sender timestamp from the last Stream 1 write.
 *   Stream 4, read:  read the number of accepted Stream 1 writes.
 *
 * Stream 1 intentionally matches examples/MATLAB/UARTLinkDemo.m:
 *
 *   link.write(1, single(2.5));
 *   measurement = link.read(1, 1);
 *   setpoint = link.read(2, 1);
 *   lastSenderTimestamp = link.read(3, 1);
 *   acceptedWriteCount = link.read(4, 1);
 *
 * Every successful read also has a server-generated timestamp. MATLAB returns
 * it as the second output, for example: [measurement, serverTime] = link.read(1, 1).
 *
 * UARTLink is a binary protocol. Never use Serial.print() on the same UART:
 * text output would be indistinguishable from protocol bytes and would corrupt
 * the connection. Use a debugger, an LED, or a separate UART for diagnostics.
 */

namespace {

constexpr unsigned long kBaudRate = 250000UL;

constexpr uartlink::StreamId kMeasurementAndSetpointStream = 1U;
constexpr uartlink::StreamId kSetpointReadbackStream = 2U;
constexpr uartlink::StreamId kLastSenderTimestampStream = 3U;
constexpr uartlink::StreamId kAcceptedWriteCountStream = 4U;

// serveOne() returns after this interval when no request is waiting. This keeps
// loop() responsive so the application can continue doing background work.
constexpr uint32_t kRequestPollTimeoutMs = 20U;

// These bounds apply to the individual reads and writes within a transaction.
constexpr uint32_t kReadTimeoutMs = 250U;
constexpr uint32_t kWriteTimeoutMs = 250U;

// Application validation is separate from frame validation. These bounds also
// reject NaN and infinities because neither value satisfies both comparisons.
constexpr float kMinimumSetpoint = -1000.0F;
constexpr float kMaximumSetpoint = 1000.0F;

class ApplicationStreams final : public uartlink::RequestHandler {
public:
    // This represents unrelated application work that continues while the
    // protocol server is idle. Replace it with real sensor/control code.
    void update(const uint32_t now_ms) noexcept {
        constexpr uint32_t kRampPeriodMs = 2000U;
        const float phase = static_cast<float>(now_ms % kRampPeriodMs) /
                            static_cast<float>(kRampPeriodMs);
        measurement_ = setpoint_ + phase;
    }

    uartlink::Status read(
        const uartlink::StreamId stream_id,
        const uartlink::MutableBuffer payload) noexcept override {
        // A stream has an application-defined payload type. Validate the size
        // before touching the caller's buffer.
        if (payload.size != sizeof(float)) {
            return uartlink::Status::handler_error;
        }

        float value = 0.0F;
        switch (stream_id) {
        case kMeasurementAndSetpointStream:
            value = measurement_;
            break;

        case kSetpointReadbackStream:
            value = setpoint_;
            break;

        case kLastSenderTimestampStream:
            value = last_sender_timestamp_;
            break;

        case kAcceptedWriteCountStream:
            value = static_cast<float>(received_command_count_);
            break;

        default:
            // Reject unknown streams instead of returning uninitialized data.
            return uartlink::Status::handler_error;
        }

        // memcpy is alignment-safe and does not violate C++ aliasing rules.
        ::memcpy(payload.data, &value, sizeof(value));
        return uartlink::Status::ok;
    }

    uartlink::Status write(
        const uartlink::StreamId stream_id,
        const uartlink::ConstBuffer payload,
        const uartlink::Timestamp sender_timestamp) noexcept override {
        // Only Stream 1 is writable, and it accepts exactly one float.
        if (stream_id != kMeasurementAndSetpointStream ||
            payload.size != sizeof(float)) {
            return uartlink::Status::handler_error;
        }

        float requested_setpoint = 0.0F;
        ::memcpy(&requested_setpoint, payload.data, sizeof(requested_setpoint));
        if (!(requested_setpoint >= kMinimumSetpoint &&
              requested_setpoint <= kMaximumSetpoint)) {
            return uartlink::Status::handler_error;
        }

        setpoint_ = requested_setpoint;
        last_sender_timestamp_ = sender_timestamp;
        if (received_command_count_ != UINT32_MAX) {
            ++received_command_count_;
        }
        return uartlink::Status::ok;
    }

private:
    float setpoint_ = 0.0F;
    float measurement_ = 0.0F;
    uartlink::Timestamp last_sender_timestamp_ = 0.0F;
    uint32_t received_command_count_ = 0U;
};

void setErrorIndicator(const bool active) noexcept {
#if defined(LED_BUILTIN)
    digitalWrite(LED_BUILTIN, active ? HIGH : LOW);
#else
    (void)active;
#endif
}

// Any Arduino Stream can be adapted here; use Serial1 on boards where a
// dedicated hardware UART should carry the protocol.
uartlink::ArduinoStream serial_transport(Serial);
uartlink::ArduinoClock timestamp_source;
ApplicationStreams application_streams;

const uartlink::Options protocol_options(kReadTimeoutMs, kWriteTimeoutMs);
uartlink::Server server(
    serial_transport,
    application_streams,
    &timestamp_source,
    protocol_options);

// These variables are useful watch expressions during debugger sessions.
uartlink::Status last_server_status = uartlink::Status::ok;
uint32_t protocol_error_count = 0U;

}  // namespace

void setup() {
#if defined(LED_BUILTIN)
    pinMode(LED_BUILTIN, OUTPUT);
#endif
    setErrorIndicator(false);

    Serial.begin(kBaudRate);
}

void loop() {
    application_streams.update(millis());

    // Process at most one request. The server owns framing, validation,
    // acknowledgements, and wire-metadata encoding. Application payload bytes
    // remain opaque; the handler owns their type and meaning.
    const uartlink::Status status = server.serveOne(kRequestPollTimeoutMs);

    // A poll timeout only means that no client request arrived. It is expected
    // during idle periods and must not be counted as a protocol failure.
    if (status == uartlink::Status::io_timeout) {
        return;
    }

    last_server_status = status;
    if (status == uartlink::Status::ok) {
        setErrorIndicator(false);
        return;
    }

    ++protocol_error_count;
    setErrorIndicator(true);

    // The next call resumes frame scanning, so malformed or unsupported
    // requests do not permanently stop the server.
}
