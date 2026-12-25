// Windows: programs that are spoken to, its emoji, its vault for secrets, and its notifications.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include "desk.h"
#include <windows.h>
#include <d2d1.h>
#include <malloc.h>
#include <math.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wincodec.h>
#include <wincred.h>
#include <winreg.h>
#include <objbase.h>
#include <sapi.h>

uint64_t desk_wake(void);

/// UTF-16 with a 0 at its end, to be freed.
static wchar_t *wide(const uint8_t *text, uint64_t len) {
    const int n = len == 0 || len > INT_MAX ? 0 : MultiByteToWideChar(CP_UTF8, 0, (const char *)text, (int)len, NULL, 0);
    wchar_t  *w = calloc((size_t)n + 1, sizeof *w);
    if (w && n) MultiByteToWideChar(CP_UTF8, 0, (const char *)text, (int)len, w, n);
    return w;
}

uint64_t desk_huge(uint64_t on) { (void)on; return 0; }
uint64_t desk_trim(void) { return _heapmin() == 0; }

uint64_t desk_font(const uint8_t *name, uint64_t len, uint8_t *out, uint64_t cap) {
    (void)name; (void)len; (void)out; (void)cap;
    return 0;
}

uint64_t desk_program(uint8_t *out, uint64_t cap) {
    wchar_t     w[2048];
    const DWORD n = GetModuleFileNameW(NULL, w, 2048);
    if (n == 0 || n >= 2048) return 0;
    const int got = WideCharToMultiByte(CP_UTF8, 0, w, (int)n, (char *)out, (int)cap, NULL, NULL);
    return got > 0 ? (uint64_t)got : 0;
}

// The user's chosen browser for https addresses: the ProgId under UserChoice and the program that
// its open command names. Only read, never written.
uint64_t desk_browser_default(uint8_t *out, uint64_t cap) {
    HKEY  key = NULL;
    wchar_t prog[256];
    DWORD   kind = 0, size = (DWORD)sizeof prog;
    LONG    r = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\https\\UserChoice", 0, KEY_READ, &key);
    if (r != ERROR_SUCCESS) return 0;
    r = RegQueryValueExW(key, L"ProgId", NULL, &kind, (BYTE *)prog, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || kind != REG_SZ || size < 2 || size > (DWORD)sizeof prog) return 0;
    prog[size / sizeof(wchar_t) - 1] = 0;

    wchar_t command[512] = L"";
    swprintf(command, 512, L"%ls\\shell\\open\\command", prog);
    command[511] = 0;
    key = NULL;
    r = RegOpenKeyExW(HKEY_CLASSES_ROOT, command, 0, KEY_READ, &key);
    if (r != ERROR_SUCCESS) return 0;
    wchar_t cmd[2048];
    kind = 0;
    size = (DWORD)sizeof cmd;
    r = RegQueryValueExW(key, NULL, NULL, &kind, (BYTE *)cmd, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || kind != REG_SZ || size < 2 || size > (DWORD)sizeof cmd) return 0;
    cmd[size / sizeof(wchar_t) - 1] = 0;

    wchar_t expanded[2048];
    if (wcsstr(cmd, L"%")) {
        const DWORD n = ExpandEnvironmentStringsW(cmd, expanded, 2048);
        if (n == 0 || n > (DWORD)2048) return 0;
    } else {
        wcscpy(expanded, cmd);
    }
    const wchar_t *p = expanded;
    while (*p == L' ' || *p == L'\t') p++;
    wchar_t exe[2048];
    size_t  n = 0;
    if (*p == L'"') {
        p++;
        while (*p && *p != L'"' && n < 2047) exe[n++] = *p++;
    } else {
        while (*p && *p != L' ' && *p != L'\t' && n < 2047) exe[n++] = *p++;
    }
    exe[n] = 0;
    if (n == 0) return 0;
    const int got = WideCharToMultiByte(CP_UTF8, 0, exe, (int)n, (char *)out, (int)cap, NULL, NULL);
    return got > 0 ? (uint64_t)got : 0;
}

// ---- moving pictures ----

// Named memory of each that both programs have mapped. `helpers/av/PROTOCOL.md` has the layout.
#define FILMS 32
static struct { const uint8_t *at; uint64_t size; } film[FILMS];

uint64_t desk_film_close(uint64_t slot) {
    if (slot < FILMS && film[slot].at) {
        UnmapViewOfFile(film[slot].at);
        film[slot].at = NULL;
        film[slot].size = 0;
    }
    return 0;
}

uint64_t desk_film_open(uint64_t slot, const uint8_t *name, uint64_t len) {
    static const char ours[] = "Local\\krew-av-";
    const uint64_t head = sizeof ours - 1;
    if (slot >= FILMS || !name || len <= head || len >= 4096 || memcmp(name, ours, (size_t)head) != 0) return 0;
    // Only one name of this program's own, and nothing that could lead out of its folder.
    if (memchr(name, 0, (size_t)len) || memchr(name + head, '\\', (size_t)(len - head))) return 0;
    wchar_t *w = wide(name, len);
    if (!w) return 0;
    desk_film_close(slot);
    HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, w);
    free(w);
    if (!map) return 0;
    void *at = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(map);
    if (!at) return 0;
    MEMORY_BASIC_INFORMATION where;
    const SIZE_T got = VirtualQuery(at, &where, sizeof where);
    if (got != sizeof where || where.State != MEM_COMMIT || where.RegionSize < 64) {
        UnmapViewOfFile(at);
        return 0;
    }
    film[slot].at = at;
    film[slot].size = (uint64_t)where.RegionSize;
    return 1;
}

uint64_t desk_film_frame(uint64_t slot, uint8_t *out, uint64_t cap) {
    if (slot >= FILMS || !film[slot].at) return 0;
    return desk_film_picture(film[slot].at, film[slot].size, out, cap);
}

// ---- programs ----

static struct { bool used; HANDLE in, out, process, job; } kids[DESK_CHILDREN];
static SRWLOCK kids_mu = SRWLOCK_INIT;

/// One word of a command line, quoted as the C runtime of the program reads it again. Answers how long it was.
static size_t quote(wchar_t *out, const wchar_t *word) {
    size_t n = 0, slashes = 0;
    out[n++] = L'"';
    for (; *word; word++) {
        if (*word == L'\\') { slashes++; out[n++] = L'\\'; continue; }
        if (*word == L'"') { for (; slashes; slashes--) out[n++] = L'\\'; out[n++] = L'\\'; }
        slashes = 0;
        out[n++] = *word;
    }
    for (; slashes; slashes--) out[n++] = L'\\';
    out[n++] = L'"';
    return n;
}

static void shut(HANDLE *h) {
    if (*h) CloseHandle(*h);
    *h = NULL;
}

/// Ends every process of a job and waits for them to be gone, so that their files can be removed.
static void end_job(HANDLE *job) {
    if (!*job) return;
    TerminateJobObject(*job, 1);
    for (int i = 0; i < 200; i++) {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info;
        if (!QueryInformationJobObject(*job, JobObjectBasicAccountingInformation, &info, sizeof info, NULL) || info.ActiveProcesses == 0) break;
        Sleep(10);
    }
    CloseHandle(*job);
    *job = NULL;
}

uint64_t desk_child_start(const uint8_t *words, uint64_t len, uint64_t at) {
    wchar_t *all = wide(words, len);
    // Every letter could need a slash before it.
    wchar_t *line = all ? calloc(2 * (size_t)len + 512, sizeof *line) : NULL;
    if (!line) { free(all); return 0; }
    const int count = MultiByteToWideChar(CP_UTF8, 0, (const char *)words, (int)len, NULL, 0);
    size_t    n = 0, after_program = 0;
    for (int i = 0; i < count; i += (int)wcslen(all + i) + 1) {
        if (n) line[n++] = L' ';
        n += quote(line + n, all + i);
        if (i == 0) after_program = n;
    }

    uint64_t slot = 0;
    AcquireSRWLockExclusive(&kids_mu);
    while (slot < DESK_CHILDREN && kids[slot].used) slot++;
    if (slot < DESK_CHILDREN) kids[slot].used = true;
    ReleaseSRWLockExclusive(&kids_mu);

    SECURITY_ATTRIBUTES pass = { sizeof pass, NULL, TRUE };
    HANDLE              in[2] = {0}, out[2] = {0}, none = NULL;
    PROCESS_INFORMATION got = {0};
    bool                good = slot < DESK_CHILDREN && CreatePipe(&in[1], &in[0], &pass, 1 << 16) && CreatePipe(&out[0], &out[1], &pass, 1 << 16);
    if (good) {
        SetHandleInformation(in[0], HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out[0], HANDLE_FLAG_INHERIT, 0);
        none = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &pass, OPEN_EXISTING, 0, NULL);
        // There are no numbers for files here, so a browser is told where its pipes are. Right after
        // the program, before every other word, so that a URL never hides this switch.
        if (at == DESK_AT_PIPES) {
            wchar_t    pipes[128];
            const int  added = swprintf(pipes, 128, L" --remote-debugging-io-pipes=%llu,%llu", (unsigned long long)(uintptr_t)in[1], (unsigned long long)(uintptr_t)out[1]);
            if (added > 0 && after_program > 0 && n + (size_t)added < 2 * (size_t)len + 512) {
                memmove(line + after_program + added, line + after_program, (n - after_program + 1) * sizeof(wchar_t));
                memcpy(line + after_program, pipes, (size_t)added * sizeof(wchar_t));
                n += (size_t)added;
            }
        }
        // Only these are handed on, whatever else the program has open.
        HANDLE         mine[3] = { in[1], out[1], none };
        STARTUPINFOEXW how = {0};
        SIZE_T         room = 0;
        InitializeProcThreadAttributeList(NULL, 1, 0, &room);
        how.lpAttributeList = malloc(room);
        how.StartupInfo.cb = sizeof how;
        how.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        how.StartupInfo.hStdInput = at == DESK_AT_PIPES ? none : in[1];
        how.StartupInfo.hStdOutput = at == DESK_AT_PIPES ? none : out[1];
        how.StartupInfo.hStdError = none;
        good = how.lpAttributeList && InitializeProcThreadAttributeList(how.lpAttributeList, 1, 0, &room);
        // Without the system's own folder not even its libraries are found.
        wchar_t   around[300] = L"SystemRoot=";
        const int root = (int)wcslen(around);
        GetEnvironmentVariableW(L"SystemRoot", around + root, 300 - root - 2);
        if (good) {
            good = UpdateProcThreadAttribute(how.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, mine, sizeof mine, NULL, NULL) &&
                   CreateProcessW(NULL, line, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, at == DESK_ALONE ? around : NULL, NULL, &how.StartupInfo, &got);
            DeleteProcThreadAttributeList(how.lpAttributeList);
        }
        free(how.lpAttributeList);
    }
    shut(&in[1]);
    shut(&out[1]);
    if (none && none != INVALID_HANDLE_VALUE) CloseHandle(none);
    free(line);
    free(all);
    if (!good) {
        shut(&in[0]);
        shut(&out[0]);
        if (slot < DESK_CHILDREN) kids[slot].used = false;
        return 0;
    }
    // What it starts ends with it, and it with this program.
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION rule = {0};
        rule.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        // One that is left alone is given something from a stranger to read: it gets no endless time or memory.
        if (at == DESK_ALONE) {
            rule.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_PROCESS_TIME;
            rule.BasicLimitInformation.PerProcessUserTimeLimit.QuadPart = 10LL * 10000000;
            rule.ProcessMemoryLimit = (SIZE_T)512 << 20;
        }
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &rule, sizeof rule);
        AssignProcessToJobObject(job, got.hProcess);
    }
    ResumeThread(got.hThread);
    CloseHandle(got.hThread);
    kids[slot].in = in[0];
    kids[slot].out = out[0];
    kids[slot].process = got.hProcess;
    kids[slot].job = job;
    return slot + 1;
}

