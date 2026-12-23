#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../sound.hpp"
#include "win.hpp"

#include <audioclient.h>
#include <audiopolicy.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <propidl.h>
#include <propsys.h>

// WASAPI does not call into this namespace on audio threads of its own. Threads we start call only
// sound::captured, sound::render and sound::set_latency, which take sound.cpp's locks and never take
// pulse_mutex or sound.cpp's device_m. So open/close may hold pulse_mutex across waiting for or joining
// our thread even though sound::tick already holds device_m: that thread cannot be waiting for either
// lock. The desktop thread takes only Desktop::pcm_mutex, and read_desktop takes that only after it has
// released pulse_mutex, so joining the desktop thread under pulse_mutex cannot close a lock cycle.
namespace pulse {
namespace {

std::mutex pulse_mutex;

// audioclientactivationparams.h is absent from this toolchain. These are Microsoft's process loopback
// activation types, with the layout from the documentation.
enum AUDIOCLIENT_ACTIVATION_TYPE {
    AUDIOCLIENT_ACTIVATION_TYPE_DEFAULT = 0,
    AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK = 1,
};
enum PROCESS_LOOPBACK_MODE {
    PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE = 0,
    PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE = 1,
};
struct AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS {
    DWORD TargetProcessId;
    PROCESS_LOOPBACK_MODE ProcessLoopbackMode;
};
struct AUDIOCLIENT_ACTIVATION_PARAMS {
    AUDIOCLIENT_ACTIVATION_TYPE ActivationType;
    union {
        AUDIOCLIENT_PROCESS_LOOPBACK_PARAMS ProcessLoopbackParams;
    } DUMMYUNIONNAME;
};
constexpr wchar_t kProcessLoopback[] = L"VAD\\Process_Loopback";

std::atomic<uint32_t> in_epoch{0}, out_epoch{0};

// Counts default-device changes for the two roles we use. The callback touches only atomics, so it
// can never throw, allocate or wait on a lock that a closing stream holds.
class Notify final : public IMMNotificationClient {
  public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) noexcept override
    {
        if (!object) return E_POINTER;
        if (IsEqualGUID(riid, __uuidof(IUnknown)) || IsEqualGUID(riid, __uuidof(IMMNotificationClient))) {
            *object = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return ULONG(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() noexcept override { return ULONG(InterlockedDecrement(&refs_)); }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) noexcept override
    {
        if (flow == eCapture && role == eCommunications) in_epoch.fetch_add(1, std::memory_order_relaxed);
        if (flow == eRender && role == eConsole) out_epoch.fetch_add(1, std::memory_order_relaxed);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) noexcept override { return S_OK; }

  private:
    LONG refs_ = 1;
};
Notify notify;

struct Registration {
    IMMDeviceEnumerator* enumerator;
    bool on;
    Registration(IMMDeviceEnumerator* e, bool registered) : enumerator(e), on(registered) {}
    ~Registration()
    {
        if (on) enumerator->UnregisterEndpointNotificationCallback(&notify);
    }
    Registration(const Registration&) = delete;
    Registration& operator=(const Registration&) = delete;
};

struct Handle {
    HANDLE h = nullptr;
    explicit Handle(HANDLE handle = nullptr) : h(handle) {}
    ~Handle() { if (h) CloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit operator bool() const { return h != nullptr; }
};

struct Stream {
    HANDLE stop = nullptr;
    HANDLE ready = nullptr;
    std::atomic<bool> started{false};
    std::atomic<bool> ok{false};
    std::atomic<bool> failed{false};
    bool uses_default = false;
    uint32_t epoch = 0;
    std::thread thread;
};

struct Desktop {
    HANDLE stop = nullptr;
    HANDLE ready = nullptr;
    std::mutex pcm_mutex;
    std::vector<float> pcm;
    std::atomic<bool> started{false};
    std::atomic<bool> ok{false};
    std::atomic<bool> failed{false};
    std::thread thread;
};

std::shared_ptr<Stream> in_stream, out_stream;
std::shared_ptr<Desktop> desktop_stream;

class ProAudio {
  public:
    ProAudio()
    {
        DWORD index = 0;
        handle_ = AvSetMmThreadCharacteristicsW(L"Pro Audio", &index);
    }
    ~ProAudio()
    {
        if (handle_) AvRevertMmThreadCharacteristics(handle_);
    }
    ProAudio(const ProAudio&) = delete;
    ProAudio& operator=(const ProAudio&) = delete;

  private:
    HANDLE handle_ = nullptr;
};

void log_hr(const char* what, HRESULT hr)
{
    say("%s (0x%08lX)", what, static_cast<unsigned long>(hr));
}

void log_mic_hr(const char* what, HRESULT hr)
{
    if (hr == E_ACCESSDENIED)
        say("microphone: Windows refused access (E_ACCESSDENIED); check Settings > Privacy > Microphone");
    else
        log_hr(what, hr);
}

REFERENCE_TIME hns_for(int frames)
{
    return REFERENCE_TIME(frames) * 10000000 / kRate;
}

// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT would ask the linker for a uuid-library symbol; this is the same
// GUID without that dependency.
constexpr GUID kIeeeFloat{0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

WAVEFORMATEXTENSIBLE float_format(int channels, DWORD mask)
{
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels = WORD(channels);
    f.Format.nSamplesPerSec = kRate;
    f.Format.wBitsPerSample = 32;
    f.Format.nBlockAlign = WORD(channels * 4);
    f.Format.nAvgBytesPerSec = DWORD(kRate * channels * 4);
    f.Format.cbSize = WORD(sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX));
    f.Samples.wValidBitsPerSample = 32;
    f.dwChannelMask = mask;
    f.SubFormat = kIeeeFloat;
    return f;
}

std::atomic<uint32_t>& epoch_of(EDataFlow flow)
{
    return flow == eCapture ? in_epoch : out_epoch;
}

// A named device that is gone gives the system's own; the test run gets nothing instead, so that it
// can never fall back to real hardware.
bool choose(IMMDeviceEnumerator* enumerator, EDataFlow flow, ERole role, const std::string& wanted,
            Com<IMMDevice>& device, bool& uses_default, uint32_t& epoch, HRESULT& why)
{
    uses_default = false;
    epoch = 0;
    why = S_OK;
    if (wanted.empty()) {
        if (testing()) return false;
        uses_default = true;
        epoch = epoch_of(flow).load(std::memory_order_relaxed);
        why = enumerator->GetDefaultAudioEndpoint(flow, role, device.out());
        return SUCCEEDED(why);
    }
    Com<IMMDeviceCollection> all;
    why = enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, all.out());
    if (SUCCEEDED(why)) {
        UINT count = 0;
        if (SUCCEEDED(all->GetCount(&count))) {
            std::wstring match = wide(wanted);
            for (UINT i = 0; i < count; ++i) {
                Com<IMMDevice> item;
                if (FAILED(all->Item(i, item.out()))) continue;
                LPWSTR id = nullptr;
                if (FAILED(item->GetId(&id)) || !id) continue;
                bool same = std::wcscmp(id, match.c_str()) == 0;
                CoTaskMemFree(id);
                if (same) {
                    device = std::move(item);
                    why = S_OK;
                    return true;
                }
            }
        }
    }
    if (testing()) return false;
    uses_default = true;
    epoch = epoch_of(flow).load(std::memory_order_relaxed);
    why = enumerator->GetDefaultAudioEndpoint(flow, role, device.out());
    return SUCCEEDED(why);
}

std::string friendly_name(IMMDevice* device)
{
    Com<IPropertyStore> store;
    if (FAILED(device->OpenPropertyStore(STGM_READ, store.out()))) return {};
    PROPVARIANT value;
    PropVariantInit(&value);
    std::string name;
    if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
        name = narrow(value.pwszVal);
    PropVariantClear(&value);
    return name;
}

// Communications category keeps the call's policy; raw turns off Windows' own echo and noise work,
// which we do ourselves. False means this client did not accept raw.
bool set_mic_properties(IAudioClient* client, bool raw)
{
    Com<IAudioClient2> client2;
    if (FAILED(client->QueryInterface(__uuidof(IAudioClient2), client2.out_void()))) return false;
    AudioClientProperties props{};
    props.cbSize = sizeof(props);
    props.bIsOffload = FALSE;
    props.eCategory = AudioCategory_Communications;
    props.Options = raw ? AUDCLNT_STREAMOPTIONS_RAW : AUDCLNT_STREAMOPTIONS_NONE;
    return SUCCEEDED(client2->SetClientProperties(&props));
}

bool drain_mic(IAudioCaptureClient* capture, HANDLE stop, std::vector<float>& zeros)
{
    UINT32 next = 0;
    for (;;) {
        HRESULT hr = capture->GetNextPacketSize(&next);
        if (FAILED(hr) || next == 0) return SUCCEEDED(hr);
        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
        if (hr == AUDCLNT_S_BUFFER_EMPTY) return true;
        if (FAILED(hr)) return false;
        if (frames > 0) {
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                zeros.assign(frames, 0.0f);
                sound::captured(zeros.data(), int(frames));
            }
            else if (!data) {
                return false;
            }
            else {
                sound::captured(reinterpret_cast<const float*>(data), int(frames));
            }
        }
        hr = capture->ReleaseBuffer(frames);
        if (FAILED(hr)) return false;
        if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) return true;
    }
}

bool run_in(const std::shared_ptr<Stream>& s, const std::string& wanted)
{
    if (wanted.empty() && testing()) {
        say("microphone: not opened in a test run");
        return false;
    }
    Mta mta;
    ProAudio pro;
    Com<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), enumerator.out_void());
    if (FAILED(hr)) {
        log_mic_hr("microphone: sound service unavailable", hr);
        return false;
    }
    bool registered = SUCCEEDED(enumerator->RegisterEndpointNotificationCallback(&notify));
    Registration registration(enumerator.get(), registered);
    Com<IMMDevice> device;
    HRESULT why = S_OK;
    if (!choose(enumerator.get(), eCapture, eCommunications, wanted, device, s->uses_default, s->epoch, why)) {
        if (why == S_OK) say("microphone: no capture device");
        else log_mic_hr("microphone: no capture device", why);
        return false;
    }
    Handle audio(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!audio) {
        say("microphone: could not create an event");
        return false;
    }
    Com<IAudioClient> client;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.out_void());
    if (FAILED(hr)) {
        log_mic_hr("microphone: activate failed", hr);
        return false;
    }
    bool raw = set_mic_properties(client.get(), true);
    if (!raw) set_mic_properties(client.get(), false);
    WAVEFORMATEXTENSIBLE format = float_format(1, SPEAKER_FRONT_CENTER);
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                            AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                            hns_for(4 * kTick), 0, &format.Format, nullptr);
    if (FAILED(hr) && raw && hr == AUDCLNT_E_RAW_MODE_UNSUPPORTED) {
        // A failed Initialize can leave the client unusable, so activate a fresh one without raw.
        client.reset();
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.out_void());
        if (SUCCEEDED(hr)) {
            set_mic_properties(client.get(), false);
            hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                    AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                    hns_for(4 * kTick), 0, &format.Format, nullptr);
        }
    }
    if (FAILED(hr)) {
        log_mic_hr("microphone: initialize failed", hr);
        return false;
    }
    hr = client->SetEventHandle(audio.h);
    if (FAILED(hr)) {
        log_mic_hr("microphone: set event failed", hr);
        return false;
    }
    Com<IAudioCaptureClient> capture;
    hr = client->GetService(__uuidof(IAudioCaptureClient), capture.out_void());
    if (FAILED(hr)) {
        log_mic_hr("microphone: capture service failed", hr);
        return false;
    }
    hr = client->Start();
    if (FAILED(hr)) {
        log_mic_hr("microphone: start failed", hr);
        return false;
    }

    s->started = true;
    s->ok = true;
    SetEvent(s->ready);

    std::vector<float> zeros;
    bool good = true;
    HANDLE waits[2] = {s->stop, audio.h};
    for (;;) {
        DWORD w = WaitForMultipleObjects(2, waits, FALSE, 1000);
        if (w == WAIT_OBJECT_0) break;
        if (w == WAIT_OBJECT_0 + 1) {
            if (!drain_mic(capture.get(), s->stop, zeros)) {
                good = false;
                break;
            }
        }
        else if (w == WAIT_TIMEOUT) {
            UINT32 next = 0;
            if (FAILED(capture->GetNextPacketSize(&next)) ||
                (next > 0 && !drain_mic(capture.get(), s->stop, zeros))) {
                good = false;
                break;
            }
        }
        else {
            good = false;
            break;
        }
    }
    if (!good) {
        s->failed = true;
        say("microphone: device went away");
    }
    client->Stop();
    return true;
}

