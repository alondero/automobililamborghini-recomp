// SPDX-License-Identifier: GPL-3.0-or-later
#include "lambo_texture_pack.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>

namespace fs = std::filesystem;
using namespace lambo::texture_pack;
using lambo::http::Request;
using lambo::http::Response;

namespace {
void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}

void write(const fs::path& path, const std::string& bytes) {
    std::ofstream(path, std::ios::binary) << bytes;
}

std::string read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

const std::string url_base = "https://github.com/alondero/automobililamborghini-recomp/releases/download/";

std::string release(const std::string& tag, const std::string& asset, const std::string& size,
                    const std::string& sha256, const std::string& url, const char* extra = "") {
    return R"({"tag_name":")" + tag + "\"" + extra + R"(,"assets":[{"name":"game.zip"},{"name":")" + asset +
        R"(","size":)" + size + R"(,"digest":"sha256:)" + sha256 + R"(","browser_download_url":")" + url + "\"}]}";
}

// "abc", from FIPS 180-4.
const std::string pack = "abc";
const std::string pack_hash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const std::string pack_url = url_base + "v2/" + file_name;

std::string list_of(const std::string& size = "3") {
    return "[" + release("v2", file_name, size, pack_hash, pack_url) + "]";
}

void test_hash(const fs::path& directory) {
    const auto path = directory / "hash";
    write(path, "");
    require(file_sha256(path) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "empty hash");
    write(path, "abc");
    require(file_sha256(path) == pack_hash, "abc hash");
    write(path, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq");
    require(file_sha256(path) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "two blocks");
    write(path, std::string(1'000'000, 'a'));
    require(file_sha256(path) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "long hash");
    require(file_sha256(directory / "absent").empty(), "a missing file has no hash");
}

void test_release_list() {
    const std::string good = release("v2", file_name, "3", pack_hash, pack_url);
    const auto found = newest_release("[" +
        release("v5", file_name, "3", pack_hash, pack_url, R"(,"draft":true)") + "," +
        release("v4", file_name, "3", pack_hash, pack_url, R"(,"prerelease":true)") + "," +
        release("v3", "other.rtz", "3", pack_hash, pack_url) + "," + good + "," +
        release("v1", file_name, "9", pack_hash, pack_url) + "]");
    require(found && found->tag == "v2" && found->size == 3 && found->sha256 == pack_hash && found->url == pack_url,
            "the newest published release with the pack is used");
    for (const std::string& bad : {
             std::string("not json"), std::string("{}"), std::string("[]"), std::string("[1,null,{\"assets\":[2]}]"),
             "[" + release("v2", file_name, "-3", pack_hash, pack_url) + "]",
             "[" + release("v2", file_name, "\"3\"", pack_hash, pack_url) + "]",
             "[" + release("v2", file_name, "99999999999", pack_hash, pack_url) + "]",
             "[" + release("v2", file_name, "3", "ba78", pack_url) + "]",
             "[" + release("v2", file_name, "3", std::string(64, 'z'), pack_url) + "]",
             "[" + release("v2", file_name, "3", pack_hash, "https://example.com/pack.rtz") + "]"})
        require(!newest_release(bad), "an unusable release list is refused");
}

void test_fetch(const fs::path& directory) {
    const auto installed = directory / file_name;
    const auto staging = directory / "mods" / "pack.part";
    int downloads = 0;
    std::string list = list_of(), body = pack;
    int list_status = 200, body_status = 200;
    std::stop_source stop;
    bool stop_midway = false;
    const Transport transport = [&](const Request& request) -> Response {
        require(!request.user_agent.empty(), "GitHub needs a user agent");
        if (!request.sink) return {list_status, list, "no network"};
        require(request.url == pack_url, "download address");
        ++downloads;
        if (body_status != 200) return {body_status, {}, {}};
        for (const char byte : body) {
            if (stop_midway) stop.request_stop();
            if (request.stopped() || !request.sink(&byte, 1)) return {0, {}, "stopped"};
        }
        return {body_status, {}, {}};
    };
    std::uint64_t last = 0;
    const auto run = [&] {
        return fetch(installed, staging, "test", transport, stop.get_token(),
                     [&](std::uint64_t count, std::uint64_t) { last = count; });
    };

    require(run().outcome == Outcome::Downloaded && read(staging) == pack && last == 3, "a good pack is saved");
    require(run().outcome == Outcome::Downloaded && downloads == 1, "a checked download is used again");
    write(installed, pack);
    require(run().outcome == Outcome::UpToDate && downloads == 1, "an installed pack is not downloaded again");
    write(installed, "old");
    fs::remove(staging);

    const auto refused = [&](const char* message) {
        const auto outcome = run();
        require(outcome.outcome == Outcome::Failed && !outcome.error.empty() && !fs::exists(staging) &&
                read(installed) == "old", message);
    };
    body = "abd";
    refused("a changed pack is refused");
    body = "ab";
    refused("a short pack is refused");
    body = "abcd";
    refused("a long pack is refused");
    body = pack;
    body_status = 404;
    refused("a missing pack is refused");
    require(run().error.find("404") != std::string::npos, "the player sees the status");
    body_status = 200;
    list_status = 0;
    refused("no network");
    list_status = 403;
    refused("a rate limit");
    list_status = 200;
    list = "[]";
    refused("no release has the pack");
    list = list_of();

    stop_midway = true;
    require(run().outcome == Outcome::Cancelled && !fs::exists(staging), "a cancelled download leaves nothing");
}

void test_pending(const fs::path& directory) {
    const auto mods = directory / "pending";
    apply_pending(mods);  // A missing folder is not an error.
    fs::create_directories(mods);
    write(mods / "renamed.rtz", "old");
    write(pending_path(mods / "renamed.rtz"), "new");
    write(mods / "other.nrm.update", "kept");
    fs::create_directories(mods / "folder.rtz.update");
    apply_pending(mods);
    require(read(mods / "renamed.rtz") == "new" && !fs::exists(mods / "renamed.rtz.update"), "a waiting update is installed");
    require(fs::is_directory(mods / "folder.rtz.update") && !fs::exists(mods / "folder.rtz"), "a folder is not an update");
    require(!fs::exists(mods / "other.nrm") && read(mods / "other.nrm.update") == "kept", "other files are left alone");
}

// Runs the real HTTP client against tests/http_client_server.py.
void test_http(const std::string& server) {
    using Clock = std::chrono::steady_clock;
    std::string received;
    const auto get = [&](const std::string& path, std::size_t limit, std::function<bool()> stopped = {}) {
        received.clear();
        return lambo::http::perform({.url = server + path, .user_agent = "test", .stopped = std::move(stopped),
            .sink = [&received, limit](const char* data, std::size_t size) {
                if (size > limit - received.size()) return false;
                received.append(data, size);
                return true;
            }});
    };
    require(get("/file", 1'000'000).status == 200 && received == std::string(1'000'000, 'x'), "a file is streamed");
    require(get("/redirect", 1'000'000).status == 200 && received.size() == 1'000'000, "a redirect is followed");
    require(get("/file", 10).status == 0, "a sink can refuse the body");
    for (const int status : {403, 404, 500})
        for (const std::size_t limit : {std::size_t(3), std::size_t(1'000'000)})
            require(get("/status/" + std::to_string(status), limit).status == status && received.empty(),
                    "an error reply gives its status and no body");
    const auto plain = lambo::http::perform({.url = server + "/status/404", .user_agent = "test"});
    require(plain.status == 404 && !plain.body.empty(), "a request without a sink keeps the error body");
    const auto echo = lambo::http::perform({.url = server + "/echo", .post_data = "a=1", .content_type = "text/plain",
                                            .user_agent = "test"});
    require(echo.status == 200 && echo.body == "text/plain a=1", "post data is sent");

    // The server accepts these and then says nothing, or stops halfway.
    for (const char* path : {"/silent", "/halfway"}) {
        const auto start = Clock::now();
        const auto stopped = [&] { return Clock::now() - start > std::chrono::milliseconds(500); };
        require(get(path, 1'000'000, stopped).status == 0, "a stopped request fails");
        require(Clock::now() - start < std::chrono::seconds(3), "a stalled request stops quickly");
    }
}
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--http") {
        test_http(argv[2]);
        std::cout << "HTTP client tests passed\n";
        return 0;
    }
    // Developer check against the real service: --live <directory>
    if (argc == 3 && std::string_view(argv[1]) == "--live") {
        const fs::path directory = argv[2];
        const auto result = fetch(directory / file_name, directory / "live.part", "LamborghiniRecomp/test",
                                  lambo::http::perform, {}, [](auto, auto) {});
        std::cout << "outcome " << int(result.outcome) << ' ' << result.error << '\n';
        return result.outcome == Outcome::Failed;
    }
    require(argc == 2, "usage: test_texture_pack <directory>");
    const fs::path directory = argv[1];
    fs::remove_all(directory);
    fs::create_directories(directory);
    test_hash(directory);
    test_release_list();
    test_fetch(directory);
    test_pending(directory);
    fs::remove_all(directory);
    std::cout << "texture pack tests passed\n";
}