uint64_t desk_child_say(uint64_t id, const uint8_t *text, uint64_t len) {
    if (id == 0 || id > DESK_CHILDREN) return 0;
    for (uint64_t at = 0; at < len;) {
        DWORD       n = 0;
        const DWORD most = len - at > (1 << 20) ? 1 << 20 : (DWORD)(len - at);
        if (!kids[id - 1].in || !WriteFile(kids[id - 1].in, text + at, most, &n, NULL)) return 0;
        at += n;
    }
    return 1;
}

uint64_t desk_child_hush(uint64_t id) {
    if (id == 0 || id > DESK_CHILDREN) return 0;
    shut(&kids[id - 1].in);
    return 1;
}

uint64_t desk_child_hear(uint64_t id, uint8_t *out, uint64_t cap, uint64_t ms) {
    if (id == 0 || id > DESK_CHILDREN) return 0;
    if (ms != DESK_QUIET) {
        // A pipe can not be waited for with a limit, so it is looked at now and then.
        DWORD there = 0;
        for (uint64_t gone = 0;; gone += 10) {
            if (!PeekNamedPipe(kids[id - 1].out, NULL, 0, NULL, &there, NULL)) return 0;
            if (there) break;
            if (gone >= ms) return DESK_QUIET;
            Sleep(10);
        }
    }
    DWORD n = 0;
    return ReadFile(kids[id - 1].out, out, cap > (1 << 20) ? 1 << 20 : (DWORD)cap, &n, NULL) ? n : 0;
}

uint64_t desk_child_end(uint64_t id, uint64_t ms) {
    if (id == 0 || id > DESK_CHILDREN) return 0;
    desk_child_hush(id);
    DWORD      code = 1;
    const bool gone = WaitForSingleObject(kids[id - 1].process, ms > 60000 ? 60000 : (DWORD)ms) == WAIT_OBJECT_0;
    if (gone) GetExitCodeProcess(kids[id - 1].process, &code);
    else TerminateProcess(kids[id - 1].process, 1);
    end_job(&kids[id - 1].job);
    WaitForSingleObject(kids[id - 1].process, 5000);
    shut(&kids[id - 1].process);
    shut(&kids[id - 1].out);
    AcquireSRWLockExclusive(&kids_mu);
    kids[id - 1].used = false;
    ReleaseSRWLockExclusive(&kids_mu);
    return gone && code == 0;
}

// ---- secrets ----

uint64_t desk_secret_keep(const uint8_t *name, uint64_t len, const uint8_t *secret, uint64_t n) {
    wchar_t *w = wide(name, len);
    if (!w || n > CRED_MAX_CREDENTIAL_BLOB_SIZE) { free(w); return 0; }
    CREDENTIALW c = { .Type = CRED_TYPE_GENERIC, .TargetName = w, .UserName = w, .CredentialBlob = (LPBYTE)secret, .CredentialBlobSize = (DWORD)n, .Persist = CRED_PERSIST_LOCAL_MACHINE };
    const bool  good = CredWriteW(&c, 0);
    free(w);
    return good;
}

uint64_t desk_secret_read(const uint8_t *name, uint64_t len, uint8_t *out, uint64_t cap) {
    wchar_t     *w = wide(name, len);
    CREDENTIALW *c = NULL;
    uint64_t     n = 0;
    if (w && CredReadW(w, CRED_TYPE_GENERIC, 0, &c)) {
        if (c->CredentialBlobSize <= cap) { n = c->CredentialBlobSize; memcpy(out, c->CredentialBlob, n); }
        SecureZeroMemory(c->CredentialBlob, c->CredentialBlobSize);
        CredFree(c);
    }
    free(w);
    return n;
}

uint64_t desk_secret_forget(const uint8_t *name, uint64_t len) {
    wchar_t   *w = wide(name, len);
    const bool good = w && CredDeleteW(w, CRED_TYPE_GENERIC, 0);
    free(w);
    return good;
}

// ---- notifications ----

/// The program's own icon, which is resource 1 of the exe. Without one, the system's sign.
static HICON app_icon(int cx, int cy, bool *owned) {
    HICON ic = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR);
    if (ic) {
        if (owned) *owned = true;
        return ic;
    }
    if (owned) *owned = false;
    return LoadIconW(NULL, IDI_APPLICATION);
}

/// The size of an icon beside the clock, at the system's DPI.
static void icon_size(int *cx, int *cy) {
    UINT dpi = GetDpiForSystem();
    if (dpi < 48) dpi = 96;
    *cx = GetSystemMetricsForDpi(SM_CXSMICON, dpi);
    *cy = GetSystemMetricsForDpi(SM_CYSMICON, dpi);
    if (*cx < 1) *cx = 16;
    if (*cy < 1) *cy = 16;
}

typedef struct { wchar_t title[64], body[256]; } Note;

/// As much of a text as there is room for, never half of a sign that takes two places.
static void fit_text(wchar_t *out, size_t room, const wchar_t *from) {
    size_t n = wcslen(from);
    if (n >= room) {
        n = room - 2;
        if (from[n - 1] >= 0xD800 && from[n - 1] < 0xDC00) n--;
        out[n] = 0x2026;
        out[n + 1] = 0;
    } else out[n] = 0;
    memcpy(out, from, n * sizeof *out);
}

/// One belongs to a sign beside the clock, so there is one for as long as the note is shown.
static DWORD WINAPI show_note(void *arg) {
    Note *note = arg;
    int   cx = 16, cy = 16;
    icon_size(&cx, &cy);
    bool  owned = false;
    HICON icon = app_icon(cx, cy, &owned);
    HWND  w = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    if (w) {
        NOTIFYICONDATAW d = { .cbSize = sizeof d, .hWnd = w, .uID = 1, .uFlags = NIF_ICON | NIF_TIP | NIF_INFO, .hIcon = icon, .dwInfoFlags = NIIF_NONE | NIIF_RESPECT_QUIET_TIME };
        wcscpy(d.szTip, L"Krew");
        wcscpy(d.szInfoTitle, note->title);
        wcscpy(d.szInfo, note->body);
        Shell_NotifyIconW(NIM_ADD, &d);
        const ULONGLONG by = GetTickCount64() + 8000;
        for (ULONGLONG now; (now = GetTickCount64()) < by;) {
            MSG m;
            MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(by - now), QS_ALLINPUT);
            while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        }
        Shell_NotifyIconW(NIM_DELETE, &d);
        DestroyWindow(w);
    }
    if (owned && icon) DestroyIcon(icon);
    free(note);
    return 0;
}

uint64_t desk_notify(const uint8_t *title, uint64_t title_len, const uint8_t *body, uint64_t body_len) {
    wchar_t *t = wide(title, title_len), *b = wide(body, body_len);
    Note    *note = calloc(1, sizeof *note);
    HANDLE   thread = NULL;
    if (t && b && note) {
        fit_text(note->title, 64, t);
        // Without words there is no note.
        fit_text(note->body, 256, *b ? b : L" ");
        thread = CreateThread(NULL, 0, show_note, note, 0, NULL);
    }
    free(t);
    free(b);
    if (!thread) { free(note); return 0; }
    CloseHandle(thread);
    return 1;
}

// ---- the notification area ----

// A hidden top-level window of the UI thread for the icon's clicks and the desktop's broadcasts.
// Its messages are pumped by the thread that made it, the one that runs the program's window.
#define TRAY_CLASS L"KrewTrayWindow"
#define TRAY_CALL (WM_APP + 0x60)
#define TRAY_LINES 4
#define TRAY_LINE_MAX 64
static HICON dotted_icon(HICON base, int cx, int cy);
static void taskbar_again(void);
static struct {
    HWND    hwnd;
    HICON   icon;
    bool    icon_owned;
    HICON   icon_dot;
    bool    dot;
    bool    added;
    UINT    taskbar;
    UINT    show;
    wchar_t key[256];
    wchar_t tip[128];
    wchar_t lines[TRAY_LINES][TRAY_LINE_MAX];
    int     count;
} tray;
static volatile LONG tray_pending;

/// The icon beside the clock as it looks now: with the small red dot when something is unread.
static HICON tray_icon_now(void) {
    if (tray.dot && !tray.icon_dot && tray.icon) {
        int cx = 16, cy = 16;
        icon_size(&cx, &cy);
        tray.icon_dot = dotted_icon(tray.icon, cx, cy);
    }
    return tray.dot && tray.icon_dot ? tray.icon_dot : tray.icon;
}

/// What this user's copy of the program is called, apart for each test tray that is asked for.
static void instance_key(wchar_t *out, size_t cap) {
    wchar_t user[128] = L"user";
    DWORD   n = 128;
    if (!GetUserNameW(user, &n) || user[0] == 0) wcscpy(user, L"user");
    wchar_t tag[64] = L"";
    DWORD   got = GetEnvironmentVariableW(L"KREW_TEST_TRAY", tag, 64);
    size_t  w = 0;
    if (got > 0 && got < 64 && !(got == 1 && tag[0] == L'0')) {
        for (DWORD i = 0; i < got && w < 40; i++) {
            wchar_t c = tag[i];
            if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-') tag[w++] = c;
        }
        if (w == 0) { tag[0] = L't'; tag[1] = L'e'; tag[2] = L's'; tag[3] = L't'; w = 4; }
    }
    tag[w] = 0;
    wchar_t all[256];
    wcscpy(all, L"krew");
    if (w > 0) { wcscat(all, L"-test-"); wcscat(all, tag); }
    wcscat(all, L"-");
    wcscat(all, user);
    wcsncpy(out, all, cap - 1);
    out[cap - 1] = 0;
}

static void tray_request(uint64_t what) {
    InterlockedExchange(&tray_pending, (LONG)what);
    desk_wake();
}

/// For the tests: Explorer does not answer in the first four seconds.
static bool tray_late(void) {
    static ULONGLONG first = 0;
    if (first == 0) first = GetTickCount64();
    return GetTickCount64() - first < 4000 && GetEnvironmentVariableW(L"KREW_TEST_TRAY_LATE", NULL, 0) > 0;
}

/// The timer that tries again as long as the icon is not there.
#define TRAY_AGAIN 1