void in_thread(std::shared_ptr<Stream> s, std::string wanted)
{
    try {
        if (run_in(s, wanted)) return;
    }
    catch (...) {
    }
    s->failed = true;
    if (!s->started.exchange(true)) {
        s->ok = false;
        SetEvent(s->ready);
    }
}

// Fills whatever space the endpoint buffer has, and reports latency as stream latency plus queued
// frames. Runs before Start to preload the buffer, then on each event.
// Our microphone is a communications stream, which lets Windows quiet other sessions. Our own
// speakers' session opts out so call chimes and clips stay at their set level. Failure is harmless.
void opt_out_of_ducking(IAudioClient* client)
{
    Com<IAudioSessionControl> control;
    if (FAILED(client->GetService(__uuidof(IAudioSessionControl), control.out_void()))) return;
    Com<IAudioSessionControl2> control2;
    if (FAILED(control->QueryInterface(__uuidof(IAudioSessionControl2), control2.out_void()))) return;
    control2->SetDuckingPreference(TRUE);
}

bool fill_out(IAudioClient* client, IAudioRenderClient* render, UINT32 buffer_frames)
{
    UINT32 padding = 0;
    HRESULT hr = client->GetCurrentPadding(&padding);
    if (FAILED(hr)) return false;
    if (padding >= buffer_frames) return true;
    UINT32 frames = buffer_frames - padding;
    REFERENCE_TIME stream_latency = 0;
    if (FAILED(client->GetStreamLatency(&stream_latency))) stream_latency = 0;
    int64_t us = int64_t(stream_latency / 10) + int64_t(padding) * 1000000LL / kRate;
    if (us < 0) us = 0;
    sound::set_latency(us);
    BYTE* data = nullptr;
    hr = render->GetBuffer(frames, &data);
    if (FAILED(hr) || !data) return false;
    sound::render(reinterpret_cast<float*>(data), int(frames));
    hr = render->ReleaseBuffer(frames, 0);
    return SUCCEEDED(hr);
}

