#include "dave.hpp"

#include <cstring>

#include "json.hpp"

int Dave::newest() { return daveMaxSupportedProtocolVersion(); }

void Dave::quiet_log()
{
    // Its lower levels print whole messages, which we do not want in any log.
    daveSetLogSinkCallback([](DAVELoggingSeverity level, const char*, int, const char* text) {
        if (level == DAVE_LOGGING_SEVERITY_WARNING || level == DAVE_LOGGING_SEVERITY_ERROR) say("dave: %s", text);
    });
}

Dave::Dave(uint64_t group, std::string self, SendText text, SendBinary binary)
  : group_(group), self_(std::move(self)), text_(std::move(text)), binary_(std::move(binary))
{
    session_ = daveSessionCreate(nullptr, nullptr, [](const char* where, const char* why, void*) { say("dave: %s: %s", where, why); }, nullptr);
    enc_ = daveEncryptorCreate();
}

Dave::~Dave()
{
    for (auto& [id, d] : users_) daveDecryptorDestroy(d);
    daveEncryptorDestroy(enc_);
    daveSessionDestroy(session_);
}

void Dave::send_key_package()
{
    uint8_t* p = nullptr;
    size_t n = 0;
    daveSessionGetMarshalledKeyPackage(session_, &p, &n);
    if (p && n) binary_(26, p, n);
    packaged_at_ = now_ms();
    failed_ = -1;
    daveFree(p);
}

void Dave::begin(int version)
{
    if (version > 0) {
        version_ = version;
        prepare_epoch(1, version);
    }
    else {
        prepare(0, 0);
        version_ = 0;
        keyed_ = false;
    }
}

void Dave::joined(const std::string& user)
{
    if (user == self_ || users_.contains(user) || users_.size() > 5000) return;
    daveSessionAddRecognizedUser(session_, user.c_str());
    users_[user] = daveDecryptorCreate();
    set_other(user, prepared_);
}

void Dave::left(const std::string& user)
{
    auto it = users_.find(user);
    if (it == users_.end()) return;
    daveSessionRemoveRecognizedUser(session_, user.c_str());
    daveDecryptorDestroy(it->second);
    users_.erase(it);
}

// The library's decryptor goes on taking the old key, and frames without encryption where those were
// right before, for ten seconds after a change.
void Dave::set_other(const std::string& user, int version)
{
    auto d = users_[user];
    daveDecryptorTransitionToPassthroughMode(d, version == 0);
    if (version == 0) return;
    if (auto key = daveSessionGetKeyRatchet(session_, user.c_str())) {
        daveDecryptorTransitionToKeyRatchet(d, key);
        daveKeyRatchetDestroy(key);
    }
}

void Dave::set_self(int version)
{
    std::lock_guard lock(enc_m_);
    DAVEKeyRatchetHandle key = version ? daveSessionGetKeyRatchet(session_, self_.c_str()) : nullptr;
    daveEncryptorSetKeyRatchet(enc_, key);
    daveEncryptorSetPassthroughMode(enc_, version == 0);
    keyed_ = key;
    version_ = version;
    if (key) daveKeyRatchetDestroy(key);
    say("dave: now version %d, %s", version, keyed_ ? "with a key" : "without a key");
}

void Dave::prepare(int transition, int version)
{
    for (auto& [id, d] : users_) set_other(id, version);
    if (transition == 0) {
        if (version == 0) daveSessionReset(session_);
        set_self(version);
    }
    else if (transitions_.size() < 1000) transitions_[transition] = version;
    prepared_ = version;
}

void Dave::ready(int transition)
{
    if (transition) text_(23, Obj().i("transition_id", transition).done());
}

void Dave::prepare_transition(int id, int version)
{
    prepare(id, version);
    ready(id);
}

void Dave::execute_transition(int id)
{
    auto it = transitions_.find(id);
    if (it == transitions_.end()) return;
    int version = it->second;
    transitions_.erase(it);
    if (version == 0) daveSessionReset(session_);
    set_self(version);
}

void Dave::prepare_epoch(int64_t epoch, int version)
{
    if (version <= 0 || version > newest()) return;
    if (epoch != 1) {
        daveSessionSetProtocolVersion(session_, uint16_t(version));
        return;
    }
    // A new group. Until it stands, what we send goes on with the key (or the plainness) of before.
    daveSessionInit(session_, uint16_t(version), group_, self_.c_str());
    prepared_ = version;
    send_key_package();
}

// libdave 1.3.0 reads before the start of a message that is empty, and falls over; none gets to it.
void Dave::external_sender(const uint8_t* p, size_t n)
{
    if (n) daveSessionSetExternalSender(session_, p, n);
}