static bool tray_add(void) {
    if (!tray.hwnd) return false;
    NOTIFYICONDATAW d;
    memset(&d, 0, sizeof d);
    d.cbSize = sizeof d;
    d.hWnd = tray.hwnd;
    d.uID = 1;
    d.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    d.uCallbackMessage = TRAY_CALL;
    d.hIcon = tray_icon_now();
    wcsncpy(d.szTip, tray.tip, sizeof d.szTip / sizeof d.szTip[0] - 1);
    d.szTip[sizeof d.szTip / sizeof d.szTip[0] - 1] = 0;
    // Explorer may be too busy to answer, above all right after signing in to Windows. It may have taken the icon all the same.
    tray.added = !tray_late() && (Shell_NotifyIconW(NIM_ADD, &d) || Shell_NotifyIconW(NIM_MODIFY, &d));
    if (tray.added) KillTimer(tray.hwnd, TRAY_AGAIN); else SetTimer(tray.hwnd, TRAY_AGAIN, 2000, NULL);
    return tray.added;
}

static void tray_refresh(void) {
    if (!tray.hwnd) return;
    if (!tray.added) { (void)tray_add(); return; }
    NOTIFYICONDATAW d;
    memset(&d, 0, sizeof d);
    d.cbSize = sizeof d;
    d.hWnd = tray.hwnd;
    d.uID = 1;
    d.uFlags = NIF_TIP;
    wcsncpy(d.szTip, tray.tip, sizeof d.szTip / sizeof d.szTip[0] - 1);
    d.szTip[sizeof d.szTip / sizeof d.szTip[0] - 1] = 0;
    if (!Shell_NotifyIconW(NIM_MODIFY, &d)) (void)tray_add();
}

/// Gives the icon beside the clock another picture: with the red dot, or without it.
static void tray_refresh_icon(void) {
    if (!tray.hwnd) return;
    if (!tray.added) { (void)tray_add(); return; }
    NOTIFYICONDATAW d;
    memset(&d, 0, sizeof d);
    d.cbSize = sizeof d;
    d.hWnd = tray.hwnd;
    d.uID = 1;
    d.uFlags = NIF_ICON | NIF_TIP;
    d.hIcon = tray_icon_now();
    wcsncpy(d.szTip, tray.tip, sizeof d.szTip / sizeof d.szTip[0] - 1);
    d.szTip[sizeof d.szTip / sizeof d.szTip[0] - 1] = 0;
    if (!Shell_NotifyIconW(NIM_MODIFY, &d)) (void)tray_add();
}

static void tray_words(const uint8_t *tip, uint64_t tip_len, const uint8_t *menu, uint64_t menu_len) {
    wchar_t *t = tip && tip_len ? wide(tip, tip_len) : NULL;
    if (t) {
        wcsncpy(tray.tip, t, sizeof tray.tip / sizeof tray.tip[0] - 1);
        tray.tip[sizeof tray.tip / sizeof tray.tip[0] - 1] = 0;
        free(t);
    }
    tray.count = 0;
    wchar_t *m = menu && menu_len ? wide(menu, menu_len) : NULL;
    if (m) {
        wchar_t *p = m;
        while (*p && tray.count < TRAY_LINES) {
            wchar_t *e = p;
            while (*e && *e != L'\n') e++;
            size_t n = (size_t)(e - p);
            if (n >= TRAY_LINE_MAX) n = TRAY_LINE_MAX - 1;
            if (n > 0) {
                wmemcpy(tray.lines[tray.count], p, n);
                tray.lines[tray.count][n] = 0;
                tray.count++;
            }
            p = *e ? e + 1 : e;
        }
        free(m);
    }
}

static LRESULT CALLBACK tray_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (tray.taskbar != 0 && msg == tray.taskbar) {
        // Explorer began anew: the old icon went with it.
        tray.added = false;
        (void)tray_add();
        taskbar_again();
        return 0;
    }
    if (msg == WM_TIMER && wp == TRAY_AGAIN) {
        if (tray.added) KillTimer(hwnd, TRAY_AGAIN); else (void)tray_add();
        return 0;
    }
    if (tray.show != 0 && msg == tray.show) {
        tray_request(1);
        return 0;
    }
    if (msg == TRAY_CALL) {
        UINT ev = LOWORD((DWORD_PTR)lp);
        if (ev == WM_LBUTTONUP) { tray_request(1); return 0; }
        if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
            HMENU m = CreatePopupMenu();
            if (!m) return 0;
            int n = tray.count;
            for (int i = 0; i < n; i++) {
                // The first line shows the window, the last quits; in between are the call's.
                UINT id = i == 0 ? 1u : (i == n - 1 ? 4u : (i == 1 ? 2u : 3u));
                if (i == n - 1 && i > 0) AppendMenuW(m, MF_SEPARATOR, 0, NULL);
                AppendMenuW(m, MF_STRING, id, tray.lines[i]);
            }
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);
            (void)TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(m);
            PostMessageW(hwnd, WM_NULL, 0, 0);
            return 0;
        }
        return 0;
    }
    if (msg == WM_COMMAND) {
        UINT id = LOWORD(wp);
        if (id >= 1 && id <= 4) tray_request(id);
        return 0;
    }
    if (msg == WM_QUERYENDSESSION) return TRUE;
    if (msg == WM_ENDSESSION) {
        if (wp) tray_request(4);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

uint64_t desk_tray_start(const uint8_t *tip, uint64_t tip_len, const uint8_t *menu, uint64_t menu_len) {
    if (tray.hwnd) {
        tray_words(tip, tip_len, menu, menu_len);
        tray_refresh();
        return 1;
    }
    instance_key(tray.key, sizeof tray.key / sizeof tray.key[0]);
    HINSTANCE    inst = GetModuleHandleW(NULL);
    static bool  class_ready = false;
    if (!class_ready) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = tray_proc;
        wc.hInstance = inst;
        wc.lpszClassName = TRAY_CLASS;
        ATOM a = RegisterClassExW(&wc);
        class_ready = (a != 0) || (GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
    }
    if (!class_ready) return 0;
    tray.taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    tray.show = RegisterWindowMessageW(L"KrewTrayShow");
    int cx = 16, cy = 16;
    icon_size(&cx, &cy);
    tray.icon = app_icon(cx, cy, &tray.icon_owned);
    tray.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, TRAY_CLASS, tray.key, WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    if (!tray.hwnd) {
        if (tray.icon_owned && tray.icon) DestroyIcon(tray.icon);
        tray.icon = NULL;
        tray.icon_owned = false;
        return 0;
    }
    tray_words(tip, tip_len, menu, menu_len);
    tray.added = false;
    (void)tray_add();
    return 1;
}

uint64_t desk_tray_set(const uint8_t *tip, uint64_t tip_len, const uint8_t *menu, uint64_t menu_len) {
    if (!tray.hwnd) return 0;
    tray_words(tip, tip_len, menu, menu_len);
    tray_refresh();
    return 1;
}

uint64_t desk_tray_take(void) { return (uint64_t)(ULONG)InterlockedExchange(&tray_pending, 0); }

uint64_t desk_tray_stop(void) {
    if (tray.hwnd) {
        NOTIFYICONDATAW d;
        memset(&d, 0, sizeof d);
        d.cbSize = sizeof d;
        d.hWnd = tray.hwnd;
        d.uID = 1;
        (void)Shell_NotifyIconW(NIM_DELETE, &d);
        DestroyWindow(tray.hwnd);
        tray.hwnd = NULL;
    }
    if (tray.icon_owned && tray.icon) DestroyIcon(tray.icon);
    if (tray.icon_dot) DestroyIcon(tray.icon_dot);
    tray.icon = NULL;
    tray.icon_dot = NULL;
    tray.icon_owned = false;
    tray.dot = false;
    tray.added = false;
    tray.count = 0;
    InterlockedExchange(&tray_pending, 0);
    return 1;
}

// ---- one copy for each user ----

uint64_t desk_one_start(void) {
    wchar_t key[256], name[280];
    instance_key(key, sizeof key / sizeof key[0]);
    wcscpy(name, L"Local\\");
    wcscat(name, key);
    HANDLE m = CreateMutexW(NULL, TRUE, name);
    DWORD  err = GetLastError();
    if (m && err == ERROR_ALREADY_EXISTS) {
        CloseHandle(m);
        HWND w = NULL;
        for (int i = 0; i < 200 && !(w = FindWindowW(TRAY_CLASS, key)); i++) Sleep(10);
        if (w) PostMessageW(w, RegisterWindowMessageW(L"KrewTrayShow"), 0, 0);
        return 0;
    }
    // The handle stays open for as long as the program, which is the name's life.
    return 1;
}

// ---- emoji ----

// Microsoft has Direct2D and DirectWrite for C++ alone. This is all that is needed of them: places in the
// tables of their objects.
extern HRESULT WINAPI DWriteCreateFactory(int kind, const IID *what, IUnknown **out);
#define CALL(p, place, back, ...) ((back(STDMETHODCALLTYPE *)(void *, __VA_ARGS__))(*(void ***)(p))[place])
#define CALL0(p, place, back) ((back(STDMETHODCALLTYPE *)(void *))(*(void ***)(p))[place])
enum {
    WRITE_TEXT_FORMAT = 15,
    DRAW_ON_PICTURE = 13,
    TARGET_BRUSH = 8, TARGET_TEXT = 27, TARGET_CLEAR = 47, TARGET_BEGIN = 48, TARGET_END = 49,
};

enum { WIDE = 256 };
/// What emoji are drawn with. It is made once: making it takes far longer than drawing with it.
static struct {
    IWICBitmap *board;
    void       *how, *target, *ink;
} brushes;
static SRWLOCK   brushes_lock = SRWLOCK_INIT;
static INIT_ONCE brushes_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK make_brushes(INIT_ONCE *once, void *arg, void **out) {
    (void)once; (void)arg; (void)out;
    static const GUID write_id = { 0xb859ee5a, 0xd838, 0x4b5b, { 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48 } };
    static const GUID draw_id = { 0x06152247, 0x6f50, 0x465a, { 0x92, 0x45, 0x11, 0x8b, 0xfd, 0x3b, 0x60, 0x07 } };
    static const D2D1_RENDER_TARGET_PROPERTIES props = {
        .type = D2D1_RENDER_TARGET_TYPE_SOFTWARE, .pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, .dpiX = 96, .dpiY = 96,
    };
    static const D2D1_COLOR_F grey = { 0.5f, 0.5f, 0.5f, 1 };
    // Every thread that has not chosen otherwise can use COM from here on, until the program ends.
    CO_MTA_USAGE_COOKIE keep;
    if (FAILED(CoIncrementMTAUsage(&keep))) return TRUE;
    IUnknown           *write = NULL;
    IWICImagingFactory *wic = NULL;
    void               *draw = NULL;
    if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &draw_id, NULL, &draw)) &&
        SUCCEEDED(DWriteCreateFactory(0, &write_id, &write)) &&
        SUCCEEDED(CALL(write, WRITE_TEXT_FORMAT, HRESULT, const wchar_t *, void *, int, int, int, float, const wchar_t *, void **)(write, L"Segoe UI Emoji", NULL, 400, 0, 5, 144.0f, L"en-us", &brushes.how)) &&
        SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&wic)) &&
        SUCCEEDED(IWICImagingFactory_CreateBitmap(wic, WIDE, WIDE, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &brushes.board)) &&
        SUCCEEDED(CALL(draw, DRAW_ON_PICTURE, HRESULT, IWICBitmap *, const D2D1_RENDER_TARGET_PROPERTIES *, void **)(draw, brushes.board, &props, &brushes.target)))
        CALL(brushes.target, TARGET_BRUSH, HRESULT, const D2D1_COLOR_F *, const void *, void **)(brushes.target, &grey, NULL, &brushes.ink);
    // What was made holds on to these itself.
    if (wic) IUnknown_Release((IUnknown *)wic);
    if (write) IUnknown_Release(write);
    if (draw) IUnknown_Release((IUnknown *)draw);
    return TRUE;
}

