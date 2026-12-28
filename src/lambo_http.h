// SPDX-License-Identifier: GPL-3.0-or-later
// One blocking HTTPS request, for worker threads. Windows uses WinHTTP. Linux
// loads the system's libcurl at run time, so a machine without it still starts
// the game. Certificates are always checked.
#ifndef LAMBO_HTTP_H
#define LAMBO_HTTP_H

#include <cstddef>
#include <functional>
#include <string>

namespace lambo::http {

struct Request {
    std::string url;
    std::string post_data;     // Sent with POST when not empty; GET otherwise.
    std::string content_type;
    std::string user_agent;
    std::function<bool()> stopped;  // Optional. True ends the request, even while it is connecting.
    // For large files: receives the body of a successful reply in
    // pieces, and returns false to give up. An error reply gives only its status. There is then no size limit here and no total
    // time limit; the request fails only when it stalls.
    std::function<bool(const char* data, std::size_t size)> sink;
};

struct Response {
    int status = 0;            // HTTP status, or 0 when there was no complete response.
    std::string body;
    std::string error;         // Set when status is 0. Never contains request data.
};

// False when this platform or machine has no HTTP implementation.
bool available();
Response perform(const Request& request);

} // namespace lambo::http

#endif
