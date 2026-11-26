#ifndef UARTLINK_SERVER_HPP
#define UARTLINK_SERVER_HPP

/**
 * @file server.hpp
 * @brief Synchronous serving endpoint and application request-handler contract.
 */

#include "uartlink/byte_stream.hpp"
#include "uartlink/protocol.hpp"

namespace uartlink {

/**
 * @brief Application-owned dispatch interface for server stream operations.
 * @ingroup uartlink_endpoints
 *
 * A Server invokes the handler synchronously while its busy state is active. The
 * handler must not re-enter the same server, retain either non-owning buffer past
 * the callback, throw, or block indefinitely. Any callback result other than
 * Status::ok is normalized by Server to Status::handler_error because the legacy
 * wire format has no application-error response.
 */
class RequestHandler {
public:
    /** @brief Enables destruction through a RequestHandler pointer or reference. */
    virtual ~RequestHandler() {}

    /**
     * @brief Produces exactly the payload requested by a client read transaction.
     *
     * @param stream_id Requested logical stream in the range `0..15`.
     * @param[out] payload Fixed-size writable range. On success, every byte must
     *        be initialized because the complete range is transmitted.
     * @retval Status::ok Payload was produced successfully.
     * @retval Status::handler_error Stream is unavailable, size is unsupported,
     *         or application data could not be produced.
     * @note Any non-success status is exposed by Server as Status::handler_error.
     */
    virtual Status read(StreamId stream_id, MutableBuffer payload) noexcept = 0;

    /**
     * @brief Consumes a validated client write payload.
     *
     * @param stream_id Destination logical stream in the range `0..15`.
     * @param payload Checksum-validated, non-owning payload bytes. The view is
     *        valid only until this callback returns.
     * @param timestamp Sender-provided wire timestamp. It may be zero, NaN, or
     *        otherwise application-defined; the protocol does not validate it.
     * @retval Status::ok Payload was accepted and may be acknowledged.
     * @retval Status::handler_error Stream is unavailable, size is unsupported,
     *         or the application rejected the data.
     * @note Any non-success status is exposed by Server as Status::handler_error.
     */
    virtual Status write(
        StreamId stream_id,
        ConstBuffer payload,
        Timestamp timestamp) noexcept = 0;
};

/**
 * @brief Synchronous server that processes one complete client transaction.
 * @ingroup uartlink_endpoints
 *
 * Server owns no external resources. The referenced ByteStream, RequestHandler,
 * and optional TimestampSource must outlive it. The class uses a fixed 260-byte
 * staging buffer and performs no dynamic allocation.
 *
 * serveOne() scans for a marker, validates one request header, dispatches it, and
 * completes the corresponding handshake. Invalid input is never passed to the
 * application handler. Since the legacy protocol has no error frame, failed
 * handler calls and malformed requests are returned locally without notifying
 * the peer.
 *
 * @par Thread safety and reentrancy
 * One instance supports one operation at a time and is not internally
 * thread-safe. Callers must serialize access. Reentrant calls return Status::busy.
 */
class Server final {
public:
    /**
     * @brief Constructs a server over an existing transport and handler.
     *
     * @param transport Full-duplex stream used for every transaction. It must
     *        remain valid and must not be concurrently consumed elsewhere.
     * @param handler Synchronous application dispatcher that must outlive the server.
     * @param timestamp_source Optional source for read-response timestamps. Null
     *        selects the backward-compatible timestamp `0.0F`.
     * @param options Timeouts used after a valid request begins: writes use
     *        `write_timeout_ms`; payload and acknowledgement reads use
     *        `read_timeout_ms`.
     */
    Server(
        ByteStream& transport,
        RequestHandler& handler,
        TimestampSource* timestamp_source = nullptr,
        Options options = Options()) noexcept;

    /** @brief Servers are non-copyable because they reference a live session. */
    Server(const Server&) = delete;

    /** @brief Servers are non-assignable because their references are immutable. */
    Server& operator=(const Server&) = delete;

    /**
     * @brief Receives and services exactly one transaction.
     *
     * For a read request, the handler fills the requested bytes, the server sends
     * a timestamp/checksum/payload data phase, and it waits for a matching response
     * header. For a write request, the server validates the data phase, invokes
     * the handler, and sends a response header.
     *
     * @param request_timeout_ms Timeout supplied while scanning for and reading
     *        the initial request header. The remaining transaction uses Options.
     * @retval Status::ok One complete request was processed and acknowledged.
     * @retval Status::busy This server is already processing a request.
     * @retval Status::io_timeout Required transport progress timed out.
     * @retval Status::io_closed Transport is closed.
     * @retval Status::io_error Transport violated its contract or reported an error.
     * @retval Status::malformed_frame Header resynchronization exceeded the
     *         bounded discard limit.
     * @retval Status::checksum_mismatch Header or write-payload XOR is invalid.
     * @retval Status::unsupported_operation Header operation is unknown or is a
     *         response where a new request was required.
     * @retval Status::unexpected_response A read acknowledgement does not match
     *         the stream ID or payload size originally requested.
     * @retval Status::handler_error The application handler rejected the request.
     */
    Status serveOne(uint32_t request_timeout_ms = kInfiniteTimeoutMs) noexcept;

    /**
     * @brief Reports whether this instance is currently servicing a request.
     * @return `true` inside serveOne(), otherwise `false`.
     * @warning This unsynchronized observation is not a cross-thread lock.
     */
    bool busy() const noexcept { return busy_; }

    /**
     * @brief Returns the timestamp from the most recently validated write payload.
     * @return Last validated sender timestamp, initially `0.0F`.
     * @note The value is updated before RequestHandler::write() runs and therefore
     *       also reflects a validated payload subsequently rejected by the handler.
     */
    Timestamp lastReceivedTimestamp() const noexcept { return last_received_timestamp_; }

private:
    ByteStream& transport_;
    RequestHandler& handler_;
    TimestampSource* timestamp_source_;
    Options options_;
    bool busy_;
    Timestamp last_received_timestamp_;
    uint8_t payload_buffer_[kPayloadPrefixSize + kMaxPayloadSize];
};

}  // namespace uartlink

#endif  // UARTLINK_SERVER_HPP