uint64_t desk_emoji(const uint8_t *text, uint64_t len, uint64_t size, uint8_t *out, uint64_t cap) {
    if (!text || len == 0 || len > 128 || size == 0 || size > 512 || !out || cap < size * size * 4) return 0;
    InitOnceExecuteOnce(&brushes_once, make_brushes, NULL, NULL);
    if (!brushes.ink) return 0;
    uint64_t           ok = 0;
    wchar_t           *w = wide(text, len);
    uint8_t           *px = malloc(WIDE * WIDE * 4);
    const D2D1_RECT_F  all = { 8, 8, 4096, WIDE };
    const D2D1_COLOR_F clear = { 0, 0, 0, 0 };
    if (w && px) {
        AcquireSRWLockExclusive(&brushes_lock);
        void *const on = brushes.target;
        CALL0(on, TARGET_BEGIN, void)(on);
        CALL(on, TARGET_CLEAR, void, const D2D1_COLOR_F *)(on, &clear);
        // 4: in colour.
        CALL(on, TARGET_TEXT, void, const wchar_t *, UINT32, void *, const D2D1_RECT_F *, void *, int, int)(on, w, (UINT32)wcslen(w), brushes.how, &all, brushes.ink, 4, 0);
        const bool drawn = SUCCEEDED(CALL(on, TARGET_END, HRESULT, UINT64 *, UINT64 *)(on, NULL, NULL)) && SUCCEEDED(IWICBitmap_CopyPixels(brushes.board, NULL, WIDE * 4, WIDE * WIDE * 4, px));
        ReleaseSRWLockExclusive(&brushes_lock);
        ok = drawn && desk_fit(px, WIDE, WIDE, WIDE * 4, true, (uint32_t)size, out);
    }
    free(px);
    free(w);
    return ok;
}

// ---- what the program asks of Windows beside its window ----

/// One line for the tests that watch what this program does, where KREW_TEST_UI names a file.
static void ui_log(const char *line) {
    static wchar_t path[1024];
    static bool    looked;
    if (!looked) {
        looked = true;
        DWORD n = GetEnvironmentVariableW(L"KREW_TEST_UI", path, 1024);
        if (n == 0 || n >= 1024) path[0] = 0;
    }
    if (!path[0]) return;
    FILE *f = _wfopen(path, L"a");
    if (!f) return;
    fputs(line, f);
    fputc('\n', f);
    fclose(f);
}

static HMODULE winmm_module(void) {
    static HMODULE module;
    static LONG    tried;
    if (InterlockedCompareExchange(&tried, 1, 0) == 0) module = LoadLibraryW(L"winmm.dll");
    return module;
}

typedef BOOL(WINAPI *PlayWaveFn)(LPCWSTR, HMODULE, DWORD);
static PlayWaveFn play_wave;

/// winmm is taken in at the first sound, so that the program starts without it and is not tied to it.
static void winmm_ready(void) {
    static LONG tried;
    if (InterlockedCompareExchange(&tried, 1, 0) != 0) return;
    HMODULE m = winmm_module();
    if (!m) return;
    union { FARPROC f; PlayWaveFn p; } wave;
    wave.f = GetProcAddress(m, "PlaySoundW");
    play_wave = wave.p;
}

// ---- keys that work everywhere: only the chosen keys are ever asked for ----

#define KEY_SLOTS 3
static SRWLOCK  keys_lock = SRWLOCK_INIT;
static uint64_t keys_chosen[KEY_SLOTS];
static uint8_t  keys_was[KEY_SLOTS];
static uint8_t  keys_asked[32];
static bool     keys_talk, keys_blocked, keys_locked;
static uint8_t  keys_mute_edge, keys_deaf_edge;
static HANDLE   keys_thread, keys_wake;

static void note_asked(unsigned vk) {
    if (vk >= 256) return;
    if (keys_asked[vk >> 3] & (1u << (vk & 7))) return;
    keys_asked[vk >> 3] |= (uint8_t)(1u << (vk & 7));
    char line[48];
    snprintf(line, sizeof line, "asked %u", vk);
    ui_log(line);
}

/// Whether the desktop that has the input is another one: the workstation is locked or a secure desktop is up.
static bool input_locked(void) {
    HDESK desk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desk) return true;
    wchar_t name[64];
    DWORD   got = 0;
    const bool ours = GetUserObjectInformationW(desk, UOI_NAME, name, sizeof name, &got) && wcscmp(name, L"Default") == 0;
    CloseDesktop(desk);
    return !ours;
}

/// Polls only the chosen keys, about every 10 ms, and only while any is chosen. There is no hook and no
/// raw input: a key that is not chosen is never looked at, and a game keeps every key it is given.
static DWORD WINAPI keys_proc(void *arg) {
    (void)arg;
    uint64_t tick = 0;
    bool     ticking = false;
    // A timer of its own at about 10 ms, which does not make the whole program's timers finer.
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, 0x00000002u /* high resolution */, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(NULL, FALSE, NULL);
    for (;;) {
        bool any = false;
        AcquireSRWLockShared(&keys_lock);
        for (int i = 0; i < KEY_SLOTS; i++) if (keys_chosen[i]) any = true;
        ReleaseSRWLockShared(&keys_lock);
        if (any && !ticking) {
            if (timer) {
                LARGE_INTEGER due;
                due.QuadPart = -10000;  // 1 ms from now; every 10 ms after
                SetWaitableTimer(timer, &due, 10, NULL, NULL, FALSE);
            }
            ticking = true;
        } else if (!any && ticking) {
            if (timer) CancelWaitableTimer(timer);
            ticking = false;
        }
        if (any && timer) {
            HANDLE waits[2] = { keys_wake, timer };
            WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        } else {
            WaitForSingleObject(keys_wake, any ? 10 : INFINITE);
        }
        bool nudge = false;
        AcquireSRWLockExclusive(&keys_lock);
        uint64_t chosen[KEY_SLOTS];
        any = false;
        for (int i = 0; i < KEY_SLOTS; i++) { chosen[i] = keys_chosen[i]; if (chosen[i]) any = true; }
        if (!any) { ReleaseSRWLockExclusive(&keys_lock); continue; }
        tick++;
        // The lock is looked at ten times a second while the talk key is chosen, and never without it.
        if (chosen[0]) {
            if (tick % 10 == 0) keys_locked = input_locked();
        } else {
            keys_locked = false;
        }
        for (int i = 0; i < KEY_SLOTS; i++) {
            if (chosen[i] == 0) { keys_was[i] = 0; if (i == 0 && keys_talk) { keys_talk = false; nudge = true; } continue; }
            const unsigned vk = (unsigned)(chosen[i] & 0xff);
            const unsigned mods = (unsigned)((chosen[i] >> 8) & 7);
            note_asked(vk);
            bool down = (GetAsyncKeyState((int)vk) & 0x8000) != 0;
            if (down && (mods & 1)) { note_asked(VK_CONTROL); if (!(GetAsyncKeyState(VK_CONTROL) & 0x8000)) down = false; }
            if (down && (mods & 2)) { note_asked(VK_SHIFT); if (!(GetAsyncKeyState(VK_SHIFT) & 0x8000)) down = false; }
            if (down && (mods & 4)) { note_asked(VK_MENU); if (!(GetAsyncKeyState(VK_MENU) & 0x8000)) down = false; }
            if (i == 0) {
                const bool phys = down;
                if (!phys) keys_blocked = false;
                if (keys_locked && phys) keys_blocked = true;
                keys_was[0] = phys ? 1 : 0;
                // Locked: the microphone closes and the key has to be let go of before it opens again.
                const bool on = phys && !keys_locked && !keys_blocked;
                if (on != keys_talk) { keys_talk = on; nudge = true; }
            } else {
                if (down && !keys_was[i]) {
                    if (i == 1) keys_mute_edge = 1; else keys_deaf_edge = 1;
                    nudge = true;
                }
                keys_was[i] = down ? 1 : 0;
            }
        }
        ReleaseSRWLockExclusive(&keys_lock);
        if (nudge) desk_wake();
    }
}

uint64_t desk_keys_watch(uint64_t talk, uint64_t mute, uint64_t deaf) {
    const uint64_t now[KEY_SLOTS] = { talk, mute, deaf };
    bool     changed = false, nudge = false;
    AcquireSRWLockExclusive(&keys_lock);
    for (int i = 0; i < KEY_SLOTS; i++) if (now[i] != keys_chosen[i]) changed = true;
    if (changed) {
        const bool was_talk = keys_talk;
        for (int i = 0; i < KEY_SLOTS; i++) { keys_chosen[i] = now[i]; keys_was[i] = 0; }
        keys_mute_edge = keys_deaf_edge = 0;
        keys_talk = false;
        keys_blocked = keys_locked = false;
        nudge = was_talk;
        char line[128];
        snprintf(line, sizeof line, "watch %llu %llu %llu", (unsigned long long)talk, (unsigned long long)mute, (unsigned long long)deaf);
        ui_log(line);
    }
    const bool any = talk || mute || deaf;
    ReleaseSRWLockExclusive(&keys_lock);
    if (changed) {
        if (any && !keys_wake) keys_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (any && keys_wake && !keys_thread) keys_thread = CreateThread(NULL, 0, keys_proc, NULL, 0, NULL);
        if (keys_wake) SetEvent(keys_wake);
    }
    if (nudge) desk_wake();
    return 1;
}

uint64_t desk_keys_take(void) {
    AcquireSRWLockExclusive(&keys_lock);
    const uint64_t bits = (keys_talk ? 1u : 0u) | (keys_mute_edge ? 2u : 0u) | (keys_deaf_edge ? 4u : 0u) | (keys_locked ? 8u : 0u);
    keys_mute_edge = keys_deaf_edge = 0;
    ReleaseSRWLockExclusive(&keys_lock);
    return bits;
}

uint64_t desk_keys_asked(uint8_t *out, uint64_t cap) {
    if (!out || cap < 32) return 0;
    AcquireSRWLockShared(&keys_lock);
    memcpy(out, keys_asked, 32);
    ReleaseSRWLockShared(&keys_lock);
    return 32;
}

