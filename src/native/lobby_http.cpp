// lobby_http.cpp -- see lobby_http.h
#include "lobby_http.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#else
#include <arpa/inet.h>
#include <dlfcn.h>
#include <netdb.h>
#include <sys/socket.h>
#endif

namespace b3native::online::lobby {

namespace {

constexpr std::size_t kMaxBody = 64 * 1024;

// the URL's parts: scheme, host, port, path (with its query)
struct Url {
    bool https = false;
    std::string host, path = "/";
    int port = 0;
};
bool split_url(const std::string& u, Url* out) {
    std::size_t at;
    if (u.rfind("https://", 0) == 0) { out->https = true; at = 8; }
    else if (u.rfind("http://", 0) == 0) { out->https = false; at = 7; }
    else return false;
    const std::size_t slash = u.find('/', at);
    std::string hp = u.substr(at, slash == std::string::npos ? std::string::npos : slash - at);
    if (slash != std::string::npos) out->path = u.substr(slash);
    const std::size_t colon = hp.rfind(':');
    out->port = out->https ? 443 : 80;
    if (colon != std::string::npos && hp.find(']') == std::string::npos) {
        out->port = std::atoi(hp.c_str() + colon + 1);
        hp = hp.substr(0, colon);
    }
    out->host = hp;
    if (out->host.empty() || out->port <= 0 || out->port > 65535) return false;
    return out->https || out->host == "127.0.0.1" || out->host == "localhost";   // (http: the checks' local Worker only)
}

// the host's first IPv4 address, "" none
[[maybe_unused]] std::string ipv4_of(const std::string& host) {   // (the Windows request's; unused elsewhere)
#ifdef _WIN32
    static std::once_flag once;
    std::call_once(once, [] { WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); });
#endif
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) return std::string();
    char buf[INET_ADDRSTRLEN] = {};
    std::string ip;
    for (addrinfo* p = res; p && ip.empty(); p = p->ai_next)
        if (p->ai_family == AF_INET && inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(p->ai_addr)->sin_addr, buf, sizeof buf)) ip = buf;
    freeaddrinfo(res);
    return ip;
}

}  // namespace

#ifdef _WIN32