bool run_out(const std::shared_ptr<Stream>& s, const std::string& wanted)
{
    if (wanted.empty() && testing()) {
        say("speakers: not opened in a test run");
        return false;
    }
    Mta mta;
    ProAudio pro;
    Com<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), enumerator.out_void());
    if (FAILED(hr)) {
        log_hr("speakers: sound service unavailable", hr);
        return false;
    }
    bool registered = SUCCEEDED(enumerator->RegisterEndpointNotificationCallback(&notify));
    Registration registration(enumerator.get(), registered);
    Com<IMMDevice> device;
    HRESULT why = S_OK;
    if (!choose(enumerator.get(), eRender, eConsole, wanted, device, s->uses_default, s->epoch, why)) {
        say("speakers: no playback device");
        return false;
    }
    Handle audio(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!audio) {
        say("speakers: could not create an event");
        return false;
    }
    Com<IAudioClient> client;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.out_void());
    if (FAILED(hr)) {
        log_hr("speakers: activate failed", hr);
        return false;
    }
    WAVEFORMATEXTENSIBLE format = float_format(2, SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                            AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                            hns_for(4 * kTick), 0, &format.Format, nullptr);
    if (FAILED(hr)) {
        log_hr("speakers: initialize failed", hr);
        return false;
    }
    UINT32 buffer_frames = 0;
    hr = client->GetBufferSize(&buffer_frames);
    if (FAILED(hr) || buffer_frames == 0) {
        log_hr("speakers: buffer size failed", hr);
        return false;
    }
    hr = client->SetEventHandle(audio.h);
    if (FAILED(hr)) {
        log_hr("speakers: set event failed", hr);
        return false;
    }
    Com<IAudioRenderClient> render;
    hr = client->GetService(__uuidof(IAudioRenderClient), render.out_void());
    if (FAILED(hr)) {
        log_hr("speakers: render service failed", hr);
        return false;
    }
    opt_out_of_ducking(client.get());
    if (!fill_out(client.get(), render.get(), buffer_frames)) {
        say("speakers: initial render failed");
        return false;
    }
    hr = client->Start();
    if (FAILED(hr)) {
        log_hr("speakers: start failed", hr);
        return false;
    }

    s->started = true;
    s->ok = true;
    SetEvent(s->ready);

    bool good = true;
    HANDLE waits[2] = {s->stop, audio.h};
    for (;;) {
        DWORD w = WaitForMultipleObjects(2, waits, FALSE, 1000);
        if (w == WAIT_OBJECT_0) break;
        if (w == WAIT_OBJECT_0 + 1) {
            if (!fill_out(client.get(), render.get(), buffer_frames)) {
                good = false;
                break;
            }
        }
        else if (w == WAIT_TIMEOUT) {
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding)) ||
                (padding < buffer_frames && !fill_out(client.get(), render.get(), buffer_frames))) {
                good = false;
                break;
            }
        }
        else {
            good = false;
            break;
        }
    }
    if (!good) {
        s->failed = true;
        say("speakers: device went away");
    }
    client->Stop();
    return true;
}

