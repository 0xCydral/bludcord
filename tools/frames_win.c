// A made-up game for tools/cost.py: draws at a steady 240 pictures a second with some work for the graphics card, and says how evenly
// that went. Its window stands where it is told, takes no keyboard and is above the others, so that Windows shows it directly.
//   frames.exe SECONDS X Y W H [WORK]        -> {"pictures": n, "average": ms, "worst1": ms, "worst": ms}
// worst1 is the average of the slowest hundredth.
#define COBJMACROS
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <stdio.h>
#include <stdlib.h>

static double now_ms(void) {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart * 1e3 / (double)f.QuadPart;
}

static int down(const void *a, const void *b) {
    const double x = *(const double *)a, y = *(const double *)b;
    return x < y ? 1 : x > y ? -1 : 0;
}

int main(int argc, char **argv) {
    if (argc < 6) return 2;
    const double secs = atof(argv[1]);
    const int    x = atoi(argv[2]), y = atoi(argv[3]), w = atoi(argv[4]), h = atoi(argv[5]), work = argc > 6 ? atoi(argv[6]) : 60;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW c = { .lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"KrewTestGame" };
    RegisterClassW(&c);
    HWND win = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, c.lpszClassName, L"Krew test game", WS_POPUP, x, y, w, h, NULL, NULL, c.hInstance, NULL);
    if (!win) return 3;
    ShowWindow(win, SW_SHOWNOACTIVATE);
    DXGI_SWAP_CHAIN_DESC d = {
        .BufferDesc = { .Width = (UINT)w, .Height = (UINT)h, .Format = DXGI_FORMAT_R8G8B8A8_UNORM }, .SampleDesc = { .Count = 1 },
        .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 3, .OutputWindow = win, .Windowed = TRUE,
        .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD, .Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING,
    };
    ID3D11Device        *dev = NULL;
    ID3D11DeviceContext *ctx = NULL;
    IDXGISwapChain      *chain = NULL;
    if (FAILED(D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, &chain, &dev, NULL, &ctx))) return 4;
    // The work: a large picture is copied to and fro.
    D3D11_TEXTURE2D_DESC t = { .Width = 2560, .Height = 1440, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = { .Count = 1 },
        .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE };
    ID3D11Texture2D *one = NULL, *two = NULL;
    if (FAILED(ID3D11Device_CreateTexture2D(dev, &t, NULL, &one)) || FAILED(ID3D11Device_CreateTexture2D(dev, &t, NULL, &two))) return 5;
    const size_t most = (size_t)(secs * 260) + 16;
    double      *took = malloc(most * sizeof *took);
    if (!took) return 6;
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    size_t n = 0;
    // The first second does not count.
    const double begun = now_ms() + 1000, step = 1000.0 / 240.0;
    double       last = 0, due = now_ms();
    while (now_ms() < begun + secs * 1000) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        ID3D11Texture2D        *back = NULL;
        ID3D11RenderTargetView *view = NULL;
        if (FAILED(IDXGISwapChain_GetBuffer(chain, 0, &IID_ID3D11Texture2D, (void **)&back))) return 7;
        ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)back, NULL, &view);
        const float ink[4] = { (float)(n % 240) / 240.0f, 0.2f, 0.4f, 1.0f };
        ID3D11DeviceContext_ClearRenderTargetView(ctx, view, ink);
        for (int i = 0; i < work; i++) ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)(i & 1 ? one : two), (ID3D11Resource *)(i & 1 ? two : one));
        ID3D11RenderTargetView_Release(view);
        ID3D11Texture2D_Release(back);
        if (FAILED(IDXGISwapChain_Present(chain, 0, DXGI_PRESENT_ALLOW_TEARING))) return 8;
        const double at = now_ms();
        if (at >= begun && last && n < most) took[n++] = at - last;
        last = at;
        due += step;
        if (due < at) due = at;
        if (timer && due - at > 0.3) {
            LARGE_INTEGER in = { .QuadPart = -(LONGLONG)((due - at - 0.2) * 10000) };
            if (SetWaitableTimer(timer, &in, 0, NULL, NULL, FALSE)) WaitForSingleObject(timer, 50);
        }
        while (now_ms() < due) YieldProcessor();
    }
    if (n < 100) return 9;
    double all = 0, slow = 0;
    for (size_t i = 0; i < n; i++) all += took[i];
    qsort(took, n, sizeof *took, down);
    for (size_t i = 0; i < n / 100; i++) slow += took[i];
    printf("{\"pictures\": %zu, \"average\": %.3f, \"worst1\": %.3f, \"worst\": %.3f}\n", n, all / (double)n, slow / (double)(n / 100), took[0]);
    return 0;
}
