// lobby_http.h -- the b3-lobby client's one HTTP request (services/b3-lobby README "Client spec"), with what the
// system already has and no library in the package (as the launcher's update check, src/b3launcher/update_net.h):
//   Windows: WinHTTP; IPv4 forced with WINHTTP_OPTION_RESOLUTION_HOSTNAME (the host's A record resolved here, its
//            address given as the name to connect to: the URL's host stays the TLS name, the Host header and the
//            certificate's name). A Windows whose WinHTTP refuses the option (the SDK headers name no version: it is
//            asked at run time) connects as WinHTTP chooses, and the result says so.
//   Linux:   libcurl loaded at run time (libcurl.so.4, else libcurl-gnutls.so.4), CURLOPT_IPRESOLVE = IPv4
//   macOS:   the system's libcurl (/usr/lib/libcurl.4.dylib), the same
// https only, but http to 127.0.0.1 / localhost (the checks' `wrangler dev`). TLS certificates and host names are
// verified; no redirects. Blocks: the caller runs it on a thread of its own.
#ifndef B3NATIVE_LOBBY_HTTP_H
#define B3NATIVE_LOBBY_HTTP_H

#include <string>

namespace b3native::online::lobby {

struct HttpResult {
    bool ok = false;           // an answer came (any status)
    int status = 0;
    std::string body;          // (at most 64 KB)
    std::string error;         // why not ok
    std::string remote;        // the address it reached (its family shows: "a.b.c.d" or an IPv6 one), "" unknown
    bool ipv4_forced = false;  // the request was held to IPv4
    int retry_after = -1;      // a Retry-After header's seconds, -1 none
};

// `method` GET or POST; a POST's `body` sent as application/json. `test_ip`: sent as X-Test-Client-IP, only to a
// loopback address (the checks' `wrangler dev --var TEST_IP_HEADER:1`: one machine plays several hosts)
HttpResult http_request(const std::string& method, const std::string& url, const std::string& body, int timeout_ms,
                        const std::string& test_ip = std::string());

}  // namespace b3native::online::lobby

#endif
