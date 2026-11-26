#include "uartlink/uartlink.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void expectBytes(
    const std::vector<uint8_t>& actual,
    const std::vector<uint8_t>& expected,
    const char* message) {
    if (actual != expected) {
        throw std::runtime_error(message);
    }
}

class ScriptedStream final : public uartlink::ByteStream {
public:
    explicit ScriptedStream(
        const std::vector<uint8_t>& input = std::vector<uint8_t>(),
        size_t maximum_chunk = static_cast<size_t>(-1),
        uartlink::IoStatus read_status = uartlink::IoStatus::ok,
        uartlink::IoStatus write_status = uartlink::IoStatus::ok,
        bool zero_progress = false,
        size_t write_limit = static_cast<size_t>(-1))
        : input_(input), input_offset_(0U), maximum_chunk_(maximum_chunk), output_(),
          read_status_(read_status), write_status_(write_status), zero_progress_(zero_progress),
          write_limit_(write_limit) {}

    uartlink::IoResult read(
        uint8_t* destination,
        size_t requested,
        uint32_t /* timeout_ms */) noexcept override {
        if (zero_progress_) {
            return uartlink::IoResult(0U, read_status_);
        }
        if (input_offset_ == input_.size()) {
            return uartlink::IoResult(0U, uartlink::IoStatus::timeout);
        }
        const size_t available = input_.size() - input_offset_;
        const size_t count = std::min(requested, std::min(available, maximum_chunk_));
        std::memcpy(destination, input_.data() + input_offset_, count);
        input_offset_ += count;
        return uartlink::IoResult(count, read_status_);
    }

    uartlink::IoResult write(
        const uint8_t* source,
        size_t requested,
        uint32_t /* timeout_ms */) noexcept override {
        if (zero_progress_) {
            return uartlink::IoResult(0U, write_status_);
        }
        if (output_.size() == write_limit_) {
            return uartlink::IoResult(0U, uartlink::IoStatus::error);
        }
        const size_t count = std::min({requested, maximum_chunk_, write_limit_ - output_.size()});
        output_.insert(output_.end(), source, source + count);
        return uartlink::IoResult(count, write_status_);
    }

    const std::vector<uint8_t>& output() const { return output_; }

private:
    std::vector<uint8_t> input_;
    size_t input_offset_;
    size_t maximum_chunk_;
    std::vector<uint8_t> output_;
    uartlink::IoStatus read_status_;
    uartlink::IoStatus write_status_;
    bool zero_progress_;
    size_t write_limit_;
};

class FixedClock final : public uartlink::TimestampSource {
public:
    explicit FixedClock(float value) : value_(value) {}
    float now() noexcept override { return value_; }

private:
    float value_;
};

class TestHandler final : public uartlink::RequestHandler {
public:
    TestHandler() : read_data(), written_data(), written_id(0U), written_timestamp(0.0F),
                    read_status(uartlink::Status::ok), write_status(uartlink::Status::ok) {}

    uartlink::Status read(
        uartlink::StreamId stream_id,
        uartlink::MutableBuffer payload) noexcept override {
        if (stream_id != 4U || payload.size != read_data.size()) {
            return uartlink::Status::handler_error;
        }
        if (read_status != uartlink::Status::ok) return read_status;
        std::copy(read_data.begin(), read_data.end(), payload.data);
        return uartlink::Status::ok;
    }

    uartlink::Status write(
        uartlink::StreamId stream_id,
        uartlink::ConstBuffer payload,
        uartlink::Timestamp timestamp) noexcept override {
        written_id = stream_id;
        written_timestamp = timestamp;
        written_data.assign(payload.data, payload.data + payload.size);
        return write_status;
    }

    std::vector<uint8_t> read_data;
    std::vector<uint8_t> written_data;
    uartlink::StreamId written_id;
    float written_timestamp;
    uartlink::Status read_status;
    uartlink::Status write_status;
};

