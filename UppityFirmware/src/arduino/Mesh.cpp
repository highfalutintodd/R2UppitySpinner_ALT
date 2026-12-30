#ifdef ARDUINO
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <WCB_Client.h>
#include "Mesh.h"
#include "Net.h"
#include "Console.h"
#include "../../Version.h"

namespace uppity {

namespace {
Mesh* gMeshSelf = nullptr;                        // for the library's plain-function callbacks
Mesh::Queue* gMeshLines = nullptr;
EstopLatch* gMeshEstop = nullptr;
std::atomic<uint32_t>* gRx = nullptr;
}

// ---------------------------------------------------------------- bring-up

bool Mesh::begin(const Deps& d) {
    d_ = d;
    const Settings& s = *d_.settings;
    if (!s.meshEnabled) { d_.console->line("MESH=off (#PMESH1 and #PRESTART to join the WCB mesh; or Setup -> Mesh on the page)"); return false; }
    if (const char* missing = meshMissing(s)) { d_.console->printf("MESH=not started: it still needs %s", missing); return false; }
    uint8_t oct2 = 0, oct3 = 0;
    parseMeshMac(s.meshMac, oct2, oct3);
    id_ = s.meshId; qty_ = s.meshQty;
    gMeshSelf = this; gMeshLines = d_.lines; gMeshEstop = d_.estop; gRx = &rx_;
    client_ = new WCB_Client(oct2, oct3, s.meshPass, s.meshQty, s.meshId, onCommand, onStatus);
    client_->setMeshChannel(s.meshChannel);
    client_->setChecksum(s.meshCrc != 0);
    client_->setAutoJoin(false);                  // the library would write learned WCBs to flash itself; only Persist writes flash
    client_->setIdentity(s.meshName[0] ? s.meshName : kMeshDeviceName, UPPITY_FW_VERSION, "v4", kMeshDeviceTags);   // the WCBs learn this id from it
    client_->enableSpecialPeer(kMeshControllerId); // Sabé: positions and faults go to it directly
    // Channel sync (WCB 7.1+): follow the mesh when it moves, but never lead it and never leave it to
    // look for a missing board while anyone is in earshot (MeshStrayWatch). Rank 255 is exactly that.
    client_->setChanSyncRank(255);
    client_->onChannelMove(onChannelMove);
    client_->onTxStall(onTxStall);
    client_->setTxWatchdog(true);                 // notices when the WCBs stop hearing this board, and restarts ESP-NOW
    bool ok = client_->begin();
    WiFi.setSleep(false);                         // modem sleep misses ESP-NOW packets
    if (!ok) {
        d_.console->line("MESH=FAILED to start (WCB_Client::begin; its own line above says why). The board runs on without it.");
        delete client_; client_ = nullptr; gMeshSelf = nullptr; failed_ = true;
        return false;
    }
    reporter_.start(millis(), s.meshHbS);
    d_.console->printf("MESH=joined as id %u (%u WCBs, octets %s, channel %u, checksum %s); &PERI,HB to the controller (%u) every %us; the home network is not used while the mesh is on",
                       s.meshId, s.meshQty, s.meshMac, s.meshChannel, s.meshCrc ? "on" : "off", kMeshControllerId, s.meshHbS);
    if (s.meshId > s.meshQty) d_.console->printf("MESH note: id %u is above the WCBs' quantity %u, so they reach it once they have learned it from its adverts (a minute or two after boot)", s.meshId, s.meshQty);
    return true;
}

// ---------------------------------------------------------------- the mesh's channel

bool Mesh::onChannelMove(uint8_t channel) {
    Mesh* m = gMeshSelf;
    if (!m) return false;
    m->d_.console->printf("MESH the mesh is moving to channel %u: the board's own WiFi goes with it (a joined phone reconnects by itself)", channel);
    m->d_.console->meshChannelMoved(channel);     // saved at the next moment the motors are off
    m->mover_.begin(channel, millis());
    m->serviceChannel(millis(), false);           // the switch is now: everyone else changes at this instant
    return true;
}

void Mesh::onTxStall(uint8_t level, uint32_t stalledMs) {
    if (!gMeshSelf) return;
    if (level == 0) gMeshSelf->d_.console->printf("MESH the WCBs hear this board again (after %lu s)", static_cast<unsigned long>(stalledMs / 1000));
    else gMeshSelf->d_.console->printf("MESH the WCBs have not answered this board for %lu s: %s", static_cast<unsigned long>(stalledMs / 1000),
                                       level == 1 ? "its radio link was restarted" : "restarting the radio link did not help; #PRESTART may, once the periscope is put away");
}

void Mesh::serviceChannel(Ms now, bool motorsIdle) {
    uint8_t radio = 0; wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
    esp_wifi_get_channel(&radio, &second);
    uint8_t to = mover_.target();
    switch (mover_.tick(now, radio)) {
        case MeshChannelMover::Act::MoveAp:
            if (!d_.net || !d_.net->moveAp(to)) d_.console->printf("MESH the board's own WiFi did not move to channel %u; trying again", to);
            client_->setMeshChannel(to);
            break;
        case MeshChannelMover::Act::Arrived:
            client_->setMeshChannel(to);          // tells the library it has arrived
            d_.console->printf("MESH on channel %u with the mesh; nothing was restarted", to);
            break;
        case MeshChannelMover::Act::Restart:
            d_.console->printf("MESH could not move to channel %u live (the radio is on %u): restarting onto it once nothing is moving. Until then the mesh cannot reach this board", to, radio);
            d_.console->restartWhenIdle("mesh channel");
            break;
        default: break;
    }
    if (!mover_.moving() && stray_.tick(now, hearsAnyone(), motorsIdle)) {
        d_.console->line("MESH no WCB heard for a while: looking for the mesh on the other channels (about 2 s)");
        client_->chanSyncSearchNow();
    }
}

void Mesh::moveMesh(uint8_t channel) {
    if (!client_) { d_.console->line("MESHMOVE=refused (the mesh is not running)"); return; }
    String why;
    if (client_->chanSyncMove(channel, &why)) d_.console->printf("MESHMOVE=moving the mesh to channel %u in 1.5 s. WCBs older than 7.1 stay where they are", channel);
    else d_.console->printf("MESHMOVE=refused (%s)", why.c_str());
}

// ---------------------------------------------------------------- radio task

// Runs in the WiFi task. The latch first, exactly as the serial ports do it, then a copy for loop().
void Mesh::onCommand(uint8_t sender, const char* text) {
    if (!text) return;
    if (gRx) gRx->fetch_add(1);
    if (gMeshSelf) { gMeshSelf->lastRxMs_.store(millis()); gMeshSelf->lastFrom_.store(sender); }
    if (meshWantsEstop(text)) {                    // first, on the raw text: an E-STOP inside anything still latches
        if (gMeshEstop) gMeshEstop->trip(EstopLatch::Source::Mesh, millis());
        if (gMeshSelf) gMeshSelf->estops_.fetch_add(1);
    }
    char line[Mesh::kLineMax];
    if (!meshCleanLine(text, line, sizeof line)) { if (gMeshSelf) gMeshSelf->dropped_.fetch_add(1); return; }   // too long, or more than one line
    if (gMeshLines && classifyMesh(line) != MeshMsg::Foreign) gMeshLines->push(line, sender);   // other boards' traffic is not even copied
}

void Mesh::onStatus(uint8_t id, bool online) {
    if (!gMeshSelf || id == 0 || id > 31) return;
    uint32_t bit = 1u << id;
    if (online) gMeshSelf->online_.fetch_or(bit); else gMeshSelf->online_.fetch_and(~bit);
}

// ---------------------------------------------------------------- loop()

void Mesh::loop(Ms now) {
    if (!client_) return;
    client_->update();
    char l[208]; uint8_t sender = 0;
    while (d_.lines->pop(l, sizeof l, &sender)) handle(l, sender, now);
    uint32_t on = online_.load();
    if (on != loggedOnline_) {
        for (uint8_t id = 1; id < 32; ++id) {
            uint32_t bit = 1u << id;
            if ((on ^ loggedOnline_) & bit) d_.console->printf("MESH %s%u %s", id == kMeshControllerId ? "controller " : "WCB", id, on & bit ? "online" : "offline");
        }
        loggedOnline_ = on;
    }
    Snapshot s;
    bool have = d_.pub->read(s);
    serviceChannel(now, have && !s.enabled && s.activeJob == JobKind::None);
    if (have) reporter_.tick(s, now, now / 1000, UPPITY_FW_VERSION, *this);
    sendPaced(now);
}

void Mesh::handle(const char* text, uint8_t sender, Ms now) {
    char b[kMeshPacketMax + 1];
    MeshMsg m = classifyMesh(text);
    switch (m) {
        case MeshMsg::Line: {
            ++ours_;
            const char* p = text; while (*p == ' ') ++p;          // the dispatcher reads the first character
            bool forUs = p[0] && p[1] == 'P';                     // ":P…" / "#P…"; other boards' lines are not logged
            uint32_t dupsBefore = d_.disp->droppedDuplicates();
            d_.disp->handleLine(p, ReqSource::Mesh, now);         // the same filter as every port: other boards' lines are silent, duplicates run once
            bool dup = d_.disp->droppedDuplicates() != dupsBefore;
            // a "#P" line is logged without its text: it could carry a password
            if (forUs) d_.console->printf("MESH %s from %u%s", p[0] == ':' ? p : "#P line", sender, dup ? " (a duplicate of the same line on the serial bus: ran once)" : "");
            break;
        }
        case MeshMsg::Estop:
            d_.console->printf("MESH &ESTOP from %u: E-STOP latched (release: the page's Reset, #PRESUME, or &ESTOP,RESET)", sender);
            if (formatMeshAck(b, sizeof b, m) > 0) toController(b, false);
            break;
        case MeshMsg::StopAll:
            d_.console->printf("MESH ?STOP from %u: E-STOP latched", sender);      // the WCBs' own verb: no answer
            break;
        case MeshMsg::EstopReset:
            if (d_.estop->release(now)) d_.console->printf("ESTOP=released (mesh &ESTOP,RESET from %u)", sender);
            if (formatMeshAck(b, sizeof b, m) > 0) toController(b, false);
            break;
        case MeshMsg::Disable:
            d_.console->stopAll("mesh &DISABLE");
            if (formatMeshAck(b, sizeof b, m) > 0) toController(b, false);
            break;
        case MeshMsg::Status: {
            Snapshot s;
            if (d_.pub->read(s)) reporter_.burst(s, now, now / 1000, UPPITY_FW_VERSION, *this);
            if (formatMeshAck(b, sizeof b, m) > 0) toController(b, false);
            break;
        }
        case MeshMsg::Hello:
            if (formatMeshHello(b, sizeof b, UPPITY_FW_VERSION) > 0) toController(b, false);
            break;
        case MeshMsg::Foreign: default:
            ++foreign_;
            break;
    }
}

void Mesh::sendPaced(Ms now) {
    txPacer_.service(now, [this](const char* t) {
        if (!client_->sendToSpecialPeer(t, false)) ++txFail_;   // telemetry: the next one supersedes a lost one
    });
}

// The only way text leaves this board. esp_now_send() accepts a packet for a registered peer whether
// or not it is on the air, so a controller that is not there is a plain "not sent" here.
bool Mesh::toController(const char* text, bool ensured) {
    if (!client_ || !client_->isSpecialPeerOnline()) return false;
    if (!ensured) {                               // queued and spaced (MeshTxPacer): a lone line still leaves at once
        bool queued = txPacer_.push(text);
        sendPaced(millis());
        return queued;
    }
    bool ok = client_->sendToSpecialPeer(text, true);
    if (!ok) ++txFail_;
    return ok;
}

// ---------------------------------------------------------------- status

MeshBoardFacts Mesh::facts(uint8_t id) const {
    MeshBoardFacts f; f.id = id; f.self = id_; f.qty = qty_;
    f.heartbeat = (online_.load() >> id) & 1;
    f.advertised = client_ && client_->getNeighbor(id) != nullptr;
    f.heard = client_ && client_->heardLately(id);
    return f;
}

bool Mesh::hearsAnyone() const {
    for (uint8_t id = 1; id <= WCB_MAX_BOARDS; ++id) {
        const WCBNeighbor* nb = client_->getNeighbor(id);
        if (meshBoardInEarshot(facts(id), nb ? elapsed(millis(), nb->lastSeenMs) : 0)) return true;
    }
    return false;
}

void Mesh::printStatus(TextSink& out) {
    const Settings& s = *d_.settings;
    if (!client_) {
        const char* missing = meshMissing(s);
        if (!s.meshEnabled) out.line("MESH=off");
        else if (missing) out.printf("MESH=not running: it needs %s", missing);
        else out.line(failed_ ? "MESH=not running: it failed to start (the boot log says why)" : "MESH=not running: #PRESTART starts it");
        return;
    }
    uint32_t on = online_.load(); int wcbs = 0;
    for (uint8_t id = 1; id <= qty_; ++id) if (on & (1u << id)) ++wcbs;
    uint32_t lastRx = lastRxMs_.load();
    out.printf("MESH=on id=%u channel=%u wcbs=%d/%u online controller=%s neighbours=%u rx=%lu ours=%lu foreign=%lu dropped=%lu estops=%lu hb=%lu lastHb=%s lastRx=%s txFail=%lu txDropped=%lu",
               id_, client_->currentChannel(), wcbs, qty_, on & (1u << kMeshControllerId) ? "online" : "not seen", client_->neighborCount(),
               static_cast<unsigned long>(rx_.load()), static_cast<unsigned long>(ours_), static_cast<unsigned long>(foreign_), static_cast<unsigned long>(dropped_.load()), static_cast<unsigned long>(estops_.load()),
               static_cast<unsigned long>(reporter_.heartbeatsSent()),
               reporter_.heartbeatsSent() ? (String(elapsed(millis(), reporter_.lastHeartbeatMs()) / 1000) + "s ago").c_str() : "never",
               lastRx ? (String(elapsed(millis(), lastRx) / 1000) + "s ago from " + String(lastFrom_.load())).c_str() : "never", static_cast<unsigned long>(txFail_), static_cast<unsigned long>(txPacer_.dropped()));
    for (uint8_t id = 1; id <= WCB_MAX_BOARDS; ++id) {
        MeshBoardFacts f = facts(id);
        if (!meshBoardListed(f)) continue;
        const WCBNeighbor* nb = client_->getNeighbor(id);
        char name[25], fw[28]; meshCleanName(nb ? nb->name : "", name, sizeof name); meshCleanName(nb ? nb->fw : "", fw, sizeof fw);
        out.printf("MESHBOARD=%u %s name='%s' fw='%s'", id, meshBoardOnline(f) ? "online" : "offline", name, fw);
    }
}

void Mesh::writeJson(JsonWriter& j) {
    const Settings& s = *d_.settings;
    j.beginObject();
    j.kv("enabled", s.meshEnabled != 0);
    j.kv("on", client_ != nullptr);
    { const char* missing = meshMissing(s); j.kv("missing", missing ? missing : ""); }
    j.kv("failed", failed_);
    j.kv("dropped", static_cast<unsigned long>(dropped_.load()));
    j.kv("id", static_cast<int>(client_ ? id_ : s.meshId)); j.kv("qty", static_cast<int>(client_ ? qty_ : s.meshQty)); j.kv("chan", static_cast<int>(s.meshChannel));
    if (client_) {
        // one row a board, kept short: [number, online, is a client device, name, firmware]
        j.key("boards"); j.beginArray();
        for (uint8_t id = 1; id <= WCB_MAX_BOARDS; ++id) {
            MeshBoardFacts f = facts(id);
            if (!meshBoardListed(f)) continue;
            const WCBNeighbor* nb = client_->getNeighbor(id);
            char name[25], fw[28]; meshCleanName(nb ? nb->name : "", name, sizeof name); meshCleanName(nb ? nb->fw : "", fw, sizeof fw);
            j.beginArray(); j.num(id); j.num(meshBoardOnline(f)); j.num(nb && nb->isClient); j.str(name); j.str(fw); j.endArray();
        }
        j.endArray();
        j.kv("rx", static_cast<unsigned long>(rx_.load())); j.kv("ours", static_cast<unsigned long>(ours_)); j.kv("estops", static_cast<unsigned long>(estops_.load()));
        j.kv("hb", static_cast<unsigned long>(reporter_.heartbeatsSent()));
        j.kv("lastHbS", static_cast<long>(reporter_.heartbeatsSent() ? elapsed(millis(), reporter_.lastHeartbeatMs()) / 1000 : -1));
        uint32_t lastRx = lastRxMs_.load();
        j.kv("lastRxS", static_cast<long>(lastRx ? elapsed(millis(), lastRx) / 1000 : -1)); j.kv("lastFrom", static_cast<int>(lastFrom_.load()));
        j.kv("txFail", static_cast<unsigned long>(txFail_));
    }
    j.endObject();
}

} // namespace uppity
#endif
