#include "mex.h"
#include "matrix.h"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>

#include "uartlink/uartlink.hpp"
#include "win32_serial_port.hpp"

namespace {

class MexFailure final : public std::runtime_error {
public:
    MexFailure(const char* identifier, const std::string& message)
        : std::runtime_error(message), identifier_(identifier) {}

    const char* identifier() const noexcept { return identifier_.c_str(); }

private:
    std::string identifier_;
};

[[noreturn]] void fail(const char* identifier, const std::string& message) {
    throw MexFailure(identifier, message);
}

void require(bool condition, const char* identifier, const char* message) {
    if (!condition) {
        fail(identifier, message);
    }
}

double numericScalar(const mxArray* value, const char* name) {
    if (!(value != nullptr && mxIsNumeric(value) && !mxIsComplex(value) &&
          mxGetNumberOfElements(value) == 1U)) {
        fail("uartlink:InvalidArgument", std::string(name) + " must be a real numeric scalar.");
    }
    const double result = mxGetScalar(value);
    if (!std::isfinite(result)) {
        fail("uartlink:InvalidArgument", std::string(name) + " must be finite.");
    }
    return result;
}

uint32_t unsignedScalar(
    const mxArray* value,
    uint32_t minimum,
    uint32_t maximum,
    const char* name) {
    const double scalar = numericScalar(value, name);
    if (!(scalar >= static_cast<double>(minimum) &&
          scalar <= static_cast<double>(maximum) && scalar == std::floor(scalar))) {
        fail("uartlink:InvalidArgument", std::string(name) + " is outside its valid integer range.");
    }
    return static_cast<uint32_t>(scalar);
}

uint64_t sessionToken(const mxArray* value) {
    require(value != nullptr && mxIsUint64(value) && !mxIsComplex(value) &&
                mxGetNumberOfElements(value) == 1U,
            "uartlink:InvalidSession",
            "The session token must be a scalar uint64.");
    const mxUint64* data = mxGetUint64s(value);
    require(data != nullptr && *data != 0U,
            "uartlink:InvalidSession",
            "The session token is invalid or closed.");
    return static_cast<uint64_t>(*data);
}

std::string commandString(const mxArray* value) {
    require(value != nullptr && mxIsChar(value) && mxGetNumberOfElements(value) != 0U,
            "uartlink:InvalidCommand",
            "The first input must be a nonempty character vector command.");
    char* raw = mxArrayToString(value);
    require(raw != nullptr, "uartlink:AllocationFailure", "Could not read the command.");
    const std::string command(raw);
    mxFree(raw);
    return command;
}

struct Connection final {
    explicit Connection(uartlink::Options options) : port(), client(port, nullptr, options) {}