void out_thread(std::shared_ptr<Stream> s, std::string wanted)
{
    try {
        if (run_out(s, wanted)) return;
    }
    catch (...) {
    }
    s->failed = true;
    if (!s->started.exchange(true)) {
        s->ok = false;
        SetEvent(s->ready);
    }
}

void stop_stream(std::shared_ptr<Stream>& s)
{
    if (!s) return;
    SetEvent(s->stop);
    if (s->thread.joinable()) s->thread.join();
    CloseHandle(s->stop);
    CloseHandle(s->ready);
    s.reset();
}

bool collect(IMMDeviceEnumerator* enumerator, EDataFlow flow, std::vector<Device>& list)
{
    Com<IMMDeviceCollection> all;
    HRESULT hr = enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, all.out());
    if (FAILED(hr)) return hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    UINT count = 0;
    hr = all->GetCount(&count);
    if (FAILED(hr)) return false;
    for (UINT i = 0; i < count; ++i) {
        Com<IMMDevice> device;
        if (FAILED(all->Item(i, device.out()))) continue;
        LPWSTR id = nullptr;
        if (FAILED(device->GetId(&id)) || !id) continue;
        std::string sid = narrow(id);
        CoTaskMemFree(id);
        std::string name = friendly_name(device.get());
        if (name.empty()) name = sid;
        list.push_back({std::move(sid), std::move(name)});
    }
    return true;
}