void testNoProgressAndPartialIoStatuses() {
    const uint8_t payload_byte = 0x42U;
    {
        ScriptedStream stream({}, static_cast<size_t>(-1), uartlink::IoStatus::ok,
                              uartlink::IoStatus::ok, true);
        uartlink::Client client(stream);
        expect(client.write(1U, {&payload_byte, 1U}) == uartlink::Status::io_timeout,
               "zero-progress successful write did not terminate as timeout");
    }
    {
        ScriptedStream stream({0x24U}, 1U, uartlink::IoStatus::closed);
        uartlink::Client client(stream);
        uint8_t destination = 0U;
        expect(client.read(1U, {&destination, 1U}) == uartlink::Status::io_closed,
               "partial read did not preserve closed status");
    }
    {
        ScriptedStream stream({}, 2U, uartlink::IoStatus::ok, uartlink::IoStatus::error);
        uartlink::Client client(stream);
        expect(client.write(1U, {&payload_byte, 1U}) == uartlink::Status::io_error,
               "partial write did not preserve transport error");
    }
}

void testEmptyAndMaximumPayload() {
    const std::vector<uint8_t> empty_response = {0x24U, 0x30U, 0x00U, 0x30U};
    ScriptedStream empty_stream(empty_response);
    uartlink::Client empty_client(empty_stream);
    expect(empty_client.write(0U, {nullptr, 0U}) == uartlink::Status::ok,
           "empty payload exchange failed");

    std::vector<uint8_t> payload(255U, 0xA5U);
    const std::vector<uint8_t> response = {0x24U, 0x3FU, 0xFFU, 0xC0U};
    ScriptedStream stream(response, 7U);
    uartlink::Client client(stream);
    expect(client.write(15U, {payload.data(), payload.size()}) == uartlink::Status::ok,
           "maximum-size payload exchange failed");
    expect(stream.output().size() == uartlink::kHeaderSize + uartlink::kPayloadPrefixSize + 255U,
           "maximum-size payload frame has the wrong length");
}

void testResponseMismatchHandlerErrorAndDiscardBound() {
    ScriptedStream mismatch({0x24U, 0x31U, 0x00U, 0x31U});
    uartlink::Client client(mismatch);
    expect(client.write(0U, {nullptr, 0U}) == uartlink::Status::unexpected_response,
           "response stream mismatch was not reported");

    TestHandler handler;
    handler.read_data = {0x11U};
    handler.read_status = uartlink::Status::handler_error;
    ScriptedStream request({0x24U, 0x14U, 0x01U, 0x15U});
    uartlink::Server server(request, handler);
    expect(server.serveOne() == uartlink::Status::handler_error,
           "handler error was not propagated");

    ScriptedStream noise(std::vector<uint8_t>(1025U, 0x00U));
    uartlink::Server noisy_server(noise, handler);
    expect(noisy_server.serveOne() == uartlink::Status::malformed_frame,
           "header parser exceeded its documented discard bound");
}

void testHeaderGoldenBytes() {
    uartlink::EncodedHeader encoded = {{0U, 0U, 0U, 0U}};
    const uartlink::Header source = {uartlink::Operation::write, 5U, 3U};
    expect(uartlink::encodeHeader(source, encoded) == uartlink::Status::ok,
           "header encoding failed");
    expect(encoded == uartlink::EncodedHeader({{0x24U, 0x25U, 0x03U, 0x26U}}),
           "header bytes changed from the legacy protocol");

    uartlink::Header decoded = {uartlink::Operation::read, 0U, 0U};
    expect(uartlink::decodeHeader(encoded.data(), encoded.size(), decoded) ==
               uartlink::Status::ok,
           "header decoding failed");
    expect(decoded.operation == source.operation && decoded.stream_id == source.stream_id &&
               decoded.payload_size == source.payload_size,
           "decoded metadata differs");

    encoded[3] ^= 1U;
    expect(uartlink::decodeHeader(encoded.data(), encoded.size(), decoded) ==
               uartlink::Status::checksum_mismatch,
           "bad header checksum was accepted");
}

void testHeaderRoundTripAcrossWireDomain() {
    for (unsigned operation = 1U; operation <= 3U; ++operation) {
        for (unsigned stream = 0U; stream <= 15U; ++stream) {
            for (unsigned length = 0U; length <= uartlink::kMaxPayloadSize; ++length) {
                const uartlink::Header header = {
                    static_cast<uartlink::Operation>(operation),
                    static_cast<uartlink::StreamId>(stream),
                    static_cast<uint8_t>(length)};
                const auto metadata = static_cast<uint8_t>((operation << 4U) | stream);
                uartlink::EncodedHeader encoded{};
                expect(uartlink::encodeHeader(header, encoded) == uartlink::Status::ok,
                       "valid header failed to encode");
                expect(encoded[0] == 0x24U && encoded[1] == metadata && encoded[2] == length &&
                           encoded[3] == static_cast<uint8_t>(metadata ^ length),
                       "valid header wire encoding differs");
                uartlink::Header decoded{};
                expect(uartlink::decodeHeader(encoded.data(), encoded.size(), decoded) ==
                           uartlink::Status::ok &&
                           decoded.operation == header.operation &&
                           decoded.stream_id == header.stream_id &&
                           decoded.payload_size == header.payload_size,
                       "valid header failed to round-trip");
            }
        }
    }
}