// ---- choosing a key: the window's own keys, while a field waits for one ----

static HWND      ui_window;
static WNDPROC   ui_original;
static UINT      taskbar_created_msg;
static volatile LONG capture_result;
static bool      capture_on;

static void capture_done(LONG result) {
    capture_on = false;
    InterlockedExchange(&capture_result, result);
    desk_wake();
}

static LRESULT CALLBACK ui_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp);

static BOOL CALLBACK look_ui_window(HWND w, LPARAM arg) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    wchar_t cls[64];
    if (!GetClassNameW(w, cls, 64) || wcscmp(cls, L"BloodUiWindowClass") != 0) return TRUE;
    *(HWND *)arg = w;
    return FALSE;
}

/// Takes the program's window over for the taskbar's messages and for the choosing of a key, once.
static bool ui_ensure_attached(void) {
    if (ui_window && IsWindow(ui_window)) return true;
    HWND w = NULL;
    EnumWindows(look_ui_window, (LPARAM)&w);
    if (!w) return false;
    taskbar_created_msg = RegisterWindowMessageW(L"TaskbarButtonCreated");
    LONG_PTR old = SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)ui_proc);
    if (!old) return false;
    ui_original = (WNDPROC)old;
    ui_window = w;
    ui_log("attached");
    return true;
}

static LRESULT CALLBACK ui_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (taskbar_created_msg != 0 && msg == taskbar_created_msg) {
        taskbar_again();
        return CallWindowProcW(ui_original, w, msg, wp, lp);
    }
    if (capture_on) {
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
            if ((lp & (1 << 30)) != 0) return 0;
            const UINT vk = (UINT)wp;
            if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) return 0;
            if (vk == VK_ESCAPE) { capture_done(1); return 0; }
            if (vk == VK_BACK) { capture_done(2); return 0; }
            uint64_t mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= 1;
            if (GetKeyState(VK_SHIFT) & 0x8000) mods |= 2;
            if (GetKeyState(VK_MENU) & 0x8000) mods |= 4;
            capture_done((LONG)(0x100 + (vk & 0xff) + (mods << 8)));
            return 0;
        }
        if (msg == WM_KEYUP || msg == WM_SYSKEYUP || msg == WM_CHAR || msg == WM_SYSCHAR) return 0;
        if (msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN) {
            const UINT vk = msg == WM_MBUTTONDOWN ? 4 : (HIWORD(wp) == 1 ? 5 : 6);
            uint64_t mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= 1;
            if (GetKeyState(VK_SHIFT) & 0x8000) mods |= 2;
            if (GetKeyState(VK_MENU) & 0x8000) mods |= 4;
            capture_done((LONG)(0x100 + vk + (mods << 8)));
            return 0;
        }
        if (msg == WM_MBUTTONUP || msg == WM_XBUTTONUP) return 0;
    }
    return CallWindowProcW(ui_original, w, msg, wp, lp);
}

uint64_t desk_key_capture(uint64_t on) {
    if (!on) { capture_on = false; return 1; }
    if (!ui_ensure_attached()) return 0;
    capture_on = true;
    InterlockedExchange(&capture_result, 0);
    return 1;
}

uint64_t desk_key_capture_take(void) { return (uint64_t)(ULONG)InterlockedExchange(&capture_result, 0); }

static void key_part(unsigned vk, wchar_t *out, size_t cap) {
    if (vk >= 4 && vk <= 6) { swprintf(out, cap, L"Mouse %u", vk - 1); return; }
    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    LONG       lp = (LONG)((scan & 0xff) << 16);
    if (scan & 0xff00) lp |= 1 << 24;
    if (GetKeyNameTextW(lp, out, (int)cap) <= 0) swprintf(out, cap, L"Key %u", vk);
}

/// The name of a key as the keyboard names it (GetKeyNameTextW), with the modifiers before it.
uint64_t desk_key_name(uint64_t id, uint8_t *out, uint64_t cap) {
    if (id == 0 || !out || cap == 0) return 0;
    const unsigned vk = (unsigned)(id & 0xff), mods = (unsigned)((id >> 8) & 7);
    wchar_t        all[256] = L"";
    wchar_t        p[64];
    if (mods & 1) { key_part(VK_CONTROL, p, 64); if (all[0]) wcscat(all, L"+"); wcscat(all, p); }
    if (mods & 2) { key_part(VK_SHIFT, p, 64); if (all[0]) wcscat(all, L"+"); wcscat(all, p); }
    if (mods & 4) { key_part(VK_MENU, p, 64); if (all[0]) wcscat(all, L"+"); wcscat(all, p); }
    key_part(vk, p, 64);
    if (all[0]) wcscat(all, L"+");
    wcscat(all, p);
    const int got = WideCharToMultiByte(CP_UTF8, 0, all, -1, (char *)out, (int)cap, NULL, NULL);
    if (got <= 1) return 0;
    return (uint64_t)(got - 1);
}

// ---- short sounds of the program's own ----

typedef struct { double hz, start, len; } Tone;
static const Tone MESSAGE_NOTES[] = { { 932.33, 0.0, 0.10 }, { 698.46, 0.07, 0.22 } };
static const Tone LIVE_NOTES[] = { { 659.25, 0.0, 0.10 }, { 830.61, 0.06, 0.12 }, { 987.77, 0.12, 0.24 } };
#define CHIME_RATE 48000
static uint8_t chime_wave[2][64 * 1024];
static size_t  chime_size[2];
static bool    chime_made[2];

/// A WAVE file in memory, in the manner of the helper's chimes: soft notes that die away, made on the spot.
static void make_chime(int which) {
    if (chime_made[which]) return;
    chime_made[which] = true;
    const Tone *notes = which == 0 ? MESSAGE_NOTES : LIVE_NOTES;
    const size_t count = which == 0 ? sizeof MESSAGE_NOTES / sizeof(Tone) : sizeof LIVE_NOTES / sizeof(Tone);
    const double gain = which == 0 ? 0.15 : 0.13;
    double       end = 0.0;
    for (size_t i = 0; i < count; i++) if (notes[i].start + notes[i].len > end) end = notes[i].start + notes[i].len;
    const size_t frames = (size_t)(end * CHIME_RATE) + 1, bytes = frames * 2;
    if (44 + bytes > sizeof chime_wave[which]) return;
    uint8_t *w = chime_wave[which];
    memset(w, 0, 44);
    uint32_t riff = (uint32_t)(36 + bytes), fmt = 16, rate = CHIME_RATE, data = (uint32_t)bytes;
    uint16_t pcm = 1, chans = 1, align = 2, bits = 16;
    memcpy(w, "RIFF", 4); memcpy(w + 4, &riff, 4); memcpy(w + 8, "WAVEfmt ", 8);
    memcpy(w + 16, &fmt, 4); memcpy(w + 20, &pcm, 2); memcpy(w + 22, &chans, 2); memcpy(w + 24, &rate, 4);
    memcpy(w + 28, &rate, 4); memcpy(w + 32, &align, 2); memcpy(w + 34, &bits, 2);
    memcpy(w + 36, "data", 4); memcpy(w + 40, &data, 4);
    int16_t *samples = (int16_t *)(void *)(w + 44);
    for (size_t i = 0; i < frames; i++) {
        const double t = (double)i / CHIME_RATE;
        double       v = 0.0;
        for (size_t n = 0; n < count; n++) {
            const double s = t - notes[n].start;
            if (s < 0 || s > notes[n].len) continue;
            const double shape = fmin(1.0, s / 0.008) * exp(-5.0 * s / notes[n].len) * fmin(1.0, (notes[n].len - s) / 0.02);
            const double p = 2.0 * 3.14159265358979323846 * notes[n].hz * s;
            v += shape * (sin(p) + 0.25 * sin(2.0 * p) + 0.08 * sin(3.0 * p));
        }
        double x = v * gain;
        if (x > 1.0) x = 1.0;
        if (x < -1.0) x = -1.0;
        samples[i] = (int16_t)(x * 32767.0);
    }
    chime_size[which] = 44 + bytes;
}

uint64_t desk_chime(const uint8_t *what, uint64_t len) {
    int which = -1;
    if (what) {
        if (len == 7 && memcmp(what, "message", 7) == 0) which = 0;
        else if (len == 4 && memcmp(what, "live", 4) == 0) which = 1;
    }
    if (which < 0) return 0;
    make_chime(which);
    if (chime_size[which] == 0) return 0;
    ui_log(which == 0 ? "chime message" : "chime live");
    // A test hears the wave from a file; no speaker of the computer is given a sound.
    wchar_t path[1024];
    const DWORD n = GetEnvironmentVariableW(L"KREW_TEST_CHIME", path, 1024);
    if (n > 0 && n < 1024) {
        wchar_t file[1100];
        swprintf(file, 1100, L"%ls.%ls", path, which == 0 ? L"message" : L"live");
        FILE *f = _wfopen(file, L"wb");
        if (!f) return 0;
        const size_t wrote = fwrite(chime_wave[which], 1, chime_size[which], f);
        fclose(f);
        return wrote == chime_size[which];
    }
    winmm_ready();
    if (!play_wave) return 0;
    return play_wave((LPCWSTR)(const void *)chime_wave[which], NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT) ? 1 : 0;
}

// ---- the taskbar button: its badge and its flashing ----

static const GUID taskbar_clsid = { 0x56fdf344, 0xfd6d, 0x11d0, { 0x95, 0x8a, 0x00, 0x60, 0x97, 0xc9, 0xa0, 0x90 } };
static const GUID taskbar_iid = { 0xea1afb91, 0x9e28, 0x4b86, { 0x90, 0xe9, 0x9e, 0x9f, 0x8a, 0x5e, 0xef, 0xaf } };
#define TB_CALL(p, place, back, ...) ((back(STDMETHODCALLTYPE *)(void *, __VA_ARGS__))(*(void ***)(p))[place])

static void *taskbar_list;
static HICON  overlay_icon;
static int    overlay_have;
static wchar_t overlay_label[16];
static bool   flash_wanted;
static int    overlay_red, overlay_white;

static void release_taskbar(void) {
    if (taskbar_list) {
        IUnknown_Release((IUnknown *)taskbar_list);
        taskbar_list = NULL;
    }
}

static void *get_taskbar(void) {
    if (taskbar_list) return taskbar_list;
    if (!ui_ensure_attached()) return NULL;
    void   *list = NULL;
    HRESULT hr = CoCreateInstance(&taskbar_clsid, NULL, CLSCTX_INPROC_SERVER, &taskbar_iid, &list);
    if (hr == CO_E_NOTINITIALIZED) {
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        hr = CoCreateInstance(&taskbar_clsid, NULL, CLSCTX_INPROC_SERVER, &taskbar_iid, &list);
    }
    if (FAILED(hr) || !list) return NULL;
    hr = TB_CALL(list, 3, HRESULT)(list);
    if (FAILED(hr)) {
        IUnknown_Release((IUnknown *)list);
        return NULL;
    }
    taskbar_list = list;
    return list;
}