// ---- the desktop's sound

constexpr size_t kDesktopMaxFloats = 2 * 5760;  // 120 ms of stereo
constexpr size_t kDesktopKeepFloats = 2 * 2880; // 60 ms kept when catching up

void append_desktop(Desktop& d, const float* data, size_t count)
{
    std::lock_guard lock(d.pcm_mutex);
    d.pcm.insert(d.pcm.end(), data, data + count);
    if (d.pcm.size() > kDesktopMaxFloats) d.pcm.erase(d.pcm.begin(), d.pcm.end() - std::ptrdiff_t(kDesktopKeepFloats));
}

void append_desktop_silence(Desktop& d, UINT32 frames)
{
    std::lock_guard lock(d.pcm_mutex);
    d.pcm.insert(d.pcm.end(), size_t(frames) * 2, 0.0f);
    if (d.pcm.size() > kDesktopMaxFloats) d.pcm.erase(d.pcm.begin(), d.pcm.end() - std::ptrdiff_t(kDesktopKeepFloats));
}

bool drain_desktop(IAudioCaptureClient* capture, Desktop& d)
{
    UINT32 next = 0;
    for (;;) {
        HRESULT hr = capture->GetNextPacketSize(&next);
        if (FAILED(hr) || next == 0) return SUCCEEDED(hr);
        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
        if (hr == AUDCLNT_S_BUFFER_EMPTY) return true;
        if (FAILED(hr)) return false;
        if (frames > 0) {
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT)
                append_desktop_silence(d, frames);
            else if (!data)
                return false;
            else
                append_desktop(d, reinterpret_cast<const float*>(data), size_t(frames) * 2);
        }
        hr = capture->ReleaseBuffer(frames);
        if (FAILED(hr)) return false;
        if (WaitForSingleObject(d.stop, 0) == WAIT_OBJECT_0) return true;
    }
}

