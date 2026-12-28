// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_http.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <array>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#elif defined(__linux__) && !defined(__ANDROID__)
#include <dlfcn.h>
#endif

namespace lambo::http {
namespace {
// Achievement data and badges are far smaller. The cap bounds a bad response.
constexpr std::size_t max_body = 16 * 1024 * 1024;
constexpr int connect_timeout_seconds = 10;
constexpr int total_timeout_seconds = 30;

bool success(int status) { return status >= 200 && status < 300; }

// False ends the transfer. The sink never sees the body of an error reply.
bool accept(const Request& request, Response& response, int status, const char* data, std::size_t size) {
    if (request.stopped && request.stopped()) return false;
    if (request.sink) return success(status) && request.sink(data, size);
    if (size > max_body - response.body.size()) return false;
    response.body.append(data, size);
    return true;
}
}

#if defined(_WIN32)
namespace {
class Handle {
public:
    explicit Handle(HINTERNET value) : value(value) {}
    ~Handle() { if (value) WinHttpCloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    operator HINTERNET() const { return value; }
private:
    HINTERNET value;
};

std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring wide(std::size_t(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), size);
    return wide;
}

Response failed(const char* step, DWORD error = GetLastError()) {
    return {0, {}, std::string(step) + " failed (Windows error " + std::to_string(error) + ")"};
}

// One asynchronous request. A blocking WinHTTP call cannot be interrupted
// safely, so each step starts the call and waits for it here. WinHTTP may use
// this until the request handle reports that it is closing, which can be after
// perform() has returned; it therefore holds its own reference.
struct Transfer {
    std::mutex mutex;
    std::condition_variable changed;
    bool finished = false;
    DWORD error = 0;
    DWORD count = 0;
    std::string post_data;
    std::array<char, 16 * 1024> buffer{};

    void finish(DWORD result, DWORD bytes = 0) {
        const std::lock_guard lock(mutex);
        finished = true;
        error = result;
        count = bytes;
        changed.notify_one();
    }

    // Call after a step has started. Returns the Windows error, or 0.
    DWORD wait(const std::function<bool()>& stopped) {
        std::unique_lock lock(mutex);
        while (!finished) {
            changed.wait_for(lock, std::chrono::milliseconds(50));
            if (!finished && stopped && stopped()) return ERROR_WINHTTP_OPERATION_CANCELLED;
        }
        finished = false;
        return error;
    }
};

void CALLBACK on_status(HINTERNET, DWORD_PTR context, DWORD status, void* data, DWORD size) {
    auto* owner = reinterpret_cast<std::shared_ptr<Transfer>*>(context);
    if (!owner) return;
    switch (status) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: (*owner)->finish(0); break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: (*owner)->finish(0, size); break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        (*owner)->finish(static_cast<WINHTTP_ASYNC_RESULT*>(data)->dwError);
        break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: delete owner; break;
    }
}
}

bool available() { return true; }

Response perform(const Request& request) {
    const std::wstring url = widen(request.url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), DWORD(url.size()), 0, &parts)) return failed("Reading the address");
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.dwExtraInfoLength) path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);

    const Handle session(WinHttpOpen(widen(request.user_agent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC));
    if (!session) return failed("Starting the connection");
    WinHttpSetTimeouts(session, connect_timeout_seconds * 1000, connect_timeout_seconds * 1000,
                       total_timeout_seconds * 1000, total_timeout_seconds * 1000);
    const Handle connection(WinHttpConnect(session, host.c_str(), parts.nPort, 0));
    if (!connection) return failed("Connecting");
    const bool post = !request.post_data.empty();
    const Handle handle(WinHttpOpenRequest(connection, post ? L"POST" : L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!handle) return failed("Preparing the request");

    const auto transfer = std::make_shared<Transfer>();
    transfer->post_data = request.post_data;
    auto* owner = new std::shared_ptr<Transfer>(transfer);
    auto context = reinterpret_cast<DWORD_PTR>(owner);
    if (!WinHttpSetOption(handle, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context))) {
        const DWORD error = GetLastError();
        delete owner;
        return failed("Preparing the request", error);
    }
    if (WinHttpSetStatusCallback(handle, on_status, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS |
            WINHTTP_CALLBACK_FLAG_HANDLES, 0) == WINHTTP_INVALID_STATUS_CALLBACK) {
        const DWORD error = GetLastError();
        delete owner;
        return failed("Preparing the request", error);
    }

    const auto wait = [&](BOOL started) { return started ? transfer->wait(request.stopped) : GetLastError(); };
    const std::wstring header = post ? L"Content-Type: " + widen(request.content_type) : std::wstring{};
    const DWORD post_size = DWORD(transfer->post_data.size());
    if (const DWORD error = wait(WinHttpSendRequest(handle, post ? header.c_str() : WINHTTP_NO_ADDITIONAL_HEADERS,
            post ? DWORD(-1) : 0, post ? transfer->post_data.data() : WINHTTP_NO_REQUEST_DATA,
            post_size, post_size, context)))
        return failed("The request", error);
    if (const DWORD error = wait(WinHttpReceiveResponse(handle, nullptr))) return failed("The request", error);

    Response response;
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
        return failed("Reading the status");
    if (request.sink && !success(int(status))) return {int(status), {}, {}};
    for (;;) {
        if (const DWORD error = wait(WinHttpReadData(handle, transfer->buffer.data(),
                DWORD(transfer->buffer.size()), nullptr)))
            return failed("Reading the response", error);
        const DWORD count = transfer->count;
        if (count == 0) break;
        if (!accept(request, response, int(status), transfer->buffer.data(), count))
            return {0, {}, "The response was not accepted"};
    }
    response.status = int(status);
    return response;
}

