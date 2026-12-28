#pragma once
#include <cstring>
// "Is there internet here?" Every phone and laptop asks a well-known address when it joins a network.
// The board's DNS answers every name with the board itself, so the question arrives here. Answering it
// with the control page (as v3, and v4 up to beta.3-test2, did) makes an iPhone take the board for a hotel
// sign-in: it opens the page in its cut-down sign-in window, and cancelling that window leaves the
// network. So each question gets the answer its asker wants, and the phone simply stays connected.
// Pure: no Arduino headers.
namespace uppity {

struct ProbeReply { int code = 0; const char* mime = ""; const char* body = ""; };   // code 0 = not a probe

inline ProbeReply netProbeReply(const char* host, const char* uri, const char* userAgent) {
    static const char* const kApple = "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>";
    if (!host) host = "";
    if (!uri) uri = "";
    if (!userAgent) userAgent = "";
    // iPhone, iPad, Mac: the asker names itself, whatever address it uses
    if (std::strstr(userAgent, "CaptiveNetworkSupport") || std::strcmp(host, "captive.apple.com") == 0 ||
        std::strcmp(uri, "/hotspot-detect.html") == 0 || std::strcmp(uri, "/library/test/success.html") == 0) return { 200, "text/html", kApple };
    // Android and ChromeOS
    if (std::strcmp(uri, "/generate_204") == 0 || std::strcmp(uri, "/gen_204") == 0) return { 204, "text/plain", "" };
    // Windows
    if (std::strcmp(uri, "/connecttest.txt") == 0) return { 200, "text/plain", "Microsoft Connect Test" };
    if (std::strcmp(uri, "/ncsi.txt") == 0) return { 200, "text/plain", "Microsoft NCSI" };
    // Firefox
    if (std::strcmp(host, "detectportal.firefox.com") == 0)
        return std::strcmp(uri, "/canonical.html") == 0
            ? ProbeReply{ 200, "text/html", "<meta http-equiv=\"refresh\" content=\"0;url=https://support.mozilla.org/kb/captive-portal\"/>" }
            : ProbeReply{ 200, "text/plain", "success\n" };
    return {};
}

} // namespace uppity