void testClientWriteGoldenBytesAndPartialIo() {
    const std::vector<uint8_t> response = {0x24U, 0x35U, 0x03U, 0x36U};
    ScriptedStream stream(response, 1U);
    FixedClock clock(1.5F);
    uartlink::Client client(stream, &clock);
    const uint8_t payload_bytes[] = {0x01U, 0x02U, 0x03U};
    const uartlink::ConstBuffer payload = {payload_bytes, sizeof(payload_bytes)};
    expect(client.write(5U, payload) == uartlink::Status::ok, "client write failed");

    const std::vector<uint8_t> expected = {
        0x24U, 0x25U, 0x03U, 0x26U,
        0x00U, 0x00U, 0xC0U, 0x3FU, 0x00U,
        0x01U, 0x02U, 0x03U};
    expectBytes(stream.output(), expected, "client write wire bytes changed");
}

void testClientReadGoldenBytes() {
    const std::vector<uint8_t> input = {
        0x00U, 0x00U, 0x10U, 0x40U, 0x04U,
        0x10U, 0x20U, 0x30U, 0x04U};
    ScriptedStream stream(input, 2U);
    uartlink::Client client(stream);
    uint8_t received[4] = {};
    float timestamp = 0.0F;
    const uartlink::MutableBuffer payload = {received, sizeof(received)};
    expect(client.read(7U, payload, &timestamp) == uartlink::Status::ok,
           "client read failed");
    expect(std::memcmp(received, input.data() + uartlink::kPayloadPrefixSize, 4U) == 0,
           "client payload differs");
    expect(std::fabs(timestamp - 2.25F) < 0.0001F, "client timestamp differs");

    const std::vector<uint8_t> expected = {
        0x24U, 0x17U, 0x04U, 0x13U,
        0x24U, 0x37U, 0x04U, 0x33U};
    expectBytes(stream.output(), expected, "client read handshake changed");
}

void testClientRejectsCorruptedPayload() {
    const std::vector<uint8_t> input = {
        0x00U, 0x00U, 0x00U, 0x00U, 0xFFU,
        0x10U, 0x20U};
    ScriptedStream stream(input);
    uartlink::Client client(stream);
    uint8_t received[2] = {0xAAU, 0xAAU};
    const uartlink::MutableBuffer payload = {received, sizeof(received)};
    expect(client.read(1U, payload) == uartlink::Status::checksum_mismatch,
           "corrupted payload was accepted");
    expect(received[0] == 0xAAU && received[1] == 0xAAU,
           "corrupted payload modified the caller buffer");
    expect(stream.output().size() == uartlink::kHeaderSize,
           "client acknowledged a corrupted payload");
}

void testClientAcknowledgementFailure() {
    ScriptedStream stream(
        {0x00U, 0x00U, 0xA0U, 0x3FU, 0x9AU, 0xAAU, 0x30U},
        2U, uartlink::IoStatus::ok, uartlink::IoStatus::ok, false, uartlink::kHeaderSize);
    uartlink::Client client(stream);
    uint8_t payload[2] = {};
    uartlink::Timestamp timestamp = -99.0F;
    expect(client.read(1U, {payload, sizeof(payload)}, &timestamp) == uartlink::Status::io_error,
           "acknowledgement failure was not reported");
    expect(payload[0] == 0xAAU && payload[1] == 0x30U,
           "validated payload unavailable after acknowledgement failure");
    expect(timestamp == -99.0F && client.lastReceivedTimestamp() == 0.0F && !client.busy(),
           "acknowledgement failure changed the successful-read state");
}