#elif defined(__linux__) && !defined(__ANDROID__)
namespace {
// The part of libcurl's stable C ABI used here. The numbers are from
// curl/curl.h and curl/easy.h; libcurl never renumbers an option.
enum Option : int {
    opt_writedata = 10001, opt_url = 10002, opt_postfields = 10015, opt_useragent = 10018,
    opt_httpheader = 10023, opt_writefunction = 20011, opt_followlocation = 52, opt_postfieldsize = 60,
    opt_timeout = 13, opt_connecttimeout = 78, opt_nosignal = 99, opt_protocols = 181, opt_redir_protocols = 182,
    opt_low_speed_limit = 19, opt_low_speed_time = 20, opt_noprogress = 43, opt_xferinfodata = 10057,
    opt_xferinfofunction = 20219,
};
constexpr long proto_http = 1, proto_https = 2;
constexpr long global_default = 3;
constexpr int info_response_code = 0x200000 + 2;

struct Curl {
    int (*global_init)(long) = nullptr;
    void* (*easy_init)() = nullptr;
    int (*easy_setopt)(void*, int, ...) = nullptr;
    int (*easy_perform)(void*) = nullptr;
    int (*easy_getinfo)(void*, int, ...) = nullptr;
    void (*easy_cleanup)(void*) = nullptr;
    const char* (*easy_strerror)(int) = nullptr;
    void* (*slist_append)(void*, const char*) = nullptr;
    void (*slist_free_all)(void*) = nullptr;
    bool ready = false;

    Curl() {
        void* library = nullptr;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4"})
            if (!library) library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (!library) return;
        const auto load = [library](auto& function, const char* name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(dlsym(library, name));
            return function != nullptr;
        };
        ready = load(global_init, "curl_global_init") && load(easy_init, "curl_easy_init") &&
            load(easy_setopt, "curl_easy_setopt") && load(easy_perform, "curl_easy_perform") &&
            load(easy_getinfo, "curl_easy_getinfo") && load(easy_cleanup, "curl_easy_cleanup") &&
            load(easy_strerror, "curl_easy_strerror") && load(slist_append, "curl_slist_append") &&
            load(slist_free_all, "curl_slist_free_all") && global_init(global_default) == 0;
    }
};

// Never unloaded: a worker can still be in a request when the process exits.
const Curl& curl() {
    static const Curl* instance = new Curl;
    return *instance;
}

struct Transfer {
    const Request& request;
    Response& response;
    const Curl& api;
    void* handle;
};

std::size_t receive_body(char* data, std::size_t size, std::size_t count, void* target) {
    const auto& transfer = *static_cast<Transfer*>(target);
    const std::size_t bytes = size * count;
    long status = 0;
    transfer.api.easy_getinfo(transfer.handle, info_response_code, &status);
    return accept(transfer.request, transfer.response, int(status), data, bytes) ? bytes : 0;
}

// curl_off_t is 64-bit in every libcurl.so.4. A nonzero result ends the request.
int check_stop(void* target, std::int64_t, std::int64_t, std::int64_t, std::int64_t) {
    const auto& stopped = static_cast<Transfer*>(target)->request.stopped;
    return stopped && stopped() ? 1 : 0;
}
}

bool available() { return curl().ready; }

Response perform(const Request& request) {
    const Curl& api = curl();
    if (!api.ready) return {0, {}, "libcurl is not installed"};
    void* handle = api.easy_init();
    if (!handle) return {0, {}, "libcurl could not start"};
    Response response;
    Transfer transfer{request, response, api, handle};
    void* headers = nullptr;
    api.easy_setopt(handle, opt_url, request.url.c_str());
    api.easy_setopt(handle, opt_useragent, request.user_agent.c_str());
    api.easy_setopt(handle, opt_protocols, proto_http | proto_https);
    // As WinHTTP does, never let a secure request be redirected to an insecure one.
    api.easy_setopt(handle, opt_redir_protocols,
                    request.url.starts_with("http:") ? proto_http | proto_https : proto_https);
    api.easy_setopt(handle, opt_followlocation, 1L);
    api.easy_setopt(handle, opt_nosignal, 1L);
    api.easy_setopt(handle, opt_connecttimeout, long(connect_timeout_seconds));
    if (request.sink) {
        api.easy_setopt(handle, opt_low_speed_limit, 1L);
        api.easy_setopt(handle, opt_low_speed_time, long(total_timeout_seconds));
    } else {
        api.easy_setopt(handle, opt_timeout, long(total_timeout_seconds));
    }
    api.easy_setopt(handle, opt_noprogress, 0L);
    api.easy_setopt(handle, opt_xferinfofunction, check_stop);
    api.easy_setopt(handle, opt_xferinfodata, &transfer);
    api.easy_setopt(handle, opt_writefunction, receive_body);
    api.easy_setopt(handle, opt_writedata, &transfer);
    if (!request.post_data.empty()) {
        api.easy_setopt(handle, opt_postfields, request.post_data.c_str());
        api.easy_setopt(handle, opt_postfieldsize, long(request.post_data.size()));
        headers = api.slist_append(nullptr, ("Content-Type: " + request.content_type).c_str());
        api.easy_setopt(handle, opt_httpheader, headers);
    }
    const int result = api.easy_perform(handle);
    long status = 0;
    api.easy_getinfo(handle, info_response_code, &status);
    // An error reply to a sink request ends early on purpose; its status is the answer.
    const bool refused = request.sink && status >= 400;
    if (result == 0 || refused) {
        response.status = int(status);
    } else {
        response = {0, {}, api.easy_strerror(result)};
    }
    api.slist_free_all(headers);
    api.easy_cleanup(handle);
    return response;
}

#else
bool available() { return false; }
Response perform(const Request&) { return {0, {}, "Not available on this platform"}; }
#endif

} // namespace lambo::http