    uartlink::Win32SerialPort port;
    uartlink::Client client;
    std::mutex mutex;
};

using Registry = std::unordered_map<uint64_t, std::unique_ptr<Connection>>;

Registry& registry() {
    static Registry connections;
    return connections;
}

struct TokenState final {
    uint64_t initialToken = 0U;
    uint64_t nextToken = 0U;
    uint64_t step = 0U;
    bool initialized = false;
    bool exhausted = false;
};

TokenState& tokenState() {
    static TokenState state;
    return state;
}

bool initializeTokenSequence(TokenState& state) {
    // Resolve CNG at runtime so this MEX does not need an added bcrypt.lib link.
    HMODULE bcrypt = LoadLibraryExW(L"bcrypt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (bcrypt == nullptr) {
        return false;
    }

    using BCryptGenRandomFunction = decltype(&BCryptGenRandom);
    static_assert(sizeof(BCryptGenRandomFunction) == sizeof(FARPROC),
                  "Windows function-pointer representations must match.");
    const FARPROC resolved = GetProcAddress(bcrypt, "BCryptGenRandom");
    BCryptGenRandomFunction generate = nullptr;
    std::memcpy(&generate, &resolved, sizeof(generate));
    uint64_t randomValues[2] = {0U, 0U};
    bool success = generate != nullptr &&
                   generate(nullptr,
                            reinterpret_cast<unsigned char*>(randomValues),
                            static_cast<ULONG>(sizeof(randomValues)),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
    FreeLibrary(bcrypt);

    if (success) {
        state.initialToken = randomValues[0];
        state.nextToken = randomValues[0];
        // An odd increment gives a full-period permutation modulo 2^64.
        state.step = randomValues[1] | 1U;
    }
    return success;
}

bool& cleanupRegistered() {
    static bool registered = false;
    return registered;
}

void cleanup() {
    registry().clear();
}

Connection& connectionFor(uint64_t token) {
    const Registry::iterator found = registry().find(token);
    if (found == registry().end()) {
        fail("uartlink:InvalidSession", "The session token is stale, forged, or already closed.");
    }
    return *found->second;
}

uint64_t allocateToken() {
    Registry& connections = registry();
    TokenState& state = tokenState();
    if (!state.initialized) {
        if (!initializeTokenSequence(state)) {
            fail("uartlink:InternalError", "Could not initialize the session-token generator.");
        }
        state.initialized = true;
    }

    if (state.exhausted) {
        fail("uartlink:InternalError", "The session-token sequence is exhausted for this MEX load.");
    }

    uint64_t candidate = 0U;
    do {
        candidate = state.nextToken;
        state.nextToken += state.step;
        if (state.nextToken == state.initialToken) {
            state.exhausted = true;
        }
    } while (candidate == 0U && !state.exhausted);

    if (candidate == 0U || connections.find(candidate) != connections.end()) {
        fail("uartlink:InternalError", "The session-token generator could not produce a unique token.");
    }
    return candidate;
}

mxArray* makeToken(uint64_t value) {
    mxArray* output = mxCreateNumericMatrix(1U, 1U, mxUINT64_CLASS, mxREAL);
    require(output != nullptr, "uartlink:AllocationFailure", "Could not allocate a token.");
    mxUint64* data = mxGetUint64s(output);
    if (data == nullptr) {
        mxDestroyArray(output);
        fail("uartlink:AllocationFailure", "Could not access token storage.");
    }
    *data = static_cast<mxUint64>(value);
    return output;
}

[[noreturn]] void failStatus(uartlink::Status status, const Connection* connection = nullptr) {
    std::string message = uartlink::statusMessage(status);
    if (status == uartlink::Status::io_error && connection != nullptr) {
        message += " (Windows error ";
        message += std::to_string(connection->port.lastSystemError());
        message += ")";
    }
    fail("uartlink:TransferFailed", message);
}

void openCommand(int nlhs, mxArray* plhs[], int nrhs, const mxArray* prhs[]) {
    require(nlhs == 1 && (nrhs == 3 || nrhs == 5),
            "uartlink:Arity",
            "open expects port, baud rate, and optional read/write timeouts; it returns one token.");

    const uint32_t port_number = unsignedScalar(prhs[1], 1U, 65535U, "port number");
    const uint32_t baud_rate = unsignedScalar(prhs[2], 1U, UINT32_MAX, "baud rate");
    const uint32_t read_timeout = nrhs == 5
                                      ? unsignedScalar(prhs[3], 0U, UINT32_MAX - 1U, "read timeout")
                                      : uartlink::kDefaultReadTimeoutMs;
    const uint32_t write_timeout = nrhs == 5
                                       ? unsignedScalar(prhs[4], 0U, UINT32_MAX - 1U, "write timeout")
                                       : uartlink::kDefaultWriteTimeoutMs;

    if (!cleanupRegistered()) {
        if (mexAtExit(cleanup) != 0) {
            fail("uartlink:InternalError", "Could not register MEX connection cleanup.");
        }
        cleanupRegistered() = true;
    }

    const uint64_t token = allocateToken();
    mxArray* output = makeToken(token);
    try {
        auto connection = std::make_unique<Connection>(
            uartlink::Options(read_timeout, write_timeout));
        const uartlink::Status status = connection->port.open(port_number, baud_rate);
        if (status != uartlink::Status::ok) {
            failStatus(status, connection.get());
        }
        const auto inserted = registry().emplace(token, std::move(connection));
        require(inserted.second,
                "uartlink:InternalError",
                "The session-token generator produced a duplicate token.");
    } catch (...) {
        mxDestroyArray(output);
        throw;
    }
    mexLock();
    plhs[0] = output;
}

void closeCommand(int nlhs, int nrhs, const mxArray* prhs[]) {
    require(nlhs == 0 && nrhs == 2,
            "uartlink:Arity",
            "close expects exactly one session token and no outputs.");
    const uint64_t token = sessionToken(prhs[1]);
    Registry& connections = registry();
    const Registry::iterator found = connections.find(token);
    require(found != connections.end(),
            "uartlink:InvalidSession",
            "The session token is stale, forged, or already closed.");
    connections.erase(found);
    mexUnlock();
}

void isValidCommand(int nlhs, mxArray* plhs[], int nrhs, const mxArray* prhs[]) {
    require(nlhs == 1 && nrhs == 2,
            "uartlink:Arity",
            "isvalid expects one session token and returns one logical scalar.");
    bool valid = false;
    if (mxIsUint64(prhs[1]) && !mxIsComplex(prhs[1]) &&
        mxGetNumberOfElements(prhs[1]) == 1U) {
        const mxUint64* data = mxGetUint64s(prhs[1]);
        valid = data != nullptr && registry().find(static_cast<uint64_t>(*data)) != registry().end();
    }
    plhs[0] = mxCreateLogicalScalar(valid);
}

void writeCommand(int nlhs, int nrhs, const mxArray* prhs[]) {
    require(nlhs == 0 && nrhs == 4,
            "uartlink:Arity",
            "write expects a session token, stream ID, and single-precision payload.");
    const uint64_t token = sessionToken(prhs[1]);
    const uint32_t stream_id = unsignedScalar(prhs[2], 0U, 15U, "stream ID");
    const mxArray* value = prhs[3];
    require(mxIsSingle(value) && !mxIsComplex(value) && !mxIsSparse(value),
            "uartlink:InvalidPayload",
            "The payload must be a real single-precision array.");
    const size_t elements = static_cast<size_t>(mxGetNumberOfElements(value));
    require(elements <= uartlink::kMaxPayloadSize / sizeof(float),
            "uartlink:PayloadTooLarge",
            "A frame can contain at most 63 single-precision values.");
    const float* data = mxGetSingles(value);
    require(elements == 0U || data != nullptr,
            "uartlink:InvalidPayload",
            "The payload storage is unavailable.");

    Connection& connection = connectionFor(token);
    const uartlink::ConstBuffer payload = {
        reinterpret_cast<const uint8_t*>(data), elements * sizeof(float)};
    std::lock_guard<std::mutex> lock(connection.mutex);
    const uartlink::Status status = connection.client.write(
        static_cast<uartlink::StreamId>(stream_id), payload);
    if (status != uartlink::Status::ok) {
        failStatus(status, &connection);
    }
}

void readCommand(int nlhs, mxArray* plhs[], int nrhs, const mxArray* prhs[]) {
    require((nlhs == 1 || nlhs == 2) && nrhs == 4,
            "uartlink:Arity",
            "read expects a session token, stream ID, and element count; it returns data and optional timestamp.");
    const uint64_t token = sessionToken(prhs[1]);
    const uint32_t stream_id = unsignedScalar(prhs[2], 0U, 15U, "stream ID");
    const uint32_t elements = unsignedScalar(
        prhs[3],
        0U,
        static_cast<uint32_t>(uartlink::kMaxPayloadSize / sizeof(float)),
        "element count");

    // Resolve before creating MATLAB-owned output storage. A stale token should not
    // allocate an array, and the connection remains protected by the MEX lock.
    Connection& connection = connectionFor(token);

    mxArray* values = mxCreateNumericMatrix(elements, 1U, mxSINGLE_CLASS, mxREAL);
    require(values != nullptr, "uartlink:AllocationFailure", "Could not allocate the output data.");
    float* data = mxGetSingles(values);
    if (elements != 0U && data == nullptr) {
        mxDestroyArray(values);
        fail("uartlink:AllocationFailure", "Could not access the output data.");
    }

    uartlink::Timestamp timestamp = 0.0F;
    const uartlink::MutableBuffer payload = {
        reinterpret_cast<uint8_t*>(data), static_cast<size_t>(elements) * sizeof(float)};
    uartlink::Status status = uartlink::Status::ok;
    {
        std::lock_guard<std::mutex> lock(connection.mutex);
        status = connection.client.read(
            static_cast<uartlink::StreamId>(stream_id), payload, &timestamp);
    }
    if (status != uartlink::Status::ok) {
        mxDestroyArray(values);
        failStatus(status, &connection);
    }

    plhs[0] = values;
    if (nlhs == 2) {
        plhs[1] = mxCreateDoubleScalar(static_cast<double>(timestamp));
    }
}

void dispatch(int nlhs, mxArray* plhs[], int nrhs, const mxArray* prhs[]) {
    require(nrhs >= 1, "uartlink:Arity", "A command is required.");
    const std::string command = commandString(prhs[0]);
    if (command == "open") {
        openCommand(nlhs, plhs, nrhs, prhs);
    } else if (command == "close") {
        closeCommand(nlhs, nrhs, prhs);
    } else if (command == "isvalid") {
        isValidCommand(nlhs, plhs, nrhs, prhs);
    } else if (command == "write") {
        writeCommand(nlhs, nrhs, prhs);
    } else if (command == "read") {
        readCommand(nlhs, plhs, nrhs, prhs);
    } else {
        fail("uartlink:InvalidCommand", "Unknown command: " + command);
    }
}

}  // namespace

void mexFunction(int nlhs, mxArray* plhs[], int nrhs, const mxArray* prhs[]) {
    char error_id[128] = "";
    char error_message[1024] = "";
    try {
        dispatch(nlhs, plhs, nrhs, prhs);
    } catch (const MexFailure& error) {
        std::snprintf(error_id, sizeof(error_id), "%s", error.identifier());
        std::snprintf(error_message, sizeof(error_message), "%s", error.what());
    } catch (const std::bad_alloc&) {
        std::snprintf(error_id, sizeof(error_id), "%s", "uartlink:AllocationFailure");
        std::snprintf(error_message, sizeof(error_message), "%s", "Memory allocation failed.");
    } catch (const std::exception& error) {
        std::snprintf(error_id, sizeof(error_id), "%s", "uartlink:InternalError");
        std::snprintf(error_message, sizeof(error_message), "%s", error.what());
    } catch (...) {
        std::snprintf(error_id, sizeof(error_id), "%s", "uartlink:InternalError");
        std::snprintf(error_message, sizeof(error_message), "%s", "An unknown native error occurred.");
    }
    if (error_id[0] != '\0') {
        mexErrMsgIdAndTxt(error_id, "%s", error_message);
    }
}