typedef struct { HBITMAP bmp; HDC dc; void *bits; HGDIOBJ old; int w, h; } Canvas;

static bool canvas_new(Canvas *c, int w, int h) {
    memset(c, 0, sizeof *c);
    c->w = w;
    c->h = h;
    BITMAPINFO info;
    memset(&info, 0, sizeof info);
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(NULL);
    if (!screen) return false;
    c->bmp = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &c->bits, NULL, 0);
    c->dc = CreateCompatibleDC(screen);
    ReleaseDC(NULL, screen);
    if (!c->bmp || !c->dc || !c->bits) { if (c->bmp) DeleteObject(c->bmp); if (c->dc) DeleteDC(c->dc); return false; }
    c->old = SelectObject(c->dc, c->bmp);
    RECT all = { 0, 0, w, h };
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(c->dc, &all, black);
    DeleteObject(black);
    return true;
}

static void canvas_free(Canvas *c) {
    if (c->dc && c->old) SelectObject(c->dc, c->old);
    if (c->dc) DeleteDC(c->dc);
    if (c->bmp) DeleteObject(c->bmp);
    memset(c, 0, sizeof *c);
}

/// A red disc with the label in white, or a plain red dot for `label == NULL`, at twice the icon's size
/// and brought down with smooth edges. The system's small icon size for the window's DPI is given.
static HICON badge_icon(int cx, int cy, const wchar_t *label) {
    const int w = cx * 2, h = cy * 2;
    if (w < 4 || h < 4 || w > 128 || h > 128) return NULL;
    Canvas disc, ink;
    if (!canvas_new(&disc, w, h)) return NULL;
    if (!canvas_new(&ink, w, h)) { canvas_free(&disc); return NULL; }
    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    HGDIOBJ oldb = SelectObject(disc.dc, white), oldp = SelectObject(disc.dc, GetStockObject(NULL_PEN));
    const int side = w < h ? w : h;
    const int r = label ? side * 46 / 100 : side * 30 / 100;
    Ellipse(disc.dc, w / 2 - r, h / 2 - r, w / 2 + r + 1, h / 2 + r + 1);
    SelectObject(disc.dc, oldb);
    SelectObject(disc.dc, oldp);
    DeleteObject(white);
    if (label && *label) {
        const int ih = (int)(h * (wcslen(label) > 1 ? 0.50 : 0.60));
        HFONT font = CreateFontW(-ih, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        HGDIOBJ oldf = SelectObject(ink.dc, font);
        SetBkMode(ink.dc, TRANSPARENT);
        SetTextColor(ink.dc, RGB(255, 255, 255));
        RECT box = { 0, -2, w, h - 2 };
        wchar_t text[16];
        wcsncpy(text, label, 15);
        text[15] = 0;
        DrawTextW(ink.dc, text, -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(ink.dc, oldf);
        DeleteObject(font);
    }
    BITMAPINFO info;
    memset(&info, 0, sizeof info);
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = cx;
    info.bmiHeader.biHeight = -cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HDC screen = GetDC(NULL);
    HBITMAP color = screen ? CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    if (screen) ReleaseDC(NULL, screen);
    HICON icon = NULL;
    if (color && bits) {
        const uint32_t *dp = disc.bits, *ip = ink.bits;
        uint8_t        *op = bits;
        overlay_red = overlay_white = 0;
        for (int y = 0; y < cy; y++) {
            for (int x = 0; x < cx; x++) {
                double d = 0.0, t = 0.0;
                for (int sy = 0; sy < 2; sy++) {
                    for (int sx = 0; sx < 2; sx++) {
                        const size_t at = (size_t)(y * 2 + sy) * w + (x * 2 + sx);
                        d += (dp[at] & 0xff) / 255.0;
                        t += (ip[at] & 0xff) / 255.0;
                    }
                }
                d /= 4.0;
                t /= 4.0;
                const double cover = d > 1e-6 ? fmin(1.0, t / d) : 0.0;
                const double red = 237.0 * (1.0 - cover) + 255.0 * cover;
                const double green = 66.0 * (1.0 - cover) + 255.0 * cover;
                const double blue = 69.0 * (1.0 - cover) + 255.0 * cover;
                uint8_t *o = op + ((size_t)y * cx + x) * 4;
                o[0] = (uint8_t)(blue + 0.5);
                o[1] = (uint8_t)(green + 0.5);
                o[2] = (uint8_t)(red + 0.5);
                o[3] = (uint8_t)(d * 255.0 + 0.5);
                if (d > 0.5 && cover < 0.5) overlay_red++;
                if (d > 0.5 && cover > 0.5) overlay_white++;
            }
        }
        HBITMAP mask = CreateBitmap(cx, cy, 1, 1, NULL);
        ICONINFO ii;
        memset(&ii, 0, sizeof ii);
        ii.fIcon = TRUE;
        ii.hbmMask = mask;
        ii.hbmColor = color;
        if (mask) icon = CreateIconIndirect(&ii);
        if (mask) DeleteObject(mask);
    }
    if (color) DeleteObject(color);
    canvas_free(&disc);
    canvas_free(&ink);
    return icon;
}

static void apply_overlay(void) {
    const bool want = overlay_have != 0;
    void *list = want ? get_taskbar() : taskbar_list;
    const wchar_t *desc = NULL;
    wchar_t descbuf[64] = L"";
    if (overlay_have == 1) {
        desc = L"Unread";
        wcscpy(descbuf, L"Unread");
    } else if (overlay_have == 2) {
        swprintf(descbuf, 64, L"%ls %ls", overlay_label, wcscmp(overlay_label, L"1") == 0 ? L"mention" : L"mentions");
        desc = descbuf;
    }
    HICON now = NULL;
    int   cx = 0, cy = 0;
    overlay_red = overlay_white = 0;
    if (want && list) {
        if (!ui_window) ui_ensure_attached();
        UINT dpi = ui_window ? GetDpiForWindow(ui_window) : 96;
        if (dpi < 48) dpi = 96;
        cx = GetSystemMetricsForDpi(SM_CXSMICON, dpi);
        cy = GetSystemMetricsForDpi(SM_CYSMICON, dpi);
        if (cx < 1) cx = 16;
        if (cy < 1) cy = 16;
        now = badge_icon(cx, cy, overlay_have == 2 ? overlay_label : NULL);
    }
    HRESULT hr = E_FAIL;
    if (list) hr = TB_CALL(list, 18, HRESULT, HWND, HICON, LPCWSTR)(list, ui_window, now, desc);
    else if (want) ui_log("overlay no taskbar");
    if (overlay_icon) DestroyIcon(overlay_icon);
    overlay_icon = now;
    char line[192];
    if (!want) snprintf(line, sizeof line, "overlay none");
    else snprintf(line, sizeof line, "overlay %ls %dx%d red=%d white=%d hr=%08lx", desc ? desc : L"", cx, cy, overlay_red, overlay_white, (unsigned long)hr);
    ui_log(line);
}

/// The icon on the taskbar button: 0 nothing, 1 the small red dot, 2 the number in `text` ("9+" above nine).
uint64_t desk_task_overlay(uint64_t kind, const uint8_t *text, uint64_t len) {
    if (kind == 0) overlay_have = 0;
    else if (kind == 1) overlay_have = 1;
    else if (kind == 2) {
        wchar_t *w = wide(text ? text : (const uint8_t *)"", text ? len : 0);
        if (!w) return 0;
        wcsncpy(overlay_label, w, 15);
        overlay_label[15] = 0;
        free(w);
        overlay_have = 2;
    } else return 0;
    apply_overlay();
    return 1;
}

static void flash_send(bool on) {
    if (!ui_window) return;
    FLASHWINFO fw;
    memset(&fw, 0, sizeof fw);
    fw.cbSize = sizeof fw;
    fw.hwnd = ui_window;
    fw.dwFlags = on ? (FLASHW_ALL | FLASHW_TIMERNOFG) : FLASHW_STOP;
    fw.uCount = 0;
    fw.dwTimeout = 0;
    (void)FlashWindowEx(&fw);
}

/// Flashes the taskbar button, or stops, until the window is in front.
uint64_t desk_task_flash(uint64_t on) {
    if (!ui_ensure_attached()) return 0;
    flash_wanted = on != 0;
    flash_send(flash_wanted);
    ui_log(flash_wanted ? "flash on" : "flash off");
    return 1;
}

/// Explorer or the taskbar button began anew: the old taskbar object and icon went with it.
static void taskbar_again(void) {
    release_taskbar();
    if (overlay_have) apply_overlay();
    if (flash_wanted && ui_window) flash_send(true);
}

/// The small red dot on the icon beside the clock, for what is unread.
uint64_t desk_tray_dot(uint64_t on) {
    const bool want = on != 0;
    if (tray.dot == want) return 1;
    tray.dot = want;
    if (tray.hwnd) tray_refresh_icon();
    ui_log(want ? "traydot 1" : "traydot 0");
    return 1;
}

/// The same small red dot, put on a copy of the icon: bottom right, smoothed at twice its size.
static HICON dotted_icon(HICON base, int cx, int cy) {
    ICONINFO info;
    memset(&info, 0, sizeof info);
    if (!base || cx < 4 || cy < 4 || cx > 256 || cy > 256 || !GetIconInfo(base, &info) || !info.hbmColor) {
        if (info.hbmMask) DeleteObject(info.hbmMask);
        if (info.hbmColor) DeleteObject(info.hbmColor);
        return NULL;
    }
    BITMAPINFO in;
    memset(&in, 0, sizeof in);
    in.bmiHeader.biSize = sizeof in.bmiHeader;
    in.bmiHeader.biWidth = cx;
    in.bmiHeader.biHeight = -cy;
    in.bmiHeader.biPlanes = 1;
    in.bmiHeader.biBitCount = 32;
    in.bmiHeader.biCompression = BI_RGB;
    uint8_t *px = calloc((size_t)cx * cy * 4, 1);
    HDC      screen = GetDC(NULL);
    const int lines = px && screen ? GetDIBits(screen, info.hbmColor, 0, (UINT)cy, px, &in, DIB_RGB_COLORS) : 0;
    if (screen) ReleaseDC(NULL, screen);
    DeleteObject(info.hbmMask);
    DeleteObject(info.hbmColor);
    if (!px || lines != cy) { free(px); return NULL; }
    const double radius = (cx < cy ? cx : cy) * 0.30;
    const double ox = cx - radius - 0.5, oy = cy - radius - 0.5;
    for (int y = 0; y < cy; y++) {
        for (int x = 0; x < cx; x++) {
            const double dx = x + 0.5 - ox, dy = y + 0.5 - oy;
            double       sa = radius + 0.5 - sqrt(dx * dx + dy * dy);
            if (sa <= 0.0) continue;
            if (sa > 1.0) sa = 1.0;
            uint8_t *p = px + ((size_t)y * cx + x) * 4;
            const double da = p[3] / 255.0;
            const double oa = sa + da * (1.0 - sa);
            if (oa <= 0.0) continue;
            const double sr = 237.0, sg = 66.0, sb = 69.0;
            const double dr = p[2], dg = p[1], db = p[0];
            p[0] = (uint8_t)((sb * sa + db * da * (1.0 - sa)) / oa + 0.5);
            p[1] = (uint8_t)((sg * sa + dg * da * (1.0 - sa)) / oa + 0.5);
            p[2] = (uint8_t)((sr * sa + dr * da * (1.0 - sa)) / oa + 0.5);
            p[3] = (uint8_t)(oa * 255.0 + 0.5);
        }
    }
    BITMAPINFO out;
    memset(&out, 0, sizeof out);
    out.bmiHeader.biSize = sizeof out.bmiHeader;
    out.bmiHeader.biWidth = cx;
    out.bmiHeader.biHeight = -cy;
    out.bmiHeader.biPlanes = 1;
    out.bmiHeader.biBitCount = 32;
    out.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    screen = GetDC(NULL);
    HBITMAP color = screen ? CreateDIBSection(screen, &out, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    if (screen) ReleaseDC(NULL, screen);
    HICON icon = NULL;
    if (color && bits) {
        memcpy(bits, px, (size_t)cx * cy * 4);
        HBITMAP mask = CreateBitmap(cx, cy, 1, 1, NULL);
        ICONINFO ii;
        memset(&ii, 0, sizeof ii);
        ii.fIcon = TRUE;
        ii.hbmMask = mask;
        ii.hbmColor = color;
        if (mask) icon = CreateIconIndirect(&ii);
        if (mask) DeleteObject(mask);
    }
    if (color) DeleteObject(color);
    free(px);
    ui_log(icon ? "traydot icon ok" : "traydot icon failed");
    return icon;
}

// ---- starting with Windows ----

static const wchar_t RUN_KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

/// The value's name; a test gives its own, so that the real one is never touched.
static void run_value_name(wchar_t *out, size_t cap) {
    wchar_t tag[128];
    const DWORD n = GetEnvironmentVariableW(L"KREW_TEST_RUN", tag, 128);
    if (n > 0 && n < 128) {
        wcsncpy(out, tag, cap - 1);
        out[cap - 1] = 0;
    } else {
        wcsncpy(out, L"krew", cap - 1);
        out[cap - 1] = 0;
    }
}

uint64_t desk_start_get(void) {
    wchar_t name[256];
    run_value_name(name, 256);
    HKEY key = NULL;
    uint64_t on = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_READ, &key) == ERROR_SUCCESS) {
        on = RegQueryValueExW(key, name, NULL, NULL, NULL, NULL) == ERROR_SUCCESS ? 1 : 0;
        RegCloseKey(key);
    }
    char line[64];
    snprintf(line, sizeof line, "startup %llu", (unsigned long long)on);
    ui_log(line);
    return on;
}

uint64_t desk_start_set(uint64_t on) {
    wchar_t name[256];
    run_value_name(name, 256);
    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, NULL, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, NULL, &key, NULL) != ERROR_SUCCESS) return desk_start_get();
    if (on) {
        wchar_t exe[2048];
        const DWORD n = GetModuleFileNameW(NULL, exe, 2048);
        if (n > 0 && n < 2048) {
            wchar_t data[2200];
            swprintf(data, 2200, L"\"%ls\" --hidden", exe);
            data[2199] = 0;
            RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)data, (DWORD)((wcslen(data) + 1) * sizeof(wchar_t)));
        }
    } else {
        RegDeleteValueW(key, name);
    }
    RegCloseKey(key);
    return desk_start_get();
}

