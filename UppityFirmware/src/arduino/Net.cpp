#ifdef ARDUINO
#include <Arduino.h>
#include <WiFi.h>
#include "../core/NetProbe.h"
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Update.h>
#include <esp_mac.h>
#include <initializer_list>
#include <strings.h>
#include "Net.h"
#include "Console.h"
#include "WebAssets.h"
#include "../core/EventFormat.h"
#include "../../Version.h"

namespace uppity {

namespace {
const char* kHost = "uppity";                     // http://uppity.local, and the ArduinoOTA name (must match: OTA re-inits mDNS)
Net* gNetSelf = nullptr;                          // for the WiFi event callback
}

// ---------------------------------------------------------------- bring-up

bool Net::begin(const Deps& d) {
    d_ = d;
    gNetSelf = this;
    if (!d_.settings->wifiEnabled) { d_.console->line("WIFI=off (#PWIFI1 and #PRESTART to enable)"); return false; }
    // The factory station address, read from eFuse: WiFi.macAddress() writes nothing before
    // WiFi.mode() on core 3.x, and the mesh library later replaces the live station address.
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    std::snprintf(apSsid_, sizeof apSsid_, "R2Uppity-%02X%02X", mac[4], mac[5]);     // v3's hostname convention
    // With the mesh on, the WCB library owns the station side (and rewrites its MAC), and ESP-NOW
    // rides the access point's channel: the AP goes on the mesh channel and no home network is joined.
    meshOn_ = d_.settings->meshEnabled && meshMissing(*d_.settings) == nullptr;
    if (!meshOn_) {
        std::snprintf(staSsid_, sizeof staSsid_, "%s", d_.settings->staSsid);
        std::snprintf(staPass_, sizeof staPass_, "%s", d_.settings->staPass);
    }
    bool sta = staSsid_[0] != '\0';
    uint8_t channel = meshOn_ ? d_.settings->meshChannel : d_.settings->apChannel;
    WiFi.persistent(false);
    WiFi.mode(sta ? WIFI_AP_STA : WIFI_AP);
    WiFi.setHostname(kHost);
    WiFi.setSleep(false);
    std::snprintf(apPassLive_, sizeof apPassLive_, "%s", d_.settings->apPass);
    WiFi.softAP(apSsid_, apPassLive_, channel);
    bool defaultPass = std::strcmp(d_.settings->apPass, "Astromech") == 0;
    apDefault_ = defaultPass;
    d_.console->printf("WIFI AP \"%s\" password %s -> http://%s.local  (or http://%s)", apSsid_, defaultPass ? "\"Astromech\" (the default; #PAPPASS=<yours> to change)" : "<yours>", kHost, WiFi.softAPIP().toString().c_str());
    // Everyone has read the default in a README: at an event, anyone in range could join and drive the periscope.
    if (defaultPass) d_.console->line("WIFI WARNING: the board's own network uses the published default password; anyone nearby can join it and drive the periscope. Set your own on the page: Setup -> WiFi (8-32 characters; takes effect after a restart).");
    WiFi.onEvent([](WiFiEvent_t ev, WiFiEventInfo_t info) {
        Net* n = gNetSelf; if (!n) return;
        switch (ev) {
            case ARDUINO_EVENT_WIFI_STA_GOT_IP: n->staState_.store(2); n->staEvent_.store(true); break;
            case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: n->staReason_.store(info.wifi_sta_disconnected.reason); if (n->staState_.load() != 0) { n->staState_.store(0); n->staEvent_.store(true); } break;
            case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
                n->apClients_.store(static_cast<uint8_t>(WiFi.softAPgetStationNum()));
                n->pushApEvent(ApJoined, info.wifi_ap_staconnected.mac, 0, 0); break;
            case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
                n->apClients_.store(static_cast<uint8_t>(WiFi.softAPgetStationNum()));
                n->pushApEvent(ApLeft, info.wifi_ap_stadisconnected.mac, info.wifi_ap_stadisconnected.reason, 0); break;
            case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
                n->pushApEvent(ApAddress, info.wifi_ap_staipassigned.mac, 0, info.wifi_ap_staipassigned.ip.addr); break;
            default: break;
        }
    });
    if (meshOn_) {
        d_.console->printf("WIFI mesh mode: access point on the mesh channel %u, home network not joined%s. The page is at http://%s.local (or http://%s) on \"%s\" (#PMESH0 and #PRESTART to go back)",
                           channel, d_.settings->staSsid[0] ? " (it stays stored)" : "", kHost, WiFi.softAPIP().toString().c_str(), apSsid_);
    } else if (sta) {
        WiFi.setAutoReconnect(false);             // our own schedule (Sabé): stock reconnect hammers a missing network and disturbs the AP
        staNextTryMs_ = millis();                 // first try at once
        d_.console->printf("WIFI home network \"%s\" stored; joining in the background", staSsid_);
    } else d_.console->line("WIFI no home network stored (#PSSID=<name> #PPASS=<password> #PRESTART to join one)");
    setPortal(true);
    MDNS.begin(kHost);
    setupOta();                                   // BEFORE addService: ArduinoOTA::begin() re-runs MDNS.begin()
    MDNS.addService("http", "tcp", 80);
    const char* wanted[] = { "If-None-Match", "User-Agent" };
    server_.collectHeaders(wanted, 2);
    registerRoutes();
    server_.begin();
    estopServer_.begin();
    estopServer_.setNoDelay(true);
    up_ = true;
    TaskHandle_t h = nullptr;
    xTaskCreatePinnedToCore(taskFn, "uppity_net", 8192, this, 1, &h, 0);
    task_ = h;
    TaskHandle_t e = nullptr;
    xTaskCreatePinnedToCore(estopTaskFn, "uppity_estop", 4096, this, 2, &e, 0);   // above the web task: never queued behind a page load
    estopTask_ = e;
    d_.console->printf("MEM=free %lu bytes, largest block %lu, once WiFi is up", static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<unsigned long>(ESP.getMaxAllocHeap()));
    return true;
}

bool Net::moveAp(uint8_t channel) { return up_ && WiFi.softAP(apSsid_, apPassLive_, channel); }

void Net::taskFn(void* arg) {
    Net* n = static_cast<Net*>(arg);
    for (;;) { n->service(); vTaskDelay(2); }
}

void Net::estopTaskFn(void* arg) {
    Net* n = static_cast<Net*>(arg);
    for (;;) { n->serviceEstopPort(); vTaskDelay(3); }
}

void Net::service() {
    if (portalUp_) dns_.processNextRequest();
    server_.handleClient();
    dropStalledClient();
    serviceSta();
    logApEvents();
    watchMemory();
    if (disarmed()) ArduinoOTA.handle();          // the IDE/CLI network port answers only while nothing can move
}

// A phone that the board's network turns away, or that loses the page while the mesh still
// works (bench 2026-10-24), left no trace in the log. Joins, addresses and departures with
// their reason are written by the WiFi event task and printed here (one writer, one reader).
void Net::pushApEvent(uint8_t kind, const uint8_t* mac, uint16_t reason, uint32_t ip) {
    uint8_t h = apEvHead_.load(std::memory_order_relaxed);
    uint8_t next = static_cast<uint8_t>((h + 1) % kApEvents);
    if (next == apEvTail_.load(std::memory_order_acquire)) return;   // full: a diagnostic, so drop it
    apEv_[h] = ApEvent{kind, mac[4], mac[5], reason, ip};
    apEvHead_.store(next, std::memory_order_release);
}

namespace {
const char* apReasonText(uint16_t r) {
    switch (r) {
        case 2: return "its authentication expired";
        case 3: case 8: return "it left";
        case 4: return "inactive too long";
        case 5: return "too many devices connected";
        case 14: return "message check failure";
        case 15: case 204: return "password handshake timed out: a wrong password, or the board too short of memory to finish it";
        case 16: return "group key update timed out";
        case 202: return "authentication failed";
        case 209: return "protected-frame check timed out";
        default: return "see the ESP-IDF WiFi reason codes";
    }
}
}

void Net::logApEvents() {
    uint8_t t = apEvTail_.load(std::memory_order_relaxed);
    while (t != apEvHead_.load(std::memory_order_acquire)) {
        const ApEvent e = apEv_[t];
        t = static_cast<uint8_t>((t + 1) % kApEvents);
        apEvTail_.store(t, std::memory_order_release);
        unsigned long free = ESP.getFreeHeap(), low = ESP.getMinFreeHeap();
        if (e.kind == ApJoined)
            d_.console->printf("WIFI ..:%02X:%02X joined the board's network (%u connected; memory free %lu, lowest %lu)", e.mac4, e.mac5, (unsigned)apClients_.load(), free, low);
        else if (e.kind == ApAddress)
            d_.console->printf("WIFI ..:%02X:%02X got %s", e.mac4, e.mac5, IPAddress(e.ip).toString().c_str());
        else
            d_.console->printf("WIFI ..:%02X:%02X left the board's network: reason %u (%s); %u connected; memory free %lu, lowest %lu",
                               e.mac4, e.mac5, (unsigned)e.reason, apReasonText(e.reason), (unsigned)apClients_.load(), free, low);
    }
}

// The access point next to the mesh can run the heap nearly dry (Greg's WCB notes, items 110 and
// 111: joins time out and packets drop, with no error line). Say so the first time the lowest
// free memory since boot passes each of these marks.
void Net::watchMemory() {
    uint32_t now = millis();
    if (static_cast<int32_t>(now - memNextMs_) < 0) return;
    memNextMs_ = now + 1000;
    static const uint32_t kMarks[] = { 16384, 8192, 4096 };
    uint32_t low = ESP.getMinFreeHeap();
    uint8_t level = memLevel_;
    while (level < 3 && low < kMarks[level]) ++level;
    if (level == memLevel_) return;
    memLevel_ = level;
    d_.console->printf("MEM low: the least free memory since boot is %lu bytes (free now %lu, largest block %lu). Below about 8 KB the board's WiFi can turn phones away and drop pages",
                       static_cast<unsigned long>(low), static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<unsigned long>(ESP.getMaxAllocHeap()));
}

// The library keeps the single current connection for up to 5 s while waiting for its request
// bytes; a request lost to the radio therefore blocks every other client for 5 s. 400 ms is
// plenty for a request that is actually coming, so anything slower is dropped and the next
// connection gets its turn. A request that has been handled on this connection is left alone.
void Net::dropStalledClient() {
    NetworkClient& cur = server_.client();
    int fd = cur ? cur.fd() : -1;
    if (fd != curFd_) { curFd_ = fd; curFdSince_ = millis(); handledSince_ = false; return; }
    if (fd >= 0 && !handledSince_ && millis() - curFdSince_ > 400) { cur.stop(); curFd_ = -1; ++stalledDropped_; }
}

// Port 81: anything that mentions "estop" latches. No parsing beyond that, no auth, no queue
// behind the web server; the latch trips before the reply is even written.
void Net::serviceEstopPort() {
    NetworkClient c = estopServer_.accept();
    if (!c) return;
    uint32_t t0 = millis();
    while (!c.available() && c.connected() && millis() - t0 < 400) vTaskDelay(1);
    char buf[240]; int n = 0;
    while (c.available() && n < static_cast<int>(sizeof buf) - 1) buf[n++] = static_cast<char>(c.read());
    buf[n] = '\0';
    bool hit = false;
    for (int i = 0; i + 5 <= n && !hit; ++i) hit = strncasecmp(buf + i, "estop", 5) == 0;
    if (hit) { d_.estop->trip(EstopLatch::Source::Web, millis()); ++estopHits_; }
    d_.console->printf("ESTOP PORT from %s: %s", c.remoteIP().toString().c_str(), hit ? "latch" : "ignored (no 'estop' in the request)");
    const char* body = hit ? "{\"ok\":true,\"msg\":\"E-STOP latched\"}" : "{\"ok\":false,\"err\":\"not an estop\"}";
    c.printf("HTTP/1.1 %d %s\r\nContent-Type: application/json\r\nAccess-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: %d\r\n\r\n%s",
             hit ? 200 : 400, hit ? "OK" : "Bad Request", static_cast<int>(std::strlen(body)), body);
    c.stop();
}

bool Net::disarmed() {
    Snapshot s; if (!d_.pub->read(s)) return false;
    return !s.enabled && s.activeJob == JobKind::None;
}

// ---------------------------------------------------------------- station (home network)

void Net::setPortal(bool want) {
    if (want == portalUp_) return;
    if (want) { dns_.setErrorReplyCode(DNSReplyCode::NoError); dns_.start(53, "*", WiFi.softAPIP()); }
    else dns_.stop();
    portalUp_ = want;
}

void Net::serviceSta() {
    if (staSsid_[0] == '\0') return;
    if (staEvent_.exchange(false)) {
        if (staState_.load() == 2) {
            staBackoffMs_ = 15000;
            d_.console->printf("WIFI joined \"%s\": http://%s.local  (%s, %d dBm); the AP stays up too", staSsid_, kHost, WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
        } else {
            d_.console->printf("WIFI not on \"%s\" (reason %u); retry in %lus, the AP is still up", staSsid_, (unsigned)staReason_.load(), (unsigned long)(staBackoffMs_ / 1000));
            staNextTryMs_ = millis() + staBackoffMs_;
            staBackoffMs_ = staBackoffMs_ >= 300000 ? 300000 : staBackoffMs_ * 2;
        }
    }
    setPortal(staState_.load() != 2);
    if (staState_.load() == 2) return;
    if (static_cast<int32_t>(millis() - staNextTryMs_) < 0) return;
    if (WiFi.softAPgetStationNum() > 0) {         // somebody is using the AP: a scan would disturb them
        if (!staPauseLogged_) { staPauseLogged_ = true; d_.console->line("WIFI home-network retry paused while a phone is on the AP"); }
        staNextTryMs_ = millis() + 30000;
        return;
    }
    staPauseLogged_ = false;
    staState_.store(1);
    WiFi.begin(staSsid_, staPass_[0] ? staPass_ : nullptr);
    staNextTryMs_ = millis() + (staBackoffMs_ > 20000 ? staBackoffMs_ : 20000);   // a wedged join cannot wait forever
}

// ---------------------------------------------------------------- OTA (IDE / arduino-cli network port)

void Net::setupOta() {
    ArduinoOTA.setHostname(kHost);
    ArduinoOTA.setPassword(d_.settings->apPass);
    ArduinoOTA.onStart([]() { Net* n = gNetSelf; n->d_.sup->setHoldIntake(MotionSupervisor::kHoldOta, true); n->server_.stop(); n->otaPct_.store(0); });
    ArduinoOTA.onProgress([](unsigned int done, unsigned int total) { if (total) gNetSelf->otaPct_.store(static_cast<int>(done * 100 / total)); });
    ArduinoOTA.onEnd([]() { gNetSelf->otaPct_.store(100); });
    ArduinoOTA.onError([](ota_error_t e) { Net* n = gNetSelf; n->otaPct_.store(-2 - static_cast<int>(e)); n->d_.sup->setHoldIntake(MotionSupervisor::kHoldOta, false); n->server_.begin(); });
    ArduinoOTA.begin();
}

// loop() prints OTA progress so the message goes through the console (Serial + log ring) from one task
void Net::otaProgressToLog() {
    int p = otaPct_.load();
    if (p == otaLoggedPct_) return;
    if (p >= 0 && (p == 0 || p == 100 || p / 10 != otaLoggedPct_ / 10)) d_.console->printf("OTA %d%%%s", p, p == 100 ? " done, restarting" : p == 0 ? " (motors held)" : "");
    else if (p < -1) d_.console->printf("OTA FAILED (%d); the old firmware is intact", -(p + 2));
    otaLoggedPct_ = p;
}

// ---------------------------------------------------------------- HTTP helpers

void Net::sendJson(int code, const char* body) {
    handledSince_ = true;
    server_.sendHeader("Cache-Control", "no-store");
    server_.sendHeader("Access-Control-Allow-Origin", "*");
    server_.send(code, "application/json", body);
}
void Net::ok(const char* msg) {
    char b[160]; JsonWriter j(b, sizeof b); j.beginObject(); j.kv("ok", true); if (msg) j.kv("msg", msg); j.endObject(); sendJson(200, b);
}
void Net::fail(int code, const char* err, const char* msg) {
    char b[200]; JsonWriter j(b, sizeof b); j.beginObject(); j.kv("ok", false); j.kv("err", err); if (msg) j.kv("msg", msg); j.endObject(); sendJson(code, b);
}

// A phone asking whether there is internet here gets a yes, not the page (core/NetProbe.h).
bool Net::answerProbe() {
    ProbeReply r = netProbeReply(server_.hostHeader().c_str(), server_.uri().c_str(), server_.header("User-Agent").c_str());
    if (r.code == 0) return false;
    handledSince_ = true;
    server_.sendHeader("Cache-Control", "no-store");
    server_.send(r.code, r.mime, r.body);
    return true;
}

void Net::registerRoutes() {
    // the page: gzipped PROGMEM, revalidated by ETag so an OTA never leaves a stale page in a phone
    for (unsigned int i = 0; i < WEB_ASSET_COUNT; ++i) {
        const WebAsset& a = WEB_ASSETS[i];
        auto serve = [this, &a]() {
            if (answerProbe()) return;
            handledSince_ = true;
            String etag = String("\"" WEB_ASSETS_BUILD "-") + a.len + "\"";
            server_.sendHeader("ETag", etag); server_.sendHeader("Cache-Control", "no-cache");
            if (server_.header("If-None-Match") == etag) { server_.send(304, a.mime, ""); return; }
            server_.sendHeader("Content-Encoding", "gzip");
            server_.send_P(200, a.mime, reinterpret_cast<const char*>(a.data), a.len);
        };
        server_.on(a.path, HTTP_GET, serve);
        if (std::strcmp(a.path, "/") == 0) server_.on("/index.html", HTTP_GET, serve);
    }
    server_.on("/favicon.ico", HTTP_GET, [this]() { server_.send(204, "text/plain", ""); });
    server_.on("/api/state", HTTP_GET, [this]() { handleState(); });
    server_.on("/api/cmd", HTTP_POST, [this]() { handleCmd(); });
    server_.on("/api/config", HTTP_GET, [this]() { handleConfigGet(); });
    server_.on("/api/config", HTTP_POST, [this]() { handleConfigPost(); });
    server_.on("/api/log", HTTP_GET, [this]() { handleLog(); });
    // E-STOP: no auth, no rate limit, any method; it latches before this handler returns
    auto estop = [this]() { d_.estop->trip(EstopLatch::Source::Web, millis()); ++webEstops_; d_.console->printf("ESTOP WEB from %s", server_.client().remoteIP().toString().c_str()); ok("E-STOP latched"); };
    server_.on("/api/estop", HTTP_POST, estop);
    server_.on("/api/estop", HTTP_GET, estop);
    server_.on("/api/estop/reset", HTTP_POST, [this]() { bool was = d_.estop->release(millis()); ok(was ? "E-STOP released" : "E-STOP was not latched"); });
    server_.on("/api/stop", HTTP_POST, [this]() { if (!d_.lines->push("!STOP", static_cast<uint8_t>(ReqSource::Web))) fail(503, "busy"); else ok("Stopping"); });
    server_.on("/api/restart", HTTP_POST, [this]() { if (!d_.lines->push("#PRESTART", static_cast<uint8_t>(ReqSource::Web))) fail(503, "busy"); else ok("Restarting"); });
    // Rescue hold-to-jog: every call renews the 2 s lease; start=1 also queues the jog itself
    server_.on("/api/jog", HTTP_POST, [this]() { handleJog(); });
    server_.on("/api/jog/stop", HTTP_POST, [this]() { if (d_.q) d_.q->jogRelease(millis()); ok(); });
    server_.on("/update", HTTP_POST, [this]() { handleUpdateDone(); }, [this]() { handleUpdateUpload(); });
    server_.onNotFound([this]() {
        if (answerProbe()) return;
        String uri = server_.uri();
        if (uri.startsWith("/api/")) { fail(404, "unknown", "no such endpoint"); return; }
        server_.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);   // any other name or path typed on the board's own network lands on the page
        server_.send(302, "text/plain", "");
    });
}

void Net::handleState() {
    Snapshot s; if (!d_.pub->read(s)) { fail(503, "busy"); return; }
    JsonWriter j(json_, sizeof json_);
    j.beginObject();
    j.kv("fw", UPPITY_FW_VERSION); j.kv("up", static_cast<unsigned long>(millis() / 1000));
    j.kv("state", stateName(static_cast<int>(s.state)));
    j.key("lifter"); j.beginObject(); j.kv("ticks", static_cast<long>(s.lifterTicks)); j.kv("pct", static_cast<int>(s.lifterPct)); j.kv("travel", static_cast<long>(s.lifterTravel)); j.kv("conf", lifterConfName(static_cast<int>(s.lifterConf))); j.endObject();
    j.key("rotary"); j.beginObject(); j.kv("ticks", static_cast<long>(s.rotaryTicks)); j.kv("deg", static_cast<int>(s.rotaryDeg)); j.kv("conf", homeConfName(static_cast<int>(s.homeConf))); j.kv("prov", homeProvName(static_cast<int>(s.homeProv))); j.kvf("tpr", s.ticksPerRev, 1); j.kv("off", s.rotaryDisabled); j.endObject();
    j.key("limits"); j.beginObject(); j.kv("top", s.topLimit); j.kv("bot", s.bottomLimit); j.kv("home", s.homeSwitch); j.endObject();
    j.key("diag"); j.beginObject(); j.kv("lifter", s.lifterDiag); j.kv("rotary", s.rotaryDiag); j.endObject();
    j.key("out"); j.beginObject(); j.kv("lifter", static_cast<int>(s.lifterOut)); j.kv("rotary", static_cast<int>(s.rotaryOut)); j.endObject();
    j.kv("enabled", s.enabled); j.kv("estop", s.estop); j.kv("estopSource", EstopLatch::sourceName(static_cast<EstopLatch::Source>(s.estopSource)));
    j.kv("faults", static_cast<unsigned long>(s.faults));
    j.kv("job", jobName(static_cast<int>(s.activeJob))); j.kv("jobId", static_cast<unsigned long>(s.activeJobId));
    j.kv("program", jobName(static_cast<int>(s.activeProgram))); j.kv("phase", static_cast<int>(s.jobPhase)); j.kv("detail", static_cast<int>(s.jobDetail));
    j.kv("alignment", s.alignmentSuspect ? "suspect" : "ok"); j.kv("commissioning", s.commissioning);
    j.key("last"); j.beginObject(); j.kv("job", jobName(static_cast<int>(s.lastJob))); j.kv("result", resultName(static_cast<int>(s.lastResult))); j.kv("reason", reasonName(s.lastReason)); j.kv("id", static_cast<unsigned long>(s.lastProgramId)); j.endObject();
    j.kv("override", static_cast<unsigned long>(s.overrideRemainingMs / 1000));
    j.kv("commissioned", static_cast<int>(d_.settings->commissioned));   // 0 locked, 1 bench unlock, 2 commissioned (the snapshot only knows locked or not)
    j.key("tick"); j.beginObject(); j.kv("maxUs", static_cast<unsigned long>(s.cycleUsMax)); j.kv("late", static_cast<unsigned long>(s.lateTicks)); j.endObject();
    d_.console->writeStateJson(j);
    j.kv("log", static_cast<unsigned long>(d_.log->total()));
    j.key("wifi"); writeWifiJson(j);
    j.endObject();
    if (j.overflowed()) { fail(500, "overflow"); return; }
    sendJson(200, json_);
}

void Net::writeWifiJson(JsonWriter& j) {
    j.beginObject();
    j.kv("ap", apSsid_); j.kv("apDefault", apDefault_); j.kv("clients", static_cast<int>(apClients_.load()));
    uint8_t st = staState_.load();
    j.kv("sta", meshOn_ ? "mesh" : staSsid_[0] == '\0' ? "off" : st == 2 ? "up" : st == 1 ? "joining" : "down");
    j.kv("ssid", staSsid_);
    j.kv("estopPort", 81); j.kv("estopHits", static_cast<unsigned long>(estopHits_)); j.kv("webEstops", static_cast<unsigned long>(webEstops_)); j.kv("stalled", static_cast<unsigned long>(stalledDropped_));
    j.kv("ip", st == 2 ? WiFi.localIP().toString().c_str() : WiFi.softAPIP().toString().c_str());
    j.kv("rssi", st == 2 ? static_cast<int>(WiFi.RSSI()) : 0);
    j.kv("host", kHost);
    j.kv("memFree", static_cast<unsigned long>(ESP.getFreeHeap())); j.kv("memLow", static_cast<unsigned long>(ESP.getMinFreeHeap())); j.kv("memMax", static_cast<unsigned long>(ESP.getMaxAllocHeap()));
    j.endObject();
}

void Net::printStatus(TextSink& out) {
    if (!up_) { out.line("WIFI=off"); return; }
    uint8_t st = staState_.load();
    out.printf("WIFI=ap \"%s\" %s clients=%u  home=%s%s%s  http://%s.local  estopPort=81 hits=%lu webEstops=%lu stalledDropped=%lu", apSsid_, WiFi.softAPIP().toString().c_str(), (unsigned)apClients_.load(),
               meshOn_ ? "(not used: mesh on)" : staSsid_[0] ? staSsid_ : "(none)", st == 2 ? " up " : st == 1 ? " joining" : staSsid_[0] ? " down" : "",
               st == 2 ? WiFi.localIP().toString().c_str() : "", kHost, static_cast<unsigned long>(estopHits_), static_cast<unsigned long>(webEstops_), static_cast<unsigned long>(stalledDropped_));
    out.printf("MEM=free %lu lowest %lu largest %lu (bytes; lowest since boot)", static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<unsigned long>(ESP.getMinFreeHeap()), static_cast<unsigned long>(ESP.getMaxAllocHeap()));
}

// POST /api/jog axis=l|r dir=1|-1 [pct=0..100] [start=1]. The lease is renewed here, at once
// (an atomic, safe from this task); the jog job itself is queued as a "#PJOG" line so loop()
// can end random mode and clear a chain first, and so it lands in the log like everything else.
// The page renews every 500 ms while the button is held; 2 s without a renewal stops the motor,
// which is also what happens when the radio drops out mid-jog.
void Net::handleJog() {
    String axis = server_.arg("axis"), dir = server_.arg("dir");
    long pct = server_.hasArg("pct") ? server_.arg("pct").toInt() : 0;
    char a = axis.length() ? static_cast<char>(toupper(axis[0])) : 0;
    if ((a != 'L' && a != 'R') || (dir != "1" && dir != "-1") || pct < 0 || pct > 100 || !d_.q) { fail(400, "invalid", "axis=l|r dir=1|-1 pct=0..100"); return; }
    d_.q->jogKeepalive(millis());
    if (server_.arg("start") == "1") {
        char line[24]; std::snprintf(line, sizeof line, "#PJOG%c%c%ld", a, dir == "1" ? '+' : '-', pct);
        if (!d_.lines->push(line, static_cast<uint8_t>(ReqSource::Web))) { fail(503, "busy", "command queue full"); return; }
    }
    ok();
}

// ":P..."/"#P..." lines from the page go to loop() like any other serial source
void Net::handleCmd() {
    String line = server_.hasArg("line") ? server_.arg("line") : server_.arg("plain");
    line.trim();
    if (line.length() == 0 || line.length() > 200 || (line[0] != ':' && line[0] != '#')) { fail(400, "invalid", "a command starts with :P or #P"); return; }
    if (!d_.lines->push(line.c_str(), static_cast<uint8_t>(ReqSource::Web))) { fail(503, "busy", "command queue full"); return; }
    ok();
}

void Net::handleConfigGet() {
    const Settings& s = *d_.settings;
    JsonWriter j(json_, sizeof json_);
    j.beginObject();
    for (int i = 0; i < kSettingKeyCount; ++i) j.kv(kSettingKeys[i].name, static_cast<long>(kSettingKeys[i].get(s)));
    for (int i = 0; i < kStringKeyCount; ++i) { const StringKey& k = kStringKeys[i]; if (k.secret) j.kv(k.name, stringField(s, k)[0] ? "(set)" : ""); else j.kv(k.name, stringField(s, k)); }
    j.kv("apSsid", apSsid_);
    const Calibration& c = d_.console->calibration();
    j.key("cal"); j.beginObject(); j.kv("valid", c.valid != 0); j.kv("applies", calibrationApplies(s, c)); j.kv("travel", static_cast<long>(c.travel)); j.kv("minUp", static_cast<long>(c.minUp)); j.kv("minDown", static_cast<long>(c.minDown)); j.kv("motor", static_cast<long>(c.motor)); j.endObject();
    j.key("pw"); d_.console->writePowersJson(j);
    j.kv("fw", UPPITY_FW_VERSION); j.kv("build", Console::buildId());
    j.endObject();
    if (j.overflowed()) { fail(500, "overflow"); return; }
    sendJson(200, json_);
}

void Net::handleConfigPost() {
    String key = server_.arg("key"), value = server_.arg("value");
    key.trim(); key.toUpperCase();
    if (key.length() == 0 || key.length() > 12) { fail(400, "invalid", "key"); return; }
    for (unsigned i = 0; i < key.length(); ++i) if (key[i] < 'A' || key[i] > 'Z') { fail(400, "invalid", "key"); return; }
    String line = "#P" + key + "=" + value;
    if (line.length() > 200 || !d_.lines->push(line.c_str(), static_cast<uint8_t>(ReqSource::Web))) { fail(503, "busy"); return; }
    ok();
}

// GET /api/log?since=<offset>|tail  -> {"from":n,"next":m,"text":"..."}
void Net::handleLog() {
    String since = server_.arg("since");
    uint32_t total = d_.log->total();
    uint32_t from = since == "tail" || since.length() == 0 ? (total > 2048 ? total - 2048 : 0) : static_cast<uint32_t>(strtoul(since.c_str(), nullptr, 10));
    // 3000 bytes fit the 6 KB answer unless they are mostly control characters (6 bytes each once
    // escaped: line noise on the command UART is echoed as INVALID=...); then a 1000-byte chunk, which
    // always fits, so the page never gets stuck on a chunk it cannot read (code review 2026-10)
    for (size_t chunk : { static_cast<size_t>(3000), static_cast<size_t>(1000) }) {
        uint32_t actual = from;
        size_t n = d_.log->read(from, logBuf_, chunk, &actual);
        logBuf_[n] = '\0';
        JsonWriter j(logJson_, sizeof logJson_);
        j.beginObject(); j.kv("from", static_cast<unsigned long>(actual)); j.kv("next", static_cast<unsigned long>(actual + n)); j.kv("text", logBuf_); j.endObject();
        if (!j.overflowed()) { sendJson(200, logJson_); return; }
    }
    fail(500, "overflow");
}

// ---------------------------------------------------------------- web OTA (POST /update, app .bin)

void Net::handleUpdateUpload() {
    handledSince_ = true;                         // an upload in progress is never a stalled client
    HTTPUpload& up = server_.upload();
    if (up.status == UPLOAD_FILE_START) {
        otaRefused_ = !disarmed(); otaFailed_ = false;
        if (otaRefused_) return;
        d_.sup->setHoldIntake(MotionSupervisor::kHoldOta, true);
        otaPct_.store(0);
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) { otaFailed_ = true; }
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (otaRefused_ || otaFailed_) return;
        if (Update.write(up.buf, up.currentSize) != up.currentSize) otaFailed_ = true;
        else { size_t done = Update.progress(), total = Update.size(); if (total) otaPct_.store(static_cast<int>(done * 100 / total)); }
    } else if (up.status == UPLOAD_FILE_END) {
        if (otaRefused_ || otaFailed_) { if (!otaRefused_) Update.abort(); return; }
        if (!Update.end(true)) otaFailed_ = true; else otaPct_.store(100);
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        // The client went away mid-upload (phone locked, WiFi dropped, tab closed). WebServer then
        // skips handleUpdateDone, so the hold is released here, or nothing would move until the next
        // settings save released it and the stale queued requests ran (code review 2026-10).
        if (!otaRefused_) { Update.abort(); d_.sup->setHoldIntake(MotionSupervisor::kHoldOta, false); otaPct_.store(-2); }
        otaFailed_ = true;
    }
}

void Net::handleUpdateDone() {
    if (otaRefused_) { fail(409, "armed", "update refused: a motor is enabled or a job is running"); return; }
    if (otaFailed_ || Update.hasError()) { d_.sup->setHoldIntake(MotionSupervisor::kHoldOta, false); otaPct_.store(-2); fail(500, "update", "update failed; the old firmware is intact"); return; }
    ok("Update written, restarting");
    delay(300);
    ESP.restart();
}

} // namespace uppity
#endif