class ActivateHandler final : public IActivateAudioInterfaceCompletionHandler {
  public:
    ActivateHandler() : done_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~ActivateHandler() { if (done_) CloseHandle(done_); }
    HANDLE done() const { return done_; }
    HRESULT result = E_UNEXPECTED;
    Com<IAudioClient> client;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) noexcept override
    {
        if (!object) return E_POINTER;
        if (IsEqualGUID(riid, __uuidof(IUnknown)) ||
            IsEqualGUID(riid, __uuidof(IActivateAudioInterfaceCompletionHandler))) {
            *object = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
            AddRef();
            return S_OK;
        }
        if (IsEqualGUID(riid, __uuidof(IAgileObject))) {
            // IAgileObject adds no methods, so the same vtable starts with QueryInterface, AddRef, Release.
            *object = reinterpret_cast<IAgileObject*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() noexcept override { return ULONG(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() noexcept override
    {
        LONG n = InterlockedDecrement(&refs_);
        if (n == 0) delete this;
        return ULONG(n);
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) noexcept override
    {
        AddRef();
        HRESULT activated = E_UNEXPECTED;
        Com<IUnknown> unknown;
        HRESULT hr = operation ? operation->GetActivateResult(&activated, unknown.out()) : E_POINTER;
        if (FAILED(hr))
            result = hr;
        else if (FAILED(activated))
            result = activated;
        else if (!unknown)
            result = E_NOINTERFACE;
        else {
            hr = unknown->QueryInterface(__uuidof(IAudioClient), client.out_void());
            result = FAILED(hr) ? hr : S_OK;
        }
        if (done_) SetEvent(done_);
        Release();
        return S_OK;
    }

  private:
    LONG refs_ = 1;
    HANDLE done_ = nullptr;
};

bool run_desktop(const std::shared_ptr<Desktop>& d)
{
    Mta mta;
    ProAudio pro;
    Handle audio(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!audio) {
        say("desktop sound: could not create an event");
        return false;
    }
    AUDIOCLIENT_ACTIVATION_PARAMS params{};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
    params.ProcessLoopbackParams.TargetProcessId = GetCurrentProcessId();
    PROPVARIANT pv;
    PropVariantInit(&pv);
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof(params);
    pv.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

    ActivateHandler* handler = new ActivateHandler();
    if (!handler->done()) {
        handler->Release();
        say("desktop sound: could not create an event");
        return false;
    }
    Com<IActivateAudioInterfaceAsyncOperation> operation;
    HRESULT hr = ActivateAudioInterfaceAsync(kProcessLoopback, __uuidof(IAudioClient), &pv, handler, operation.out());
    if (FAILED(hr)) {
        say("desktop sound: process loopback is unavailable (0x%08lX)", static_cast<unsigned long>(hr));
        handler->Release();
        return false;
    }
    DWORD wait = WaitForSingleObject(handler->done(), 5000);
    HRESULT activated = E_UNEXPECTED;
    Com<IAudioClient> client;
    if (wait == WAIT_OBJECT_0) {
        activated = handler->result;
        client = handler->client;
    }
    operation.reset();
    handler->Release();
    if (wait != WAIT_OBJECT_0) {
        say("desktop sound: process loopback activation timed out");
        return false;
    }
    if (FAILED(activated) || !client) {
        say("desktop sound: process loopback activation failed (0x%08lX)", static_cast<unsigned long>(activated));
        return false;
    }

    WAVEFORMATEXTENSIBLE format = float_format(2, SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                            AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                            hns_for(kFrame), 0, &format.Format, nullptr);
    if (FAILED(hr)) {
        log_hr("desktop sound: initialize failed", hr);
        return false;
    }
    hr = client->SetEventHandle(audio.h);
    if (FAILED(hr)) {
        log_hr("desktop sound: set event failed", hr);
        return false;
    }
    Com<IAudioCaptureClient> capture;
    hr = client->GetService(__uuidof(IAudioCaptureClient), capture.out_void());
    if (FAILED(hr)) {
        log_hr("desktop sound: capture service failed", hr);
        return false;
    }
    hr = client->Start();
    if (FAILED(hr)) {
        log_hr("desktop sound: start failed", hr);
        return false;
    }

    d->started = true;
    d->ok = true;
    SetEvent(d->ready);

    bool good = true;
    HANDLE waits[2] = {d->stop, audio.h};
    for (;;) {
        DWORD w = WaitForMultipleObjects(2, waits, FALSE, 1000);
        if (w == WAIT_OBJECT_0) break;
        if (w == WAIT_OBJECT_0 + 1) {
            if (!drain_desktop(capture.get(), *d)) {
                good = false;
                break;
            }
        }
        else if (w == WAIT_TIMEOUT) {
            UINT32 next = 0;
            if (FAILED(capture->GetNextPacketSize(&next)) || (next > 0 && !drain_desktop(capture.get(), *d))) {
                good = false;
                break;
            }
        }
        else {
            good = false;
            break;
        }
    }
    if (!good) {
        d->failed = true;
        say("desktop sound: stream stopped");
    }
    client->Stop();
    return true;
}

void desktop_thread(std::shared_ptr<Desktop> d)
{
    try {
        if (run_desktop(d)) return;
    }
    catch (...) {
    }
    d->failed = true;
    if (!d->started.exchange(true)) {
        d->ok = false;
        SetEvent(d->ready);
    }
}

} // namespace

bool open_in(const std::string& device)
{
    std::lock_guard guard(pulse_mutex);
    stop_stream(in_stream);
    auto s = std::make_shared<Stream>();
    s->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    s->ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!s->stop || !s->ready) {
        say("microphone: could not create events");
        if (s->stop) CloseHandle(s->stop);
        if (s->ready) CloseHandle(s->ready);
        return false;
    }
    try {
        s->thread = std::thread(in_thread, s, device);
    }
    catch (...) {
        say("microphone: could not start a thread");
        CloseHandle(s->stop);
        CloseHandle(s->ready);
        return false;
    }
    DWORD wait = WaitForSingleObject(s->ready, 5000);
    if (wait != WAIT_OBJECT_0 || !s->ok.load()) {
        if (wait != WAIT_OBJECT_0) say("microphone: opening timed out");
        SetEvent(s->stop);
        if (s->thread.joinable()) s->thread.join();
        CloseHandle(s->stop);
        CloseHandle(s->ready);
        return false;
    }
    in_stream = std::move(s);
    return true;
}

void close_in()
{
    std::lock_guard guard(pulse_mutex);
    stop_stream(in_stream);
}

bool open_out(const std::string& device)
{
    std::lock_guard guard(pulse_mutex);
    stop_stream(out_stream);
    auto s = std::make_shared<Stream>();
    s->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    s->ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!s->stop || !s->ready) {
        say("speakers: could not create events");
        if (s->stop) CloseHandle(s->stop);
        if (s->ready) CloseHandle(s->ready);
        return false;
    }
    try {
        s->thread = std::thread(out_thread, s, device);
    }
    catch (...) {
        say("speakers: could not start a thread");
        CloseHandle(s->stop);
        CloseHandle(s->ready);
        return false;
    }
    DWORD wait = WaitForSingleObject(s->ready, 5000);
    if (wait != WAIT_OBJECT_0 || !s->ok.load()) {
        if (wait != WAIT_OBJECT_0) say("speakers: opening timed out");
        SetEvent(s->stop);
        if (s->thread.joinable()) s->thread.join();
        CloseHandle(s->stop);
        CloseHandle(s->ready);
        return false;
    }
    out_stream = std::move(s);
    return true;
}