// ---- idle ----

/// Milliseconds since the last mouse or keyboard input anywhere on this computer.
uint64_t desk_idle_ms(void) {
    LASTINPUTINFO li;
    memset(&li, 0, sizeof li);
    li.cbSize = sizeof li;
    if (!GetLastInputInfo(&li)) return 0;
    return (uint64_t)(DWORD)(GetTickCount() - li.dwTime);
}

/// Lets the system part of the program find its window and listen to the desktop's word about it.
uint64_t desk_window_attach(void) { return ui_ensure_attached() ? 1 : 0; }

// ---- the small window for what came ----

/// What stands over the screen now: 0 nothing, 1 a game or a film over all of it, 2 someone presents, has the screen for a program
/// alone or is new here and is to have quiet, 3 nobody is there. Windows' own "do not disturb" is not among what it tells programs.
uint64_t desk_screen_busy(void) {
    QUERY_USER_NOTIFICATION_STATE s = QUNS_ACCEPTS_NOTIFICATIONS;
    if (FAILED(SHQueryUserNotificationState(&s))) return 0;
    switch (s) {
        case QUNS_NOT_PRESENT: return 3;
        case QUNS_BUSY: return 1;
        case QUNS_RUNNING_D3D_FULL_SCREEN:
        case QUNS_PRESENTATION_MODE:
        case QUNS_QUIET_TIME: return 2;
        default: return 0;
    }
}

uint64_t desk_clock_room(uint8_t *out, uint64_t cap) {
    if (cap < 20) return 0;
    HWND        bar = FindWindowW(L"Shell_TrayWnd", NULL);
    const POINT zero = { 0, 0 };
    HMONITOR    on = bar ? MonitorFromWindow(bar, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint(zero, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = { .cbSize = sizeof mi };
    if (!on || !GetMonitorInfoW(on, &mi)) return 0;
    UINT dpi = bar ? GetDpiForWindow(bar) : GetDpiForSystem();
    if (dpi < 48) dpi = 96;
    const int32_t all[5] = { mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom, (int32_t)dpi };
    memcpy(out, all, sizeof all);
    return 1;
}

typedef struct { const wchar_t *title; HWND found; } SlipSearch;

static BOOL CALLBACK slip_seen(HWND w, LPARAM arg) {
    SlipSearch *s = (SlipSearch *)arg;
    wchar_t     name[128];
    if (GetWindowTextW(w, name, 128) > 0 && wcscmp(name, s->title) == 0) { s->found = w; return FALSE; }
    return TRUE;
}

/// This thread's window of that name. The last one found is asked first.
static HWND slip_window(const uint8_t *title, uint64_t len) {
    static HWND last = NULL;
    wchar_t    *t = wide(title, len);
    if (!t) return NULL;
    SlipSearch s = { .title = t };
    if (last && IsWindow(last) && GetWindowThreadProcessId(last, NULL) == GetCurrentThreadId()) (void)slip_seen(last, (LPARAM)&s);
    if (!s.found) EnumThreadWindows(GetCurrentThreadId(), slip_seen, (LPARAM)&s);
    free(t);
    last = s.found;
    return s.found;
}

uint64_t desk_slip_place(const uint8_t *title, uint64_t len, int64_t x, int64_t y, uint64_t w, uint64_t h) {
    HWND win = slip_window(title, len);
    if (!win) return 0;
    // Twice: on a screen of another DPI the first step changes its size.
    for (int i = 0; i < 2; i++) SetWindowPos(win, HWND_TOPMOST, (int)x, (int)y, (int)w, (int)h, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    return 1;
}

uint64_t desk_slip_cut(const uint8_t *title, uint64_t len, int64_t x, int64_t y, uint64_t w, uint64_t h) {
    HWND win = slip_window(title, len);
    if (!win) return 0;
    HRGN part = CreateRectRgn((int)x, (int)y, (int)(x + (int64_t)w), (int)(y + (int64_t)h));
    if (!part) return 0;
    // The window owns the region from then on.
    if (!SetWindowRgn(win, part, FALSE)) { DeleteObject(part); return 0; }
    return 1;
}

uint64_t desk_slip_keys(const uint8_t *title, uint64_t len, uint64_t on) {
    static HWND before = NULL;
    HWND        win = slip_window(title, len);
    HWND        front = GetForegroundWindow();
    if (on) {
        if (!win) return 0;
        if (front != win) before = front;
        return SetForegroundWindow(win) ? 1 : 0;
    }
    HWND to = before;
    before = NULL;
    // Whoever has gone on to another window by themselves stays there.
    if (!win || front != win || !to || !IsWindow(to)) return 0;
    return SetForegroundWindow(to) ? 1 : 0;
}

// ---- reading aloud ----
// SAPI's own voice (ISpVoice) on a thread of its own. COM is set up and let go on that thread alone. What
// is said stops at once when `desk_speech_stop` is called from another thread, and nothing stays queued.

static SRWLOCK speak_lock = SRWLOCK_INIT;
static HANDLE  speak_wake, speak_done, speak_thread;
static wchar_t *speak_text, *speak_device;
static uint64_t speak_loud;
static volatile LONG speak_stop;
static int speak_started;

static bool com_enter(bool *leave) {
    const HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    *leave = SUCCEEDED(hr);
    return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
}

static void wlower(wchar_t *s) {
    for (; *s; s++) if (*s >= L'A' && *s <= L'Z') *s += 32;
}

/// Spanish or English by a few common words; 0 when the words are neither or both alike.
static int speech_lang(const wchar_t *say) {
    static const wchar_t *en[] = {
        L"the", L"a", L"an", L"is", L"are", L"was", L"were", L"be", L"to", L"of", L"and", L"in", L"that", L"it", L"for", L"on",
        L"with", L"as", L"at", L"by", L"this", L"not", L"but", L"from", L"have", L"has", L"had", L"you", L"i", L"hello", L"thanks",
        L"please", L"what", L"how", L"where", L"when", L"who", L"why", L"today", L"tomorrow", L"good", L"yes", L"no", L"do", L"does",
        L"did", L"can", L"will", L"would", L"should", L"my", L"your", L"me", L"we", L"they", L"he", L"she", L"there", L"here", L"said",
        L"night", L"morning", L"this", L"these", L"those", L"about", L"just", L"very", L"all", L"some", L"any", L"more", L"most",
    };
    static const wchar_t *es[] = {
        L"el", L"la", L"los", L"las", L"de", L"que", L"y", L"en", L"un", L"una", L"es", L"por", L"para", L"con", L"no", L"se", L"del",
        L"al", L"lo", L"como", L"pero", L"si", L"hola", L"gracias", L"buenos", L"buenas", L"dias", L"tardes", L"noches", L"quiero",
        L"tiene", L"estoy", L"esta", L"todo", L"nada", L"aqui", L"donde", L"cuando", L"porque", L"tambien", L"ahora", L"luego", L"hoy",
        L"muy", L"bien", L"son", L"fue", L"era", L"hay", L"sin", L"sobre", L"entre", L"o", L"mi", L"tu", L"su", L"nuestro", L"yo",
        L"ella", L"ellos", L"nosotros", L"decir", L"dijo", L"hablar", L"favor", L"adios", L"casa", L"agua", L"comida", L"tiempo",
    };
    int english = 0, spanish = 0;
    wchar_t word[40];
    size_t n = 0;
    const wchar_t *p = say;
    for (;;) {
        const wchar_t c = *p;
        const bool letter = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= 0xC0 && c != 0x2014 && c != 0x2018 && c != 0x2019 && c != 0x201C && c != 0x201D);
        if (letter) {
            if (n + 1 < sizeof word / sizeof *word) word[n++] = (c >= L'A' && c <= L'Z') ? c + 32 : c;
        } else if (n > 0) {
            word[n] = 0;
            for (size_t k = 0; k < sizeof en / sizeof *en; k++) if (wcscmp(word, en[k]) == 0) { english++; break; }
            for (size_t k = 0; k < sizeof es / sizeof *es; k++) if (wcscmp(word, es[k]) == 0) { spanish++; break; }
            n = 0;
        }
        if (!c) break;
        p++;
    }
    if (spanish > english) return 2;
    if (english > spanish) return 1;
    return 0;
}

/// Selects a voice in the language of what is said when one is installed, else the system's own.
static void speech_voice_for(ISpVoice *voice, const wchar_t *say, ISpObjectToken *fallback) {
    const int lang = speech_lang(say);
    if (lang == 0) {
        if (fallback) ISpVoice_SetVoice(voice, fallback);
        return;
    }
    const unsigned want = lang == 2 ? 0x0A : 0x09;
    bool found = false;
    ISpObjectTokenCategory *cat = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_SpObjectTokenCategory, NULL, CLSCTX_INPROC_SERVER, &IID_ISpObjectTokenCategory, (void **)&cat)) && cat) {
        if (SUCCEEDED(ISpObjectTokenCategory_SetId(cat, SPCAT_VOICES, FALSE))) {
            IEnumSpObjectTokens *all = NULL;
            if (SUCCEEDED(ISpObjectTokenCategory_EnumTokens(cat, NULL, NULL, &all)) && all) {
                ISpObjectToken *tok = NULL;
                while (IEnumSpObjectTokens_Next(all, 1, &tok, NULL) == S_OK && tok) {
                    LPWSTR tag = NULL;
                    if (SUCCEEDED(ISpDataKey_GetStringValue((ISpDataKey *)tok, L"Language", &tag)) && tag) {
                        const wchar_t *p = tag;
                        while (*p) {
                            while (*p == L' ' || *p == L';') p++;
                            if (!*p) break;
                            wchar_t *end = NULL;
                            const unsigned long lcid = wcstoul(p, &end, 16);
                            if (end != p) {
                                if ((lcid & 0x3FFu) == want && SUCCEEDED(ISpVoice_SetVoice(voice, tok))) found = true;
                                p = end;
                            } else {
                                p++;
                            }
                            if (found) break;
                        }
                        CoTaskMemFree(tag);
                    }
                    ISpObjectToken_Release(tok);
                    tok = NULL;
                    if (found) break;
                }
                IEnumSpObjectTokens_Release(all);
            }
        }
        ISpObjectTokenCategory_Release(cat);
    }
    if (!found && fallback) ISpVoice_SetVoice(voice, fallback);
}

