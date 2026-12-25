// End-to-end encryption of one call, by Discord's libdave. The voice server passes the messages
// between the members' MLS groups; this keeps our side of it and the keys that come out.
#pragma once
#include <functional>
#include <map>
#include <mutex>
#include <string>

#include <dave/dave.h>

#include "rtp.hpp"
#include "util.hpp"

class Dave {
  public:
    using SendText = std::function<void(int op, const std::string& d)>;
    using SendBinary = std::function<void(int op, const uint8_t* data, size_t size)>;
    Dave(uint64_t group, std::string self, SendText text, SendBinary binary);
    ~Dave();
    Dave(const Dave&) = delete;

    static int newest();
    static void quiet_log();

    // From the voice server, in the order they come, on the call's thread.
    void begin(int version);
    void joined(const std::string& user);
    void left(const std::string& user);
    void prepare_transition(int id, int version);                       // 21
    void execute_transition(int id);                                    // 22
    void prepare_epoch(int64_t epoch, int version);                     // 24
    void external_sender(const uint8_t* p, size_t n);                   // 25
    void proposals(const uint8_t* p, size_t n);                         // 27
    void commit(int transition, const uint8_t* p, size_t n);            // 29
    void welcome(int transition, const uint8_t* p, size_t n);           // 30

    void tick();  // now and then

    // Nothing leaves in the clear: until there is a key, nothing is sent at all.
    bool secure() const { return version_ > 0; }
    // The authenticator of the last MLS epoch: the same for everybody in this call's group, and only
    // for them. False when there is no key yet or the library gave none.
    bool epoch_authenticator(uint8_t out[32]) const;
    int version() const { return version_; }

    void codec(uint32_t ssrc, Codec codec);
    // From any thread. False when there is no key yet: then nothing may be sent.
    bool encrypt(bool video, uint32_t ssrc, const uint8_t* p, size_t n, Bytes& out);
    // On the call's thread.
    bool decrypt(const std::string& user, bool video, const uint8_t* p, size_t n, Bytes& out);

  private:
    void send_key_package();
    void prepare(int transition, int version);
    void set_other(const std::string& user, int version);
    void set_self(int version);
    void ready(int transition);
    void failed(int transition, bool commit);
    void recover();

    int64_t packaged_at_ = 0;   // when we last sent a key package
    int failed_ = -1;           // the transition whose message was no good, until we have asked anew
    bool failed_commit_ = false;
    uint64_t group_;
    std::string self_;
    SendText text_;
    SendBinary binary_;
    DAVESessionHandle session_;
    std::map<std::string, DAVEDecryptorHandle> users_;
    std::map<int, int> transitions_;
    int prepared_ = 0, version_ = 0;
    bool keyed_ = false;
    std::mutex enc_m_;
    DAVEEncryptorHandle enc_;
};