void Dave::proposals(const uint8_t* p, size_t n)
{
    if (!n) return;
    uint8_t* out = nullptr;
    size_t size = 0;
    daveSessionProcessProposals(session_, p, n, &out, &size);
    if (out && size) binary_(28, out, size);
    daveFree(out);
}

// After a message that was no good we ask to be added anew, with a new key package. A welcome for the
// package before may then still be on its way and must fail too; were each failure answered at once,
// every answer would be one behind and it would never end. So at most once a second, and not at all if
// all is well by then.
void Dave::failed(int transition, bool commit)
{
    failed_ = transition;
    failed_commit_ = commit;
    tick();
}

void Dave::tick()
{
    if (failed_ >= 0 && now_ms() - packaged_at_ >= 1000) recover();
}

void Dave::recover()
{
    say("dave: a message for transition %d was no good, asking to be added anew", failed_);
    text_(31, Obj().i("transition_id", failed_).done());
    if (failed_commit_) {
        int version = daveSessionGetProtocolVersion(session_);
        prepare_epoch(1, version ? version : newest());
    }
    else send_key_package();
    failed_ = -1;
}

void Dave::commit(int transition, const uint8_t* p, size_t n)
{
    if (!n) return;
    int version = daveSessionGetProtocolVersion(session_);
    auto r = daveSessionProcessCommit(session_, p, n);
    bool bad = daveCommitResultIsFailed(r), ignored = daveCommitResultIsIgnored(r);
    daveCommitResultDestroy(r);
    if (ignored) return;
    if (bad) return failed(transition, true);
    failed_ = -1;
    prepare(transition, version);
    ready(transition);
}

void Dave::welcome(int transition, const uint8_t* p, size_t n)
{
    if (!n) return;
    auto r = daveSessionProcessWelcome(session_, p, n);
    if (r) {
        daveWelcomeResultDestroy(r);
        failed_ = -1;
        prepare(transition, daveSessionGetProtocolVersion(session_));
        ready(transition);
        return;
    }
    failed(transition, false);
}

bool Dave::epoch_authenticator(uint8_t out[32]) const
{
    if (version_ <= 0) return false;
    uint8_t* p = nullptr;
    size_t n = 0;
    daveSessionGetLastEpochAuthenticator(session_, &p, &n);
    bool good = p && n == 32;
    if (good) {
        good = false;
        for (int i = 0; i < 32; ++i) good |= p[i] != 0;
    }
    if (good) memcpy(out, p, 32);
    if (p) daveFree(p);
    return good;
}

void Dave::codec(uint32_t ssrc, Codec c)
{
    static const std::map<Codec, DAVECodec> names{{Codec::Opus, DAVE_CODEC_OPUS}, {Codec::H264, DAVE_CODEC_H264},
        {Codec::H265, DAVE_CODEC_H265}, {Codec::VP8, DAVE_CODEC_VP8}, {Codec::VP9, DAVE_CODEC_VP9}, {Codec::AV1, DAVE_CODEC_AV1}};
    auto it = names.find(c);
    std::lock_guard lock(enc_m_);
    if (it != names.end()) daveEncryptorAssignSsrcToCodec(enc_, ssrc, it->second);
}

bool Dave::encrypt(bool video, uint32_t ssrc, const uint8_t* p, size_t n, Bytes& out)
{
    std::lock_guard lock(enc_m_);
    auto kind = video ? DAVE_MEDIA_TYPE_VIDEO : DAVE_MEDIA_TYPE_AUDIO;
    // The size it asks for leaves out the list of plain ranges, which has at most 255 bytes.
    out.resize(daveEncryptorGetMaxCiphertextByteSize(enc_, kind, n) + 512);
    size_t size = 0;
    if (daveEncryptorEncrypt(enc_, kind, ssrc, p, n, out.data(), out.size(), &size) != DAVE_ENCRYPTOR_RESULT_CODE_SUCCESS || !size)
        return false;
    out.resize(size);
    return true;
}

bool Dave::decrypt(const std::string& user, bool video, const uint8_t* p, size_t n, Bytes& out)
{
    auto it = users_.find(user);
    if (it == users_.end()) return false;
    auto kind = video ? DAVE_MEDIA_TYPE_VIDEO : DAVE_MEDIA_TYPE_AUDIO;
    out.resize(daveDecryptorGetMaxPlaintextByteSize(it->second, kind, n) + 64);
    size_t size = 0;
    if (daveDecryptorDecrypt(it->second, kind, p, n, out.data(), out.size(), &size) != DAVE_DECRYPTOR_RESULT_CODE_SUCCESS)
        return false;
    out.resize(size);
    return size > 0;
}
