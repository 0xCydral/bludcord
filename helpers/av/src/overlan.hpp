// Overlan as it shows itself from outside: the snapshot of the local service, read over its named
// pipe (Windows) or Unix socket (Linux). Only the one request that asks for it is ever sent. Chat,
// invitations and the addresses of the outside world are not kept.
#pragma once
#include <cstdint>
#include <mutex>
#include <condition_variable>
#include <string>
#include <thread>
#include <vector>

namespace overlan {

struct Member {
    uint32_t node_id = 0;
    std::string name, address;  // overlay IPv4 in dotted form
    bool online = false;
    std::string path;           // "direct", "relay", "shortcut" or empty
    bool has_rtt = false, has_loss = false, has_jitter = false;
    int rtt_ms = 0, loss_pct = 0, jitter_ms = 0;
};

struct Snapshot {
    std::string service_version, status, network_name;
    bool has_self = false;
    uint32_t self_id = 0;
    std::string self_name, self_address;
    std::vector<Member> members;

    // Connected, with an overlay address of our own: what is needed to be found.
    bool usable() const { return status == "connected" && has_self && !self_address.empty(); }
    const Member* at(const std::string& address) const;
    const Member* by_id(uint32_t node_id) const;
};

// The installed service's endpoint; with KREW_AV_TEST=1 only what KREW_AV_TEST_OVERLAN names, or none.
std::string endpoint();
// One snapshot, read now. False when the service is not there, speaks another version or says
// anything unexpected; `why` (for a log line, never for the user) says which.
bool read(Snapshot& out, std::string* why = nullptr);

// How long between looks: 5 s while Overlan answers, 30 s while it does not. Shorter in tests.
int64_t refresh_ms();
int64_t retry_ms();

// Keeps the latest snapshot while a call is on.
class Watch {
  public:
    void start();
    void stop();
    // The latest snapshot and how many times it changed; absent Overlan is an empty snapshot.
    void latest(Snapshot& out, uint64_t& generation) const;
    // Copies it only when it is another than that of `generation`.
    void renew(Snapshot& out, uint64_t& generation) const;

  private:
    void loop();
    mutable std::mutex m_;
    std::condition_variable cv_;
    Snapshot snap_;
    uint64_t generation_ = 0;
    bool running_ = false, stop_ = false;
    std::thread thread_;
};

Watch& watch();

} // namespace overlan