void testServerWrite() {
    const std::vector<uint8_t> input = {
        0x24U, 0x29U, 0x02U, 0x2BU,
        0x00U, 0x00U, 0x60U, 0x40U, 0x30U,
        0x10U, 0x20U};
    ScriptedStream stream(input, 2U);
    TestHandler handler;
    uartlink::Server server(stream, handler);
    expect(server.serveOne() == uartlink::Status::ok, "server write request failed");
    expect(handler.written_id == 9U, "server passed the wrong stream ID");
    expectBytes(handler.written_data, {0x10U, 0x20U}, "server passed the wrong payload");
    expect(std::fabs(handler.written_timestamp - 3.5F) < 0.0001F,
           "server passed the wrong timestamp");
    expectBytes(stream.output(), {0x24U, 0x39U, 0x02U, 0x3BU},
                "server response header changed");
}

void testServerRead() {
    const std::vector<uint8_t> input = {
        0x24U, 0x14U, 0x03U, 0x17U,
        0x24U, 0x34U, 0x03U, 0x37U};
    ScriptedStream stream(input, 1U);
    TestHandler handler;
    handler.read_data = {0xA0U, 0xB0U, 0xC0U};
    FixedClock clock(1.0F);
    uartlink::Server server(stream, handler, &clock);
    expect(server.serveOne() == uartlink::Status::ok, "server read request failed");
    expectBytes(
        stream.output(),
        {0x00U, 0x00U, 0x80U, 0x3FU, 0xD0U, 0xA0U, 0xB0U, 0xC0U},
        "server read payload changed");
}

void testServerReadMaximumAfterNoise() {
    constexpr uint8_t payload_size = 255U;
    std::vector<uint8_t> input(1024U, 0x00U);
    input.insert(input.end(), {0x24U, 0x14U, payload_size, 0xEBU,
                               0x24U, 0x34U, payload_size, 0xCBU});

    TestHandler handler;
    for (size_t index = 0U; index < payload_size; ++index) {
        handler.read_data.push_back(static_cast<uint8_t>(index));
    }
    ScriptedStream transport(input, 7U);
    FixedClock clock(-1.0F);
    uartlink::Server server(transport, handler, &clock);
    expect(server.serveOne() == uartlink::Status::ok,
           "server did not accept a maximum read request after 1024 noise bytes");

    std::vector<uint8_t> wire{0x00U, 0x00U, 0x80U, 0xBFU, 0xFFU};
    wire.insert(wire.end(), handler.read_data.begin(), handler.read_data.end());
    expectBytes(transport.output(), wire, "maximum sensor frame wire bytes changed");
}

void testArgumentValidation() {
    ScriptedStream stream;
    uartlink::Client client(stream);
    const uint8_t byte = 0U;
    expect(client.write(16U, {&byte, 1U}) == uartlink::Status::invalid_argument,
           "out-of-range stream ID was truncated");
    expect(client.write(0U, {nullptr, 1U}) == uartlink::Status::invalid_argument,
           "null payload was accepted");
}

void runAllTests() {
    testHeaderGoldenBytes();
    testHeaderRoundTripAcrossWireDomain();
    testClientWriteGoldenBytesAndPartialIo();
    testClientReadGoldenBytes();
    testClientRejectsCorruptedPayload();
    testClientAcknowledgementFailure();
    testServerWrite();
    testServerRead();
    testServerReadMaximumAfterNoise();
    testArgumentValidation();
    testNoProgressAndPartialIoStatuses();
    testEmptyAndMaximumPayload();
    testResponseMismatchHandlerErrorAndDiscardBound();
}

}  // namespace

#if defined(MATLAB_MEX_FILE)
#include "mex.h"

void mexFunction(int nlhs, mxArray* plhs[], int nrhs, const mxArray*[]) {
    if (nrhs != 0 || nlhs > 1) {
        mexErrMsgIdAndTxt("uartlink:TestArity", "The test runner accepts no inputs.");
    }
    try {
        runAllTests();
        if (nlhs == 1) {
            plhs[0] = mxCreateLogicalScalar(true);
        }
    } catch (const std::exception& error) {
        mexErrMsgIdAndTxt("uartlink:TestFailure", "%s", error.what());
    }
}
#else
#include <iostream>

int main() {
    try {
        runAllTests();
        std::cout << "All UARTLink tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "UARTLink test failure: " << error.what() << '\n';
        return 1;
    }
}
#endif
