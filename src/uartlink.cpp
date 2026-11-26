#include "uartlink/uartlink.hpp"

#include <float.h>
#include <string.h>

namespace uartlink {
namespace {

static_assert(sizeof(Timestamp) == kTimestampSize, "the legacy protocol requires float32");
static_assert(FLT_RADIX == 2 && FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128 &&
                  FLT_MIN_EXP == -125,
              "the legacy protocol requires an IEEE-754 binary32 timestamp");

constexpr size_t kMaximumDiscardedBytes = 1024U;

class BusyGuard final {
public:
    explicit BusyGuard(bool& flag) noexcept : flag_(flag) { flag_ = true; }
    ~BusyGuard() { flag_ = false; }

    BusyGuard(const BusyGuard&) = delete;
    BusyGuard& operator=(const BusyGuard&) = delete;

private:
    bool& flag_;
};

Status mapIoStatus(IoStatus status) noexcept {
    switch (status) {
        case IoStatus::ok:
            return Status::ok;
        case IoStatus::timeout:
            return Status::io_timeout;
        case IoStatus::closed:
            return Status::io_closed;
        case IoStatus::error:
        default:
            return Status::io_error;
    }
}

Status readExact(
    ByteStream& stream,
    uint8_t* destination,
    size_t size,
    uint32_t timeout_ms) noexcept {
    size_t offset = 0U;
    while (offset < size) {
        const size_t remaining = size - offset;
        const IoResult result = stream.read(destination + offset, remaining, timeout_ms);
        if (result.transferred > remaining) {
            return Status::io_error;
        }
        offset += result.transferred;
        if (result.status != IoStatus::ok) {
            return mapIoStatus(result.status);
        }
        if (result.transferred == 0U) {
            return Status::io_timeout;
        }
    }
    return Status::ok;
}

Status writeExact(
    ByteStream& stream,
    const uint8_t* source,
    size_t size,
    uint32_t timeout_ms) noexcept {
    size_t offset = 0U;
    while (offset < size) {
        const size_t remaining = size - offset;
        const IoResult result = stream.write(source + offset, remaining, timeout_ms);
        if (result.transferred > remaining) {
            return Status::io_error;
        }
        offset += result.transferred;
        if (result.status != IoStatus::ok) {
            return mapIoStatus(result.status);
        }
        if (result.transferred == 0U) {
            return Status::io_timeout;
        }
    }
    return Status::ok;
}

Status writeHeader(
    ByteStream& stream,
    const Header& header,
    uint32_t timeout_ms) noexcept {
    EncodedHeader bytes = {{0U, 0U, 0U, 0U}};
    const Status encoded = encodeHeader(header, bytes);
    if (encoded != Status::ok) {
        return encoded;
    }
    return writeExact(stream, bytes.data(), bytes.size(), timeout_ms);
}

Status readHeader(
    ByteStream& stream,
    Header& header,
    uint32_t timeout_ms) noexcept {
    EncodedHeader bytes = {{0U, 0U, 0U, 0U}};
    size_t discarded = 0U;

    while (discarded <= kMaximumDiscardedBytes) {
        const Status marker_status = readExact(stream, bytes.data(), 1U, timeout_ms);
        if (marker_status != Status::ok) {
            return marker_status;
        }
        if (bytes[0] == kFrameMarker) {
            const Status tail_status =
                readExact(stream, bytes.data() + 1U, kHeaderSize - 1U, timeout_ms);
            if (tail_status != Status::ok) {
                return tail_status;
            }
            return decodeHeader(bytes.data(), bytes.size(), header);
        }
        ++discarded;
    }

    return Status::malformed_frame;
}

void encodeTimestamp(Timestamp timestamp, uint8_t* destination) noexcept {
    uint32_t bits = 0U;
    ::memcpy(&bits, &timestamp, sizeof(bits));
    destination[0] = static_cast<uint8_t>(bits & 0xFFU);
    destination[1] = static_cast<uint8_t>((bits >> 8U) & 0xFFU);
    destination[2] = static_cast<uint8_t>((bits >> 16U) & 0xFFU);
    destination[3] = static_cast<uint8_t>((bits >> 24U) & 0xFFU);
}

Timestamp decodeTimestamp(const uint8_t* source) noexcept {
    const uint32_t bits = static_cast<uint32_t>(source[0]) |
                          (static_cast<uint32_t>(source[1]) << 8U) |
                          (static_cast<uint32_t>(source[2]) << 16U) |
                          (static_cast<uint32_t>(source[3]) << 24U);
    Timestamp timestamp = 0.0F;
    ::memcpy(&timestamp, &bits, sizeof(timestamp));
    return timestamp;
}

void encodePayload(
    uint8_t* frame,
    const uint8_t* payload,
    size_t payload_size,
    Timestamp timestamp) noexcept {
    uint8_t* const wire_payload = frame + kPayloadPrefixSize;
    encodeTimestamp(timestamp, frame);
    frame[kTimestampSize] = xorChecksum(payload, payload_size);
    if (payload_size != 0U && payload != wire_payload) {
        ::memcpy(wire_payload, payload, payload_size);
    }
}

Status decodePayload(
    const uint8_t* frame,
    size_t payload_size,
    uint8_t* payload,
    Timestamp& timestamp) noexcept {
    const uint8_t* const wire_payload = frame + kPayloadPrefixSize;
    if (frame[kTimestampSize] != xorChecksum(wire_payload, payload_size)) {
        return Status::checksum_mismatch;
    }
    timestamp = decodeTimestamp(frame);
    if (payload_size != 0U && payload != wire_payload) {
        ::memcpy(payload, wire_payload, payload_size);
    }
    return Status::ok;
}

bool validBuffer(const void* data, size_t size) noexcept {
    return size <= kMaxPayloadSize && (size == 0U || data != nullptr);
}

bool matchingResponse(const Header& response, StreamId stream_id, size_t size) noexcept {
    return response.operation == Operation::response && response.stream_id == stream_id &&
           response.payload_size == size;
}

}  // namespace

const char* statusMessage(Status status) noexcept {
    switch (status) {
        case Status::ok:
            return "success";
        case Status::invalid_argument:
            return "invalid argument";
        case Status::busy:
            return "endpoint is busy";
        case Status::io_timeout:
            return "transport timeout";
        case Status::io_closed:
            return "transport is closed";
        case Status::io_error:
            return "transport error";
        case Status::malformed_frame:
            return "malformed frame";
        case Status::checksum_mismatch:
            return "checksum mismatch";
        case Status::unexpected_response:
            return "unexpected response";
        case Status::unsupported_operation:
            return "unsupported operation";
        case Status::handler_error:
            return "application handler error";
        default:
            return "unknown error";
    }
}

uint8_t xorChecksum(const uint8_t* data, size_t size) noexcept {
    if (data == nullptr && size != 0U) {
        return 0U;
    }
    uint8_t checksum = 0U;
    for (size_t index = 0U; index < size; ++index) {
        checksum ^= data[index];
    }
    return checksum;
}

Status encodeHeader(const Header& header, EncodedHeader& encoded) noexcept {
    const uint8_t operation = static_cast<uint8_t>(header.operation);
    if (header.stream_id > 0x0FU || operation < static_cast<uint8_t>(Operation::read) ||
        operation > static_cast<uint8_t>(Operation::response)) {
        return Status::invalid_argument;
    }

    encoded[0] = kFrameMarker;
    encoded[1] = static_cast<uint8_t>((operation << 4U) | header.stream_id);
    encoded[2] = header.payload_size;
    encoded[3] = static_cast<uint8_t>(encoded[1] ^ encoded[2]);
    return Status::ok;
}

Status decodeHeader(const uint8_t* encoded, size_t size, Header& header) noexcept {
    if (encoded == nullptr || size != kHeaderSize || encoded[0] != kFrameMarker) {
        return Status::malformed_frame;
    }
    if (encoded[3] != static_cast<uint8_t>(encoded[1] ^ encoded[2])) {
        return Status::checksum_mismatch;
    }

    const uint8_t operation = static_cast<uint8_t>(encoded[1] >> 4U);
    if (operation < static_cast<uint8_t>(Operation::read) ||
        operation > static_cast<uint8_t>(Operation::response)) {
        return Status::unsupported_operation;
    }

    header.operation = static_cast<Operation>(operation);
    header.stream_id = static_cast<StreamId>(encoded[1] & 0x0FU);
    header.payload_size = encoded[2];
    return Status::ok;
}

Client::Client(
    ByteStream& transport,
    TimestampSource* timestamp_source,
    Options options) noexcept
    : transport_(transport),
      timestamp_source_(timestamp_source),
      options_(options),
      busy_(false),
      last_received_timestamp_(0.0F) {}

Status Client::write(StreamId stream_id, ConstBuffer payload) noexcept {
    if (stream_id > 0x0FU || !validBuffer(payload.data, payload.size)) {
        return Status::invalid_argument;
    }
    if (busy_) {
        return Status::busy;
    }
    BusyGuard guard(busy_);

    const Header request = {
        Operation::write, stream_id, static_cast<uint8_t>(payload.size)};
    Status status = writeHeader(transport_, request, options_.write_timeout_ms);
    if (status != Status::ok) {
        return status;
    }

    const Timestamp timestamp =
        timestamp_source_ == nullptr ? 0.0F : timestamp_source_->now();
    encodePayload(payload_buffer_, payload.data, payload.size, timestamp);
    status = writeExact(
        transport_,
        payload_buffer_,
        kPayloadPrefixSize + payload.size,
        options_.write_timeout_ms);
    if (status != Status::ok) {
        return status;
    }

    Header response = {Operation::response, 0U, 0U};
    status = readHeader(transport_, response, options_.read_timeout_ms);
    if (status != Status::ok) {
        return status;
    }
    return matchingResponse(response, stream_id, payload.size)
               ? Status::ok
               : Status::unexpected_response;
}

Status Client::read(
    StreamId stream_id,
    MutableBuffer payload,
    Timestamp* timestamp) noexcept {
    if (stream_id > 0x0FU || !validBuffer(payload.data, payload.size)) {
        return Status::invalid_argument;
    }
    if (busy_) {
        return Status::busy;
    }
    BusyGuard guard(busy_);

    const Header request = {
        Operation::read, stream_id, static_cast<uint8_t>(payload.size)};
    Status status = writeHeader(transport_, request, options_.write_timeout_ms);
    if (status != Status::ok) {
        return status;
    }

    status = readExact(
        transport_,
        payload_buffer_,
        kPayloadPrefixSize + payload.size,
        options_.read_timeout_ms);
    if (status != Status::ok) {
        return status;
    }

    Timestamp received_timestamp = 0.0F;
    status = decodePayload(
        payload_buffer_, payload.size, payload.data, received_timestamp);
    if (status != Status::ok) {
        return status;
    }

    const Header response = {
        Operation::response, stream_id, static_cast<uint8_t>(payload.size)};
    status = writeHeader(transport_, response, options_.write_timeout_ms);
    if (status != Status::ok) {
        return status;
    }

    last_received_timestamp_ = received_timestamp;
    if (timestamp != nullptr) {
        *timestamp = received_timestamp;
    }
    return Status::ok;
}

Server::Server(
    ByteStream& transport,
    RequestHandler& handler,
    TimestampSource* timestamp_source,
    Options options) noexcept
    : transport_(transport),
      handler_(handler),
      timestamp_source_(timestamp_source),
      options_(options),
      busy_(false),
      last_received_timestamp_(0.0F) {}

Status Server::serveOne(uint32_t request_timeout_ms) noexcept {
    if (busy_) {
        return Status::busy;
    }
    BusyGuard guard(busy_);

    Header request = {Operation::read, 0U, 0U};
    Status status = readHeader(transport_, request, request_timeout_ms);
    if (status != Status::ok) {
        return status;
    }

    const size_t payload_size = request.payload_size;
    if (request.operation == Operation::read) {
        MutableBuffer payload = {payload_buffer_ + kPayloadPrefixSize, payload_size};
        status = handler_.read(request.stream_id, payload);
        if (status != Status::ok) {
            return status == Status::handler_error ? status : Status::handler_error;
        }

        const Timestamp timestamp =
            timestamp_source_ == nullptr ? 0.0F : timestamp_source_->now();
        encodePayload(payload_buffer_, payload.data, payload.size, timestamp);
        status = writeExact(
            transport_,
            payload_buffer_,
            kPayloadPrefixSize + payload_size,
            options_.write_timeout_ms);
        if (status != Status::ok) {
            return status;
        }

        Header response = {Operation::response, 0U, 0U};
        status = readHeader(transport_, response, options_.read_timeout_ms);
        if (status != Status::ok) {
            return status;
        }
        return matchingResponse(response, request.stream_id, payload_size)
                   ? Status::ok
                   : Status::unexpected_response;
    }

    if (request.operation == Operation::write) {
        status = readExact(
            transport_,
            payload_buffer_,
            kPayloadPrefixSize + payload_size,
            options_.read_timeout_ms);
        if (status != Status::ok) {
            return status;
        }

        Timestamp timestamp = 0.0F;
        // Decode in place; decodePayload skips the copy when both addresses match.
        status = decodePayload(
            payload_buffer_,
            payload_size,
            payload_buffer_ + kPayloadPrefixSize,
            timestamp);
        if (status != Status::ok) {
            return status;
        }
        last_received_timestamp_ = timestamp;

        const ConstBuffer payload = {
            payload_buffer_ + kPayloadPrefixSize, payload_size};
        status = handler_.write(request.stream_id, payload, timestamp);
        if (status != Status::ok) {
            return status == Status::handler_error ? status : Status::handler_error;
        }

        const Header response = {
            Operation::response, request.stream_id, request.payload_size};
        return writeHeader(transport_, response, options_.write_timeout_ms);
    }

    return Status::unsupported_operation;
}

}  // namespace uartlink