namespace {
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(std::size_t(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
struct Handle {
    HINTERNET h = nullptr;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
};
std::string win_error(DWORD e) {
    switch (e) {
    case ERROR_WINHTTP_TIMEOUT: return "timed out";
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "the name did not resolve";
    case ERROR_WINHTTP_CANNOT_CONNECT:
    case ERROR_WINHTTP_CONNECTION_ERROR: return "no connection";
    case ERROR_WINHTTP_SECURE_FAILURE: return "the secure connection failed (certificate)";
    default: return "WinHTTP error " + std::to_string(unsigned(e));
    }
}
}  // namespace

HttpResult http_request(const std::string& method, const std::string& url, const std::string& body, int timeout_ms, const std::string& test_ip) {
    HttpResult r;
    Url u;
    if (!split_url(url, &u)) { r.error = "not an https address"; return r; }
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_OPTION_RESOLUTION_HOSTNAME
#define WINHTTP_OPTION_RESOLUTION_HOSTNAME 165
#endif
    Handle s;
    s.h = WinHttpOpen(L"b3native-lobby/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s.h) s.h = WinHttpOpen(L"b3native-lobby/1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s.h) { r.error = win_error(GetLastError()); return r; }
    WinHttpSetTimeouts(s.h, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    Handle c;
    c.h = WinHttpConnect(s.h, wide(u.host).c_str(), INTERNET_PORT(u.port), 0);
    if (!c.h) { r.error = win_error(GetLastError()); return r; }
    Handle q;
    q.h = WinHttpOpenRequest(c.h, wide(method).c_str(), wide(u.path).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             u.https ? WINHTTP_FLAG_SECURE : 0);
    if (!q.h) { r.error = win_error(GetLastError()); return r; }
    DWORD no_redirect = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(q.h, WINHTTP_OPTION_DISABLE_FEATURE, &no_redirect, sizeof no_redirect);
    // IPv4: the A record's address as the name WinHTTP resolves (the URL's host stays the TLS and Host name)
    const std::string v4 = ipv4_of(u.host);
    if (!v4.empty()) {
        const std::wstring w4 = wide(v4);
        r.ipv4_forced = WinHttpSetOption(q.h, WINHTTP_OPTION_RESOLUTION_HOSTNAME, const_cast<wchar_t*>(w4.c_str()), DWORD(w4.size())) != FALSE ||
                        WinHttpSetOption(c.h, WINHTTP_OPTION_RESOLUTION_HOSTNAME, const_cast<wchar_t*>(w4.c_str()), DWORD(w4.size())) != FALSE;
    }
    const bool post = method == "POST";
    std::wstring hdr = post ? L"Content-Type: application/json\r\n" : L"";
    if (!test_ip.empty() && !u.https) hdr += L"X-Test-Client-IP: " + wide(test_ip) + L"\r\n";
    if (!WinHttpSendRequest(q.h, hdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdr.c_str(), hdr.empty() ? 0 : DWORD(-1L),
                            post ? const_cast<char*>(body.data()) : nullptr,
                            post ? DWORD(body.size()) : 0, post ? DWORD(body.size()) : 0, 0) ||
        !WinHttpReceiveResponse(q.h, nullptr)) {
        r.error = win_error(GetLastError());
        return r;
    }
    WINHTTP_CONNECTION_INFO ci{};
    DWORD cl = sizeof ci;
    ci.cbSize = sizeof ci;
    if (WinHttpQueryOption(q.h, WINHTTP_OPTION_CONNECTION_INFO, &ci, &cl)) {
        char buf[64] = {};
        if (ci.RemoteAddress.ss_family == AF_INET) inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(&ci.RemoteAddress)->sin_addr, buf, sizeof buf);
        else if (ci.RemoteAddress.ss_family == AF_INET6) inet_ntop(AF_INET6, &reinterpret_cast<sockaddr_in6*>(&ci.RemoteAddress)->sin6_addr, buf, sizeof buf);
        r.remote = buf;
    }
    DWORD status = 0, sl = sizeof status;
    WinHttpQueryHeaders(q.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sl, WINHTTP_NO_HEADER_INDEX);
    r.status = int(status);
    wchar_t ra[32] = {};
    DWORD ral = sizeof ra;
    if (WinHttpQueryHeaders(q.h, WINHTTP_QUERY_CUSTOM, L"Retry-After", ra, &ral, WINHTTP_NO_HEADER_INDEX)) r.retry_after = int(wcstol(ra, nullptr, 10));
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(q.h, &avail) || avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD got = 0;
        if (!WinHttpReadData(q.h, chunk.data(), avail, &got) || got == 0) break;
        if (r.body.size() + got > kMaxBody) { r.error = "the answer is too large"; return r; }
        r.body.append(chunk.data(), got);
    }
    r.ok = true;
    return r;
}

#else

namespace {
using CURL = void;
struct curl_slist;
constexpr int kOptWriteData = 10001, kOptUrl = 10002, kOptUserAgent = 10018, kOptHttpHeader = 10023, kOptPostFields = 10015,
              kOptPostFieldSize = 60, kOptWriteFunction = 20011, kOptHeaderFunction = 20079, kOptHeaderData = 10029, kOptNoSignal = 99,
              kOptTimeoutMs = 155, kOptConnectTimeoutMs = 156, kOptIpResolve = 113, kOptProtocols = 181, kOptFollowLocation = 52;
constexpr int kInfoResponseCode = 0x200000 + 2, kInfoPrimaryIp = 0x100000 + 32;
constexpr long kIpResolveV4 = 1, kProtoHttps = 1L << 1, kProtoHttp = 1L << 0, kGlobalDefault = 3;
struct Curl {
    void* lib = nullptr;
    int (*global_init)(long) = nullptr;
    CURL* (*easy_init)() = nullptr;
    int (*easy_setopt)(CURL*, int, ...) = nullptr;
    int (*easy_perform)(CURL*) = nullptr;
    int (*easy_getinfo)(CURL*, int, ...) = nullptr;
    void (*easy_cleanup)(CURL*) = nullptr;
    const char* (*easy_strerror)(int) = nullptr;
    curl_slist* (*slist_append)(curl_slist*, const char*) = nullptr;
    void (*slist_free_all)(curl_slist*) = nullptr;
};
template <typename F>
bool sym(void* lib, const char* name, F& f) {
    f = reinterpret_cast<F>(dlsym(lib, name));
    return f != nullptr;
}
const Curl& curl() {   // loaded once and kept
    static Curl c;
    static std::once_flag once;
    std::call_once(once, [] {
#ifdef __APPLE__
        const char* const names[] = {"/usr/lib/libcurl.4.dylib", "libcurl.4.dylib", "libcurl.dylib"};
#else
        const char* const names[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"};
#endif
        for (const char* n : names)
            if ((c.lib = dlopen(n, RTLD_NOW | RTLD_LOCAL))) break;
        if (!c.lib || !sym(c.lib, "curl_global_init", c.global_init) || !sym(c.lib, "curl_easy_init", c.easy_init) ||
            !sym(c.lib, "curl_easy_setopt", c.easy_setopt) || !sym(c.lib, "curl_easy_perform", c.easy_perform) ||
            !sym(c.lib, "curl_easy_getinfo", c.easy_getinfo) || !sym(c.lib, "curl_easy_cleanup", c.easy_cleanup) ||
            !sym(c.lib, "curl_easy_strerror", c.easy_strerror) || !sym(c.lib, "curl_slist_append", c.slist_append) ||
            !sym(c.lib, "curl_slist_free_all", c.slist_free_all) || c.global_init(kGlobalDefault) != 0)
            c.lib = nullptr;
    });
    return c;
}
struct Sink { std::string* body; bool too_large = false; int retry_after = -1; };
std::size_t on_data(char* p, std::size_t size, std::size_t n, void* user) {
    Sink& s = *static_cast<Sink*>(user);
    const std::size_t len = size * n;
    if (s.body->size() + len > kMaxBody) { s.too_large = true; return 0; }
    s.body->append(p, len);
    return len;
}
std::size_t on_header(char* p, std::size_t size, std::size_t n, void* user) {
    Sink& s = *static_cast<Sink*>(user);
    const std::size_t len = size * n;
    if (len > 12 && strncasecmp(p, "Retry-After:", 12) == 0) s.retry_after = std::atoi(std::string(p + 12, len - 12).c_str());
    return len;
}
}  // namespace

HttpResult http_request(const std::string& method, const std::string& url, const std::string& body, int timeout_ms, const std::string& test_ip) {
    HttpResult r;
    Url u;
    if (!split_url(url, &u)) { r.error = "not an https address"; return r; }
    const Curl& c = curl();
    if (!c.lib) { r.error = "no libcurl on this system"; return r; }
    CURL* h = c.easy_init();
    if (!h) { r.error = "libcurl did not start"; return r; }
    Sink sink{&r.body};
    curl_slist* headers = nullptr;
    if (method == "POST") headers = c.slist_append(headers, "Content-Type: application/json");
    if (!test_ip.empty() && !u.https) headers = c.slist_append(headers, ("X-Test-Client-IP: " + test_ip).c_str());
    if (headers) c.easy_setopt(h, kOptHttpHeader, headers);
    c.easy_setopt(h, kOptUrl, url.c_str());
    c.easy_setopt(h, kOptUserAgent, "b3native-lobby/1");
    c.easy_setopt(h, kOptNoSignal, 1L);
    c.easy_setopt(h, kOptTimeoutMs, long(timeout_ms));
    c.easy_setopt(h, kOptConnectTimeoutMs, long(timeout_ms));
    c.easy_setopt(h, kOptIpResolve, kIpResolveV4);   // (IPv4 only: the lobby takes the address the request came from)
    c.easy_setopt(h, kOptFollowLocation, 0L);
    c.easy_setopt(h, kOptProtocols, u.https ? kProtoHttps : kProtoHttp);
    c.easy_setopt(h, kOptWriteFunction, &on_data);
    c.easy_setopt(h, kOptWriteData, &sink);
    c.easy_setopt(h, kOptHeaderFunction, &on_header);
    c.easy_setopt(h, kOptHeaderData, &sink);
    if (method == "POST") {
        c.easy_setopt(h, kOptPostFields, body.c_str());
        c.easy_setopt(h, kOptPostFieldSize, long(body.size()));
    }
    r.ipv4_forced = true;
    const int rc = c.easy_perform(h);
    if (rc == 0) {
        long code = 0;
        c.easy_getinfo(h, kInfoResponseCode, &code);
        r.status = int(code);
        char* ip = nullptr;
        if (c.easy_getinfo(h, kInfoPrimaryIp, &ip) == 0 && ip) r.remote = ip;
        r.retry_after = sink.retry_after;
        r.ok = true;
    } else {
        r.error = sink.too_large ? "the answer is too large" : c.easy_strerror(rc);
    }
    if (headers) c.slist_free_all(headers);
    c.easy_cleanup(h);
    return r;
}

#endif

}  // namespace b3native::online::lobby
