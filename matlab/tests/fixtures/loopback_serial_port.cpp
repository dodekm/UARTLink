#include "win32_serial_port.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <new>

#include "uartlink/protocol.hpp"

namespace uartlink {
namespace {

// The test MEX links this in place of the native transport. The fixture
// consumes the same bytes a serial peer would receive.
class LoopbackPeer {
public:
    IoResult receive(const uint8_t* source, size_t count) noexcept {
        const size_t transferred = std::min({count, kChunkSize, expected_ - received_});
        std::memcpy(incoming_.data() + received_, source, transferred);
        received_ += transferred;
        if (received_ == expected_) {
            received_ = 0U;
            if (!processIncoming()) {
                return {transferred, IoStatus::error};
            }
        }
        return {transferred, IoStatus::ok};
    }

    IoResult send(uint8_t* destination, size_t count) noexcept {
        if (sent_ == ready_) {
            return {0U, IoStatus::timeout};
        }
        const size_t transferred = std::min({count, kChunkSize, ready_ - sent_});
        std::memcpy(destination, outgoing_.data() + sent_, transferred);
        sent_ += transferred;
        return {transferred, IoStatus::ok};
    }

private:
    enum class Phase { request, command, acknowledgement };

    bool processIncoming() noexcept {
        switch (phase_) {
        case Phase::request:
            return processRequest();
        case Phase::command:
            return storeCommand();
        case Phase::acknowledgement: {
            phase_ = Phase::request;
            Header reply{};
            return decodeHeader(incoming_.data(), kHeaderSize, reply) == Status::ok &&
                   reply.operation == Operation::response &&
                   reply.stream_id == request_.stream_id &&
                   reply.payload_size == request_.payload_size;
        }
        }
        return false;
    }

    bool processRequest() noexcept {
        if (decodeHeader(incoming_.data(), kHeaderSize, request_) != Status::ok) {
            return false;
        }
        if (request_.operation == Operation::write) {
            phase_ = Phase::command;
            expected_ = kPayloadPrefixSize + request_.payload_size;
            return true;
        }
        if (request_.operation != Operation::read) {
            return false;
        }
        sent_ = ready_ = 0U;
        if (request_.stream_id == kTimeoutStream) {
            return true;
        }
        if (request_.payload_size != stored_size_) {
            return false;
        }
        // Binary32 little-endian timestamp 2.5 s.
        outgoing_[0] = 0x00U;
        outgoing_[1] = 0x00U;
        outgoing_[2] = 0x20U;
        outgoing_[3] = 0x40U;
        outgoing_[4] = xorChecksum(stored_.data(), stored_size_);
        std::memcpy(outgoing_.data() + kPayloadPrefixSize, stored_.data(), stored_size_);
        ready_ = kPayloadPrefixSize + stored_size_;
        phase_ = Phase::acknowledgement;
        return true;
    }

    bool storeCommand() noexcept {
        phase_ = Phase::request;
        expected_ = kHeaderSize;
        const auto payload = incoming_.data() + kPayloadPrefixSize;
        if (xorChecksum(payload, request_.payload_size) != incoming_[kTimestampSize]) {
            return false;
        }
        stored_size_ = request_.payload_size;
        std::memcpy(stored_.data(), payload, stored_size_);
        EncodedHeader reply{};
        if (encodeHeader(
                {Operation::response, request_.stream_id, request_.payload_size}, reply) !=
            Status::ok) {
            return false;
        }
        std::memcpy(outgoing_.data(), reply.data(), reply.size());
        sent_ = 0U;
        ready_ = reply.size();
        return true;
    }

    static constexpr size_t kChunkSize = 3U;
    static constexpr StreamId kTimeoutStream = 14U;
    std::array<uint8_t, kPayloadPrefixSize + kMaxPayloadSize> incoming_{};
    std::array<uint8_t, kPayloadPrefixSize + kMaxPayloadSize> outgoing_{};
    std::array<uint8_t, kMaxPayloadSize> stored_{};
    Header request_{};
    Phase phase_ = Phase::request;
    size_t expected_ = kHeaderSize;
    size_t received_ = 0U;
    size_t ready_ = 0U;
    size_t sent_ = 0U;
    size_t stored_size_ = 0U;
};

}  // namespace

Win32SerialPort::Win32SerialPort() noexcept
    : handle_(nullptr), read_timeout_ms_(0U), write_timeout_ms_(0U), last_system_error_(0U) {}

Win32SerialPort::~Win32SerialPort() {
    close();
}

Status Win32SerialPort::open(uint32_t port_number, uint32_t baud_rate) noexcept {
    close();
    if ((port_number != 940U && port_number != 941U) || baud_rate != 250000U) {
        last_system_error_ = 2U;
        return Status::io_error;
    }
    handle_ = new (std::nothrow) LoopbackPeer();
    last_system_error_ = isOpen() ? 0U : 8U;
    return isOpen() ? Status::ok : Status::io_error;
}

void Win32SerialPort::close() noexcept {
    delete static_cast<LoopbackPeer*>(handle_);
    handle_ = nullptr;
}

bool Win32SerialPort::isOpen() const noexcept {
    return handle_ != nullptr;
}

IoResult Win32SerialPort::read(uint8_t* destination, size_t requested, uint32_t) noexcept {
    return isOpen() ? static_cast<LoopbackPeer*>(handle_)->send(destination, requested)
                    : IoResult{0U, IoStatus::closed};
}

IoResult Win32SerialPort::write(const uint8_t* source, size_t requested, uint32_t) noexcept {
    return isOpen() ? static_cast<LoopbackPeer*>(handle_)->receive(source, requested)
                    : IoResult{0U, IoStatus::closed};
}

}  // namespace uartlink