/// Sends the voice to the output chosen for calls when its token can be told apart by the device's name,
/// and to the default one otherwise.
static void speech_output_for(ISpVoice *voice, const wchar_t *device, ISpObjectToken *fallback) {
    bool set = false;
    if (device && *device) {
        wchar_t want[512];
        wcsncpy(want, device, 511);
        want[511] = 0;
        wlower(want);
        const wchar_t *brace = wcsrchr(want, L'{');
        ISpObjectTokenCategory *cat = NULL;
        if (SUCCEEDED(CoCreateInstance(&CLSID_SpObjectTokenCategory, NULL, CLSCTX_INPROC_SERVER, &IID_ISpObjectTokenCategory, (void **)&cat)) && cat) {
            if (SUCCEEDED(ISpObjectTokenCategory_SetId(cat, SPCAT_AUDIOOUT, FALSE))) {
                IEnumSpObjectTokens *all = NULL;
                if (SUCCEEDED(ISpObjectTokenCategory_EnumTokens(cat, NULL, NULL, &all)) && all) {
                    ISpObjectToken *tok = NULL;
                    while (IEnumSpObjectTokens_Next(all, 1, &tok, NULL) == S_OK && tok) {
                        LPWSTR id = NULL;
                        if (SUCCEEDED(ISpObjectToken_GetId(tok, &id)) && id) {
                            wchar_t have[1024];
                            wcsncpy(have, id, 1023);
                            have[1023] = 0;
                            wlower(have);
                            if (wcsstr(have, want) || (brace && *brace && wcsstr(have, brace)))
                                if (SUCCEEDED(ISpVoice_SetOutput(voice, (IUnknown *)tok, FALSE))) set = true;
                            CoTaskMemFree(id);
                        }
                        ISpObjectToken_Release(tok);
                        tok = NULL;
                        if (set) break;
                    }
                    IEnumSpObjectTokens_Release(all);
                }
            }
            ISpObjectTokenCategory_Release(cat);
        }
    }
    if (!set && fallback) ISpVoice_SetOutput(voice, (IUnknown *)fallback, FALSE);
}

static DWORD WINAPI speak_proc(void *arg) {
    (void)arg;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ISpVoice *voice = NULL;
    ISpObjectToken *default_voice = NULL, *default_output = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_SpVoice, NULL, CLSCTX_ALL, &IID_ISpVoice, (void **)&voice)) && voice) {
        ISpVoice_GetVoice(voice, &default_voice);
        ISpVoice_GetOutputObjectToken(voice, &default_output);
    }
    for (;;) {
        WaitForSingleObject(speak_wake, INFINITE);
        AcquireSRWLockExclusive(&speak_lock);
        wchar_t *text = speak_text, *device = speak_device;
        const uint64_t loud = speak_loud;
        speak_text = NULL;
        speak_device = NULL;
        ReleaseSRWLockExclusive(&speak_lock);
        if (voice && text) {
            speech_voice_for(voice, text, default_voice);
            ISpVoice_SetVolume(voice, (USHORT)(loud > 100 ? 100 : loud));
            speech_output_for(voice, device, default_output);
            if (SUCCEEDED(ISpVoice_Speak(voice, text, SPF_IS_NOT_XML | SPF_ASYNC | SPF_PURGEBEFORESPEAK, NULL))) {
                for (;;) {
                    if (InterlockedCompareExchange(&speak_stop, 0, 0)) {
                        ISpVoice_Speak(voice, NULL, SPF_PURGEBEFORESPEAK | SPF_ASYNC, NULL);
                        break;
                    }
                    if (ISpVoice_WaitUntilDone(voice, 15) != S_FALSE) break;
                }
            }
            // Purged at the end, so nothing of what was said stays queued.
            ISpVoice_Speak(voice, NULL, SPF_PURGEBEFORESPEAK | SPF_ASYNC, NULL);
        }
        free(text);
        free(device);
        SetEvent(speak_done);
    }
    return 0;
}

static bool speak_ensure(void) {
    bool good = false;
    AcquireSRWLockExclusive(&speak_lock);
    if (!speak_started) {
        speak_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        speak_done = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (speak_wake && speak_done) {
            speak_thread = CreateThread(NULL, 0, speak_proc, NULL, 0, NULL);
            speak_started = speak_thread != NULL;
        }
        good = speak_started != 0;
    } else {
        good = true;
    }
    ReleaseSRWLockExclusive(&speak_lock);
    return good;
}

uint64_t speech_ready_here(void) {
    bool leave = false;
    if (!com_enter(&leave)) return 0;
    bool has = false;
    ISpVoice *voice = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_SpVoice, NULL, CLSCTX_ALL, &IID_ISpVoice, (void **)&voice)) && voice) {
        ISpObjectToken *token = NULL;
        if (SUCCEEDED(ISpVoice_GetVoice(voice, &token)) && token) {
            has = true;
            ISpObjectToken_Release(token);
        }
        ISpVoice_Release(voice);
    }
    if (leave) CoUninitialize();
    return has ? 1 : 0;
}

uint64_t speech_say_here(const uint8_t *text, uint64_t len, uint64_t loud, const uint8_t *device, uint64_t devlen) {
    if (!speak_ensure()) return 0;
    wchar_t *words = wide(text, len);
    if (!words) return 0;
    wchar_t *where = device && devlen ? wide(device, devlen) : NULL;
    InterlockedExchange(&speak_stop, 0);
    AcquireSRWLockExclusive(&speak_lock);
    speak_text = words;
    speak_device = where;
    speak_loud = loud;
    ReleaseSRWLockExclusive(&speak_lock);
    SetEvent(speak_wake);
    WaitForSingleObject(speak_done, INFINITE);
    return 1;
}

uint64_t speech_stop_here(void) {
    InterlockedExchange(&speak_stop, 1);
    return 1;
}

/// Renders a phrase into a temporary wave file with SAPI, opens no sound device, and says whether the
/// file holds sound.
uint64_t desk_speech_probe(void) {
    bool leave = false;
    if (!com_enter(&leave)) return 0;
    bool good = false;
    ISpVoice *voice = NULL;
    ISpStream *stream = NULL;
    wchar_t path[MAX_PATH];
    path[0] = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_SpVoice, NULL, CLSCTX_ALL, &IID_ISpVoice, (void **)&voice)) && voice &&
        SUCCEEDED(CoCreateInstance(&CLSID_SpStream, NULL, CLSCTX_ALL, &IID_ISpStream, (void **)&stream)) && stream) {
        wchar_t dir[MAX_PATH];
        const DWORD n = GetTempPathW(MAX_PATH, dir);
        if (n > 0 && n < MAX_PATH) swprintf(path, MAX_PATH, L"%lskrew-speech-%lu.wav", dir, (unsigned long)GetCurrentProcessId());
        WAVEFORMATEX fmt;
        memset(&fmt, 0, sizeof fmt);
        fmt.wFormatTag = WAVE_FORMAT_PCM;
        fmt.nChannels = 1;
        fmt.nSamplesPerSec = 22050;
        fmt.wBitsPerSample = 16;
        fmt.nBlockAlign = (WORD)(fmt.nChannels * fmt.wBitsPerSample / 8);
        fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;
        if (path[0] &&
            SUCCEEDED(ISpStream_BindToFile(stream, path, SPFM_CREATE_ALWAYS, &SPDFID_WaveFormatEx, &fmt, 0)) &&
            SUCCEEDED(ISpVoice_SetOutput(voice, (IUnknown *)stream, TRUE)) &&
            SUCCEEDED(ISpVoice_Speak(voice, L"Testing one two three.", SPF_IS_NOT_XML, NULL))) {
            ISpStream_Close(stream);
            FILE *f = _wfopen(path, L"rb");
            if (f) {
                fseek(f, 0, SEEK_END);
                const long size = ftell(f);
                fseek(f, 0, SEEK_SET);
                long loud = 0;
                if (size >= 64) {
                    for (long at = 0; at < size && loud <= 40; at++) {
                        const int c = fgetc(f);
                        if (at >= 44 && c != 0 && c != 0x7f && c != 0x80) loud++;
                    }
                }
                fclose(f);
                good = loud > 40;
            }
        }
    }
    if (stream) ISpStream_Release(stream);
    if (voice) ISpVoice_Release(voice);
    if (path[0]) DeleteFileW(path);
    if (leave) CoUninitialize();
    return good ? 1 : 0;
}
