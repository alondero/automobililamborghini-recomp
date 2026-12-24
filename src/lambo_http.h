// SPDX-License-Identifier: GPL-3.0-or-later
// One blocking HTTPS request, for worker threads. Windows uses WinHTTP. Linux
// loads the system's libcurl at run time, so a machine without it still starts
// the game. Certificates are always checked.
#ifndef LAMBO_HTTP_H
#define LAMBO_HTTP_H

#include <string>

namespace lambo::http {

struct Request {
    std::string url;
    std::string post_data;     // Sent with POST when not empty; GET otherwise.
    std::string content_type;
    std::string user_agent;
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