void close_out()
{
    std::lock_guard guard(pulse_mutex);
    stop_stream(out_stream);
}

bool in_good()
{
    std::lock_guard guard(pulse_mutex);
    if (!in_stream || in_stream->failed.load()) return false;
    if (in_stream->uses_default && in_epoch.load(std::memory_order_relaxed) != in_stream->epoch) return false;
    return true;
}

bool out_good()
{
    std::lock_guard guard(pulse_mutex);
    if (!out_stream || out_stream->failed.load()) return false;
    if (out_stream->uses_default && out_epoch.load(std::memory_order_relaxed) != out_stream->epoch) return false;
    return true;
}

bool devices(std::vector<Device>& inputs, std::vector<Device>& outputs)
{
    Mta mta;
    Com<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), enumerator.out_void());
    if (FAILED(hr)) return false;
    bool in_ok = collect(enumerator.get(), eCapture, inputs);
    bool out_ok = collect(enumerator.get(), eRender, outputs);
    return in_ok && out_ok;
}

void close()
{
    // Every stream releases its own COM objects and notification registration on its thread;
    // WASAPI keeps no shared server connection to drop here.
}

bool open_desktop()
{
    std::lock_guard guard(pulse_mutex);
    if (testing()) return false;
    if (desktop_stream) return desktop_stream->ok.load() && !desktop_stream->failed.load();
    auto d = std::make_shared<Desktop>();
    d->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    d->ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!d->stop || !d->ready) {
        say("desktop sound: could not create events");
        if (d->stop) CloseHandle(d->stop);
        if (d->ready) CloseHandle(d->ready);
        return false;
    }
    try {
        d->thread = std::thread(desktop_thread, d);
    }
    catch (...) {
        say("desktop sound: could not start a thread");
        CloseHandle(d->stop);
        CloseHandle(d->ready);
        return false;
    }
    DWORD wait = WaitForSingleObject(d->ready, 5000);
    if (wait != WAIT_OBJECT_0 || !d->ok.load()) {
        if (wait != WAIT_OBJECT_0) say("desktop sound: starting timed out");
        SetEvent(d->stop);
        if (d->thread.joinable()) d->thread.join();
        CloseHandle(d->stop);
        CloseHandle(d->ready);
        return false;
    }
    desktop_stream = std::move(d);
    return true;
}

void read_desktop(float* pcm, int frames)
{
    std::fill(pcm, pcm + 2 * frames, 0.0f);
    std::shared_ptr<Desktop> d;
    {
        std::lock_guard guard(pulse_mutex);
        d = desktop_stream;
    }
    if (!d) return;
    std::lock_guard lock(d->pcm_mutex);
    size_t n = std::min(d->pcm.size(), size_t(frames) * 2);
    for (size_t i = 0; i < n; ++i) pcm[i] += d->pcm[i];
    d->pcm.erase(d->pcm.begin(), d->pcm.begin() + std::ptrdiff_t(n));
    for (int i = 0; i < 2 * frames; ++i) pcm[i] = std::clamp(pcm[i], -1.0f, 1.0f);
}

void close_desktop()
{
    std::lock_guard guard(pulse_mutex);
    auto d = std::move(desktop_stream);
    if (!d) return;
    if (d->stop) SetEvent(d->stop);
    if (d->thread.joinable()) d->thread.join();
    if (d->stop) CloseHandle(d->stop);
    if (d->ready) CloseHandle(d->ready);
}

} // namespace pulse
