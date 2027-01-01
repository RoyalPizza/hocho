#include "app.hpp"
#include "build_process.hpp"
#include "dialogs.hpp"
#include "driver.hpp"
#include "files.hpp"
#include "gui.hpp"
#include "images.hpp"
#include "jobs.hpp"
#include "log.hpp"
#include "theme.hpp"
#include "version.hpp"
#include "widgets.hpp"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_3.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

// Not declared in imgui_impl_win32.h, to keep <windows.h> out of that header
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wparam,
                                                             LPARAM lparam);

constexpr const wchar_t* WINDOW_CLASS_NAME = L"HochoWindow";
constexpr int INITIAL_WIDTH = 1280;
constexpr int INITIAL_HEIGHT = 820;
constexpr int OFF_SCREEN = -20000;
constexpr float RESIZE_BAND = 5.0f; // at the top of the title row, at 100%
constexpr int ICON_ID = 1;          // in hocho.rc
constexpr UINT SWAP_CHAIN_FLAGS = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
constexpr DWORD MAX_FRAME_WAIT = 100; // ms
constexpr float BASE_DPI = 96.0f;
constexpr int FONT_ID = 2; // in hocho.rc
constexpr int LICENSE_IDS[] = { 3, 4, 5 };
constexpr int ACTIVE_FRAMES = 3;              // drawn after an event, so everything settles
constexpr DWORD BLINK_MILLISECONDS = 250;     // redraws while the cursor blinks
constexpr double BLINK_STOP_SECONDS = 11.0;   // without input; then it sleeps
constexpr DWORD OCCLUDED_MILLISECONDS = 1000; // how often a hidden window looks again
constexpr DWORD TOOLTIP_MILLISECONDS = 100;   // soon after the mouse stopped on something
constexpr double TOOLTIP_SECONDS = 1.5;
constexpr DWORD DEVICE_RETRY_MILLISECONDS = 500;
constexpr DWORD BORDER_NONE = 0xFFFFFFFE; // DWMWA_COLOR_NONE

struct Window
{
    HWND hwnd = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    IDXGISwapChain* swap_chain = nullptr;
    HANDLE frame_ready = nullptr; // set when the last frame has gone to the screen
    ID3D11RenderTargetView* target = nullptr;
    float dpi_scale = 1.0f;
    float pending_dpi_scale = 0.0f;
    int pending_width = 0; // 0: no change
    int pending_height = 0;
    bool is_occluded = false;
    bool is_device_lost = false;
    bool is_close_requested = false;
    bool was_activated = false;
    bool is_driven = false; // by a test: off the screen, and deaf to the mouse and keyboard
    TitleBar title_bar;     // as last drawn
    int pressed_button = -1;
    void* font_data = nullptr; // Segoe UI and Yu Gothic, mapped
    void* japanese_data = nullptr;
    void* bold_data = nullptr;
    void* italic_data = nullptr;
    void* bold_italic_data = nullptr;
};

struct Options
{
    std::string path;  // a file or project to open
    std::string data;  // instead of %APPDATA%\Hocho
    std::string drive; // --drive script.txt report.txt
    std::string report;
    std::string profile; // --profile report.txt: measure, and quit
    std::string theme;
};

static Window window;
static std::string test_clipboard; // instead of Windows' own, which the user may be using

static bool window_create(Theme theme);
static void window_destroy();
static bool create_device();
static void destroy_device();
static bool create_target();
static void destroy_target();
static void apply_theme(Theme theme);
static void load_fonts(AppState& state);
static void load_licenses(AppState& state);
static void* map_font(const wchar_t* name, size_t& size);
static void handle_window_changes();
static void wait_for_events(const AppState& state, int& active_frames, double last_event);
static bool pump_messages();
static void render();
static void present(bool is_waiting);
static void update_title(AppState& state, std::string& shown);
static std::string data_directory();
static void read_options(Options& options);
static double now_ms();
#ifdef HOCHO_TOOLS
static bool save_shot(const std::string& path);
static void write_profile(const std::string& path, double startup, std::vector<double>& frames,
                          std::vector<double>& queued);
#endif

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    double start_time = now_ms();
    Options options;
    read_options(options);
    ImGui_ImplWin32_EnableDpiAwareness();

    AppState state;
    state.data_directory = options.data.empty() ? data_directory() : options.data;
    CreateDirectoryW(files_to_wide(state.data_directory).c_str(), nullptr);
    log_init(state.data_directory);
    settings_load(state.settings, state.data_directory);
    theme_from_key(options.theme, state.settings.theme);

    bool is_driven = !options.drive.empty();
    bool is_profiled = !options.profile.empty();
    window.is_driven = is_driven || is_profiled;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) || !jobs_start() ||
        !window_create(state.settings.theme))
    {
        log_error("could not start");
        MessageBoxW(nullptr, L"Hocho could not start. The log is in %APPDATA%\\Hocho.", L"Hocho",
                    MB_ICONERROR);
        return 1;
    }
    load_fonts(state);
    load_licenses(state);
    images_set_device(window.device);
    dialogs_set_parent(window.is_driven ? nullptr : window.hwnd);
    app_init(state, options.path);
#ifdef HOCHO_TOOLS
    if (is_driven && !driver_start(options.drive, options.report))
    {
        log_error("can't read %s", options.drive.c_str());
        return 1;
    }
    std::vector<double> frame_times;
    std::vector<double> queue_times; // from taking the input to handing over the frame
    double startup = 0.0;
#endif

    std::string title;
    int active_frames = ACTIVE_FRAMES;
    double last_event = now_ms();
    while (!state.is_quit)
    {
        if (!is_driven && !is_profiled)
        {
            wait_for_events(state, active_frames, last_event);
        }
        if (!is_driven && window.frame_ready != nullptr)
        {
            WaitForSingleObjectEx(window.frame_ready, MAX_FRAME_WAIT, FALSE);
        }
        double input_time = now_ms();
        if (pump_messages())
        {
            active_frames = ACTIVE_FRAMES;
            last_event = now_ms();
        }
        if (window.is_close_requested)
        {
            window.is_close_requested = false;
            Request request;
            request.kind = RequestKind::QUIT;
            state.requests.push_back(request);
        }
        if (window.was_activated)
        {
            window.was_activated = false;
            app_on_activate(state);
        }

        double frame_start = now_ms();
        app_update(state);
        handle_window_changes();
        if (window.is_device_lost)
        {
            ImGui_ImplDX11_Shutdown();
            images_set_device(nullptr);
            destroy_device();
            if (!create_device() || !create_target())
            {
                destroy_device();
                Sleep(DEVICE_RETRY_MILLISECONDS);
            }
            ImGui_ImplDX11_Init(window.device, window.context);
            images_set_device(window.device);
            window.is_device_lost = window.device == nullptr;
            continue;
        }
        if (state.is_theme_changed)
        {
            state.is_theme_changed = false;
            apply_theme(state.settings.theme);
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
#ifdef HOCHO_TOOLS
        if (is_driven)
        {
            driver_update(state);
        }
        if (is_profiled && startup > 0.0)
        {
            // Type, so every frame does the work of a key press
            ImGui::GetIO().AddInputCharacter(frame_times.size() % 12 == 11 ? ' ' : 'e');
        }
#endif
        ImGui::NewFrame();
        state.title_bar.hovered_button = window.title_bar.hovered_button;
        state.title_bar.is_maximized = IsZoomed(window.hwnd) != 0;
        gui_draw(state);
        int hovered_button = window.title_bar.hovered_button;
        window.title_bar = state.title_bar;
        window.title_bar.hovered_button = hovered_button;
        render();
#ifdef HOCHO_TOOLS
        if (is_profiled)
        {
            constexpr size_t PROFILE_FRAMES = 400;
            bool is_ready = jobs_pending() == 0;
            if (startup == 0.0)
            {
                startup = now_ms() - start_time;
            }
            else
            {
                frame_times.push_back(now_ms() - frame_start);
            }
            if (frame_times.size() >= PROFILE_FRAMES && is_ready)
            {
                write_profile(options.profile, startup, frame_times, queue_times);
                break;
            }
        }
        if (is_driven)
        {
            std::string shot = driver_take_shot();
            if (!shot.empty() && !save_shot(shot))
            {
                log_error("can't save %s", shot.c_str());
            }
            if (driver_is_finished())
            {
                present(false);
                break;
            }
        }
#endif
        double drawn = now_ms();
        present(!is_driven);
        double shown = now_ms();
        if (is_profiled)
        {
            queue_times.push_back(shown - input_time);
        }
        app_handle_requests(state);
        update_title(state, title);
        active_frames = state.requests.empty() ? std::max(active_frames - 1, 0) : ACTIVE_FRAMES;
#ifdef HOCHO_TOOLS
        driver_add_frame(now_ms() - frame_start - (shown - drawn));
#endif
    }

    int exit_code = 0;
#ifdef HOCHO_TOOLS
    exit_code = is_driven && driver_failure_count() > 0 ? 1 : 0;
#endif
    ShowWindow(window.hwnd, SW_HIDE);
    build_process_shutdown();
    jobs_stop();
    if (!is_profiled)
    {
        app_shutdown(state);
    }
    window_destroy();
    CoUninitialize();
    log_shutdown();
    return exit_code;
}

// -------------------------------------------------------------------------
// Window
// -------------------------------------------------------------------------

// The client area covers the title bar; the borders at the sides and below stay, for resizing and
// the shadow. Maximized, the window's frame hangs off the screen: the top moves down by that.
static LRESULT calculate_client_area(HWND hwnd, WPARAM wparam, LPARAM lparam)
{
    if (!wparam)
    {
        return DefWindowProcW(hwnd, WM_NCCALCSIZE, wparam, lparam);
    }
    NCCALCSIZE_PARAMS* parameters = (NCCALCSIZE_PARAMS*)lparam;
    LONG top = parameters->rgrc[0].top;
    LRESULT result = DefWindowProcW(hwnd, WM_NCCALCSIZE, wparam, lparam);
    parameters->rgrc[0].top = top;
    if (IsZoomed(hwnd))
    {
        UINT dpi = GetDpiForWindow(hwnd);
        parameters->rgrc[0].top += GetSystemMetricsForDpi(SM_CYFRAME, dpi) +
                                   GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);

        // An auto-hidden taskbar needs one pixel of its edge, or it never slides out
        APPBARDATA bar = { sizeof(bar) };
        if (SHAppBarMessage(ABM_GETSTATE, &bar) & ABS_AUTOHIDE)
        {
            parameters->rgrc[0].bottom -= 1;
        }
    }
    return result;
}

// What the mouse is on: the empty parts of the title row drag the window, and its buttons are
// Windows' too, so that Windows 11 offers its layouts on maximize.
static LRESULT title_hit_test(HWND hwnd, LPARAM lparam)
{
    LRESULT hit = DefWindowProcW(hwnd, WM_NCHITTEST, 0, lparam);
    if (hit != HTCLIENT)
    {
        return hit;
    }
    const TitleBar& title = window.title_bar;
    POINT point = { (short)LOWORD(lparam), (short)HIWORD(lparam) };
    ScreenToClient(hwnd, &point);
    float x = (float)point.x;
    float y = (float)point.y;
    if (y >= title.height)
    {
        return HTCLIENT;
    }
    if (!IsZoomed(hwnd) && y < RESIZE_BAND * window.dpi_scale)
    {
        return HTTOP;
    }
    if (x >= title.buttons_start)
    {
        const LRESULT codes[] = { HTMINBUTTON, HTMAXBUTTON, HTCLOSE };
        int index = (int)((x - title.buttons_start) / std::max(title.button_width, 1.0f));
        return codes[std::clamp(index, 0, 2)];
    }
    bool is_control = x < title.menus_end || (x >= title.controls_start && x < title.controls_end);
    return is_control ? HTCLIENT : HTCAPTION;
}

static int window_button_from_hit(WPARAM hit)
{
    return hit == HTMINBUTTON ? 0 : hit == HTMAXBUTTON ? 1 : hit == HTCLOSE ? 2 : -1;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (!window.is_driven && ImGui::GetCurrentContext() != nullptr &&
        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam))
    {
        return 1;
    }

    switch (msg)
    {
        case WM_NCCALCSIZE:
            return calculate_client_area(hwnd, wparam, lparam);

        case WM_NCHITTEST:
            return title_hit_test(hwnd, lparam);

        // The window's buttons are ours to draw, and so to press
        case WM_NCMOUSEMOVE:
        {
            window.title_bar.hovered_button = window_button_from_hit(wparam);
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE | TME_NONCLIENT, hwnd, 0 };
            TrackMouseEvent(&track);
            break;
        }

        case WM_NCMOUSELEAVE:
        case WM_MOUSEMOVE:
            window.title_bar.hovered_button = -1;
            break;

        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            window.pressed_button = window_button_from_hit(wparam);
            if (window.pressed_button >= 0)
            {
                return 0;
            }
            break;

        case WM_NCLBUTTONUP:
        {
            int button = window_button_from_hit(wparam);
            bool is_click = button >= 0 && button == window.pressed_button;
            window.pressed_button = -1;
            if (is_click && button == 2)
            {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            else if (is_click)
            {
                bool is_minimize = button == 0;
                ShowWindow(hwnd, is_minimize      ? SW_MINIMIZE
                                 : IsZoomed(hwnd) ? SW_RESTORE
                                                  : SW_MAXIMIZE);
            }
            if (button >= 0)
            {
                return 0;
            }
            break;
        }

        case WM_SIZE:
            if (wparam != SIZE_MINIMIZED)
            {
                window.pending_width = LOWORD(lparam);
                window.pending_height = HIWORD(lparam);
            }
            return 0;

        case WM_DPICHANGED:
        {
            const RECT* suggested = (const RECT*)lparam;
            window.pending_dpi_scale = (float)HIWORD(wparam) / BASE_DPI;
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1; // every pixel is drawn anyway

        case WM_SYSCOMMAND:
            if ((wparam & 0xfff0) == SC_KEYMENU)
            {
                return 0; // Alt would stop everything to open a menu that isn't there
            }
            break;

        case WM_ACTIVATEAPP:
            window.was_activated = window.was_activated || wparam != 0;
            break;

        case WM_CLOSE:
            window.is_close_requested = true;
            return 0;

        case WM_QUERYENDSESSION:
            return TRUE;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static const char* get_test_clipboard(ImGuiContext*)
{
    return test_clipboard.c_str();
}

static void set_test_clipboard(ImGuiContext*, const char* text)
{
    test_clipboard = text;
}

// Make the window, its device and Dear ImGui.
static bool window_create(Theme theme)
{
    WNDCLASSEXW window_class = {};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = LoadIconW(window_class.hInstance, MAKEINTRESOURCEW(ICON_ID));
    window_class.lpszClassName = WINDOW_CLASS_NAME;
    if (!RegisterClassExW(&window_class))
    {
        log_error("RegisterClassExW: %lu", GetLastError());
        return false;
    }

    int x = window.is_driven ? OFF_SCREEN : CW_USEDEFAULT;
    window.hwnd = CreateWindowExW(
        window.is_driven ? WS_EX_TOOLWINDOW : 0, WINDOW_CLASS_NAME, L"Hocho", WS_OVERLAPPEDWINDOW,
        x, x, INITIAL_WIDTH, INITIAL_HEIGHT, nullptr, nullptr, window_class.hInstance, nullptr);
    if (window.hwnd == nullptr)
    {
        log_error("CreateWindowExW: %lu", GetLastError());
        return false;
    }
    window.dpi_scale = window.is_driven ? 1.0f : (float)GetDpiForWindow(window.hwnd) / BASE_DPI;
    SetWindowPos(window.hwnd, nullptr, 0, 0, (int)(INITIAL_WIDTH * window.dpi_scale),
                 (int)(INITIAL_HEIGHT * window.dpi_scale),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (!create_device() || !create_target())
    {
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    if (window.is_driven)
    {
        ImGui::GetPlatformIO().Platform_GetClipboardTextFn = get_test_clipboard;
        ImGui::GetPlatformIO().Platform_SetClipboardTextFn = set_test_clipboard;
    }
    int delay = 1; // the keyboard settings of Windows: 0 to 3, and 0 to 31
    DWORD speed = 31;
    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &delay, 0);
    SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &speed, 0);
    io.KeyRepeatDelay = 0.25f * (float)(delay + 1);
    io.KeyRepeatRate = 1.0f / (2.5f + (float)speed * 27.5f / 31.0f);
    apply_theme(theme);
    if (!ImGui_ImplWin32_Init(window.hwnd) || !ImGui_ImplDX11_Init(window.device, window.context))
    {
        log_error("Dear ImGui could not start");
        return false;
    }
    SetWindowPos(window.hwnd, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(window.hwnd, window.is_driven ? SW_SHOWNOACTIVATE : SW_SHOWDEFAULT);
    return true;
}

static void window_destroy()
{
    images_set_device(nullptr);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    destroy_device();
    void* fonts[] = { window.font_data, window.japanese_data, window.bold_data, window.italic_data,
                      window.bold_italic_data };
    for (void* font : fonts)
    {
        if (font != nullptr)
        {
            UnmapViewOfFile(font);
        }
    }
    DestroyWindow(window.hwnd);
    UnregisterClassW(WINDOW_CLASS_NAME, GetModuleHandleW(nullptr));
}

static bool create_device()
{
    DXGI_SWAP_CHAIN_DESC description = {};
    description.BufferCount = 2;
    description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.OutputWindow = window.hwnd;
    description.SampleDesc.Count = 1;
    description.Windowed = TRUE;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    description.Flags = SWAP_CHAIN_FLAGS;

    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    const D3D_DRIVER_TYPE drivers[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    HRESULT hr = E_FAIL;
    for (D3D_DRIVER_TYPE driver : drivers)
    {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, driver, nullptr, D3D11_CREATE_DEVICE_SINGLETHREADED, levels,
            ARRAYSIZE(levels), D3D11_SDK_VERSION, &description, &window.swap_chain, &window.device,
            nullptr, &window.context);
        if (SUCCEEDED(hr))
        {
            break;
        }
    }
    if (FAILED(hr))
    {
        log_error("D3D11CreateDeviceAndSwapChain: 0x%08lX", (unsigned long)hr);
        return false;
    }

    // At most one frame waits to be shown, and the next one starts only when it is: then the
    // keys it shows are the latest there are
    IDXGISwapChain2* swap_chain = nullptr;
    if (SUCCEEDED(window.swap_chain->QueryInterface(IID_PPV_ARGS(&swap_chain))))
    {
        swap_chain->SetMaximumFrameLatency(1);
        window.frame_ready = swap_chain->GetFrameLatencyWaitableObject();
        swap_chain->Release();
    }
    return true;
}

static void destroy_device()
{
    destroy_target();
    if (window.frame_ready != nullptr)
    {
        CloseHandle(window.frame_ready);
        window.frame_ready = nullptr;
    }
    if (window.swap_chain != nullptr)
    {
        window.swap_chain->Release();
        window.swap_chain = nullptr;
    }
    if (window.context != nullptr)
    {
        window.context->Release();
        window.context = nullptr;
    }
    if (window.device != nullptr)
    {
        window.device->Release();
        window.device = nullptr;
    }
}

static bool create_target()
{
    ID3D11Texture2D* buffer = nullptr;
    HRESULT hr = window.swap_chain->GetBuffer(0, IID_PPV_ARGS(&buffer));
    if (SUCCEEDED(hr))
    {
        hr = window.device->CreateRenderTargetView(buffer, nullptr, &window.target);
        buffer->Release();
    }
    if (FAILED(hr))
    {
        log_error("render target: 0x%08lX", (unsigned long)hr);
        window.target = nullptr;
    }
    return SUCCEEDED(hr);
}

static void destroy_target()
{
    if (window.target != nullptr)
    {
        window.target->Release();
        window.target = nullptr;
    }
}

// The interface's colours, and on Windows 11 the title bar's too.
static void apply_theme(Theme theme)
{
    theme_apply(theme, window.dpi_scale);
    const ThemeColors& colors = theme_colors();
    BOOL is_dark = colors.is_light ? FALSE : TRUE;
    COLORREF caption = colors.title_bar & 0x00FFFFFF; // both are 0xBBGGRR
    COLORREF text = colors.text & 0x00FFFFFF;
    COLORREF border = BORDER_NONE;
    DwmSetWindowAttribute(window.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &is_dark, sizeof(is_dark));
    DwmSetWindowAttribute(window.hwnd, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(window.hwnd, DWMWA_TEXT_COLOR, &text, sizeof(text));
    DwmSetWindowAttribute(window.hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));
}

// Segoe UI from Windows for the interface and JetBrains Mono from the exe for code, each with
// Yu Gothic behind it for Japanese and Chinese letters.
static void load_fonts(AppState& state)
{
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.PixelSnapH = true;
    ImFontConfig merged = config;
    merged.MergeMode = true;
    size_t segoe_size = 0;
    size_t japanese_size = 0;
    window.font_data = map_font(L"segoeui.ttf", segoe_size);
    window.japanese_data = map_font(L"YuGothR.ttc", japanese_size);

    ImFont* interface_font = window.font_data != nullptr
                                 ? atlas->AddFontFromMemoryTTF(window.font_data, (int)segoe_size,
                                                               INTERFACE_FONT_SIZE, &config)
                                 : atlas->AddFontDefault();
    if (window.japanese_data != nullptr)
    {
        atlas->AddFontFromMemoryTTF(window.japanese_data, (int)japanese_size, INTERFACE_FONT_SIZE,
                                    &merged);
    }
    ImGui::GetIO().FontDefault = interface_font;
    size_t style_sizes[3] = {};
    window.bold_data = map_font(L"segoeuib.ttf", style_sizes[0]);
    window.italic_data = map_font(L"segoeuii.ttf", style_sizes[1]);
    window.bold_italic_data = map_font(L"segoeuiz.ttf", style_sizes[2]);
    void* const style_data[] = { window.bold_data, window.italic_data, window.bold_italic_data };
    ImFont* style_fonts[3] = {};
    for (size_t i = 0; i < std::size(style_fonts); i++)
    {
        if (style_data[i] != nullptr)
        {
            style_fonts[i] = atlas->AddFontFromMemoryTTF(style_data[i], (int)style_sizes[i],
                                                         INTERFACE_FONT_SIZE, &config);
        }
        if (style_data[i] != nullptr && window.japanese_data != nullptr)
        {
            atlas->AddFontFromMemoryTTF(window.japanese_data, (int)japanese_size,
                                        INTERFACE_FONT_SIZE, &merged);
        }
    }
    widgets_set_bold_font(style_fonts[0]);
    markdown_view_set_fonts(style_fonts[0], style_fonts[1], style_fonts[2]);
    ImGui::GetStyle().FontSizeBase = INTERFACE_FONT_SIZE;

    const std::string& path = state.settings.font;
    if (!path.empty() && files_write_time(path) != 0)
    {
        ImFontConfig own = config;
        own.FontDataOwnedByAtlas = true;
        state.code_font = atlas->AddFontFromFileTTF(path.c_str(), INTERFACE_FONT_SIZE, &own);
    }
    if (state.code_font == nullptr)
    {
        HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(FONT_ID), RT_RCDATA);
        HGLOBAL loaded = resource != nullptr ? LoadResource(nullptr, resource) : nullptr;
        void* data = loaded != nullptr ? LockResource(loaded) : nullptr;
        state.code_font =
            data != nullptr
                ? atlas->AddFontFromMemoryTTF(data, (int)SizeofResource(nullptr, resource),
                                              INTERFACE_FONT_SIZE, &config)
                : atlas->AddFontDefault();
    }
    if (window.japanese_data != nullptr)
    {
        atlas->AddFontFromMemoryTTF(window.japanese_data, (int)japanese_size, INTERFACE_FONT_SIZE,
                                    &merged);
    }
}

static void load_licenses(AppState& state)
{
    for (int id : LICENSE_IDS)
    {
        HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
        HGLOBAL loaded = resource != nullptr ? LoadResource(nullptr, resource) : nullptr;
        const char* text = loaded != nullptr ? (const char*)LockResource(loaded) : nullptr;
        if (text != nullptr)
        {
            state.licenses.append(text, SizeofResource(nullptr, resource));
            state.licenses += "\n\n";
        }
    }
}

// Map a font of Windows into memory, shared with every other program. Returns nullptr if it
// isn't there.
static void* map_font(const wchar_t* name, size_t& size)
{
    wchar_t path[MAX_PATH] = {};
    UINT len = GetWindowsDirectoryW(path, MAX_PATH);
    if (len == 0 || wcscat_s(path, L"\\Fonts\\") != 0 || wcscat_s(path, name) != 0)
    {
        return nullptr;
    }
    HANDLE file =
        CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return nullptr;
    }
    void* data = nullptr;
    LARGE_INTEGER file_size = {};
    HANDLE mapping = GetFileSizeEx(file, &file_size) && file_size.QuadPart > 0
                         ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr)
                         : nullptr;
    if (mapping != nullptr)
    {
        data = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
        CloseHandle(mapping);
    }
    CloseHandle(file);
    size = (size_t)file_size.QuadPart;
    return data;
}

static void handle_window_changes()
{
    if (window.pending_dpi_scale != 0.0f)
    {
        ImGui::GetStyle().ScaleAllSizes(window.pending_dpi_scale / window.dpi_scale);
        ImGui::GetStyle().FontScaleDpi = window.pending_dpi_scale;
        window.dpi_scale = window.pending_dpi_scale;
        window.pending_dpi_scale = 0.0f;
    }
    if (window.pending_width > 0 && window.swap_chain != nullptr)
    {
        destroy_target();
        HRESULT hr = window.swap_chain->ResizeBuffers(0, (UINT)window.pending_width,
                                                      (UINT)window.pending_height,
                                                      DXGI_FORMAT_UNKNOWN, SWAP_CHAIN_FLAGS);
        window.pending_width = 0;
        window.is_device_lost = FAILED(hr) || !create_target();
    }
}

// Sleep until there is input, a result, or something on screen has to change.
static void wait_for_events(const AppState& state, int& active_frames, double last_event)
{
    double idle = (now_ms() - last_event) / 1000.0;
    const ImGuiIO& io = ImGui::GetIO();
    bool is_key_down = false;
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_MouseLeft; key++)
    {
        is_key_down = is_key_down || ImGui::IsKeyDown((ImGuiKey)key);
    }
    bool is_held = io.MouseDown[0] || (is_key_down && GetForegroundWindow() == window.hwnd);
    DWORD timeout = INFINITE;
    if (window.is_occluded)
    {
        timeout = OCCLUDED_MILLISECONDS;
    }
    else if (active_frames > 0 || is_held)
    {
        timeout = 0;
    }
    else if (idle < TOOLTIP_SECONDS)
    {
        timeout = TOOLTIP_MILLISECONDS;
    }
    else if (io.WantTextInput && idle < BLINK_STOP_SECONDS)
    {
        timeout = BLINK_MILLISECONDS;
    }
    if (state.wake_delay >= 0.0)
    {
        timeout = std::min(timeout, (DWORD)state.wake_delay + 1);
    }
    HANDLE wake = (HANDLE)jobs_wake_event();
    DWORD result =
        MsgWaitForMultipleObjectsEx(1, &wake, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    if (result != WAIT_TIMEOUT)
    {
        active_frames = ACTIVE_FRAMES;
    }
}

// Returns whether there were any messages.
static bool pump_messages()
{
    bool has_message = false;
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
    {
        has_message = true;
        TranslateMessage(&message);
        DispatchMessageW(&message);
        window.is_close_requested = window.is_close_requested || message.message == WM_QUIT;
    }
    return has_message;
}

static void render()
{
    ImGui::Render();
    if (window.target == nullptr)
    {
        return;
    }
    const float black[4] = {};
    window.context->OMSetRenderTargets(1, &window.target, nullptr);
    window.context->ClearRenderTargetView(window.target, black);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

static void present(bool is_waiting)
{
    HRESULT hr = window.swap_chain->Present(is_waiting ? 1 : 0, 0);
    window.is_occluded = hr == DXGI_STATUS_OCCLUDED;
    window.is_device_lost = hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET;
}

static void update_title(AppState& state, std::string& shown)
{
    std::string title;
    const Document* document = app_active_document(state);
    if (document != nullptr)
    {
        title = document->name + " - ";
    }
    if (!state.project.name.empty())
    {
        title += state.project.name + " - ";
    }
    title += "Hocho";
    if (title != shown)
    {
        SetWindowTextW(window.hwnd, files_to_wide(title).c_str());
        shown = title;
    }
}

static std::string data_directory()
{
    PWSTR path = nullptr;
    std::string directory;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &path)))
    {
        directory = files_to_utf8(path) + "\\Hocho";
    }
    CoTaskMemFree(path);
    return directory;
}

static void read_options(Options& options)
{
    int count = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; arguments != nullptr && i < count; i++)
    {
        std::string argument = files_to_utf8(arguments[i]);
        std::string next = i + 1 < count ? files_to_utf8(arguments[i + 1]) : "";
        if (argument == "--data")
        {
            options.data = files_absolute("", next);
            i++;
        }
        else if (argument == "--theme")
        {
            options.theme = next;
            i++;
        }
        else if (argument == "--profile")
        {
            options.profile = next;
            i++;
        }
        else if (argument == "--drive" && i + 2 < count)
        {
            options.drive = next;
            options.report = files_to_utf8(arguments[i + 2]);
            i += 2;
        }
        else
        {
            options.path = argument;
        }
    }
    LocalFree(arguments);
}

static double now_ms()
{
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart * 1000.0 / (double)frequency.QuadPart;
}

// -------------------------------------------------------------------------
// Tools for tests
// -------------------------------------------------------------------------

#ifdef HOCHO_TOOLS
// Save the frame just rendered as a 32-bit BMP.
static bool save_shot(const std::string& path)
{
    ID3D11Texture2D* buffer = nullptr;
    if (FAILED(window.swap_chain->GetBuffer(0, IID_PPV_ARGS(&buffer))))
    {
        return false;
    }
    D3D11_TEXTURE2D_DESC description;
    buffer->GetDesc(&description);
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    description.MiscFlags = 0;
    ID3D11Texture2D* copy = nullptr;
    HRESULT hr = window.device->CreateTexture2D(&description, nullptr, &copy);
    if (FAILED(hr))
    {
        buffer->Release();
        return false;
    }
    window.context->CopyResource(copy, buffer);
    buffer->Release();
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(window.context->Map(copy, 0, D3D11_MAP_READ, 0, &mapped)))
    {
        copy->Release();
        return false;
    }

    int width = (int)description.Width;
    int height = (int)description.Height;
    BITMAPINFOHEADER info = {};
    info.biSize = sizeof(info);
    info.biWidth = width;
    info.biHeight = -height;
    info.biPlanes = 1;
    info.biBitCount = 32;
    BITMAPFILEHEADER header = {};
    header.bfType = 0x4D42; // BM
    header.bfOffBits = sizeof(header) + sizeof(info);
    header.bfSize = header.bfOffBits + (DWORD)(width * height * 4);
    std::string file((const char*)&header, sizeof(header));
    file.append((const char*)&info, sizeof(info));
    for (int y = 0; y < height; y++)
    {
        const char* row = (const char*)mapped.pData + (size_t)y * mapped.RowPitch;
        for (int x = 0; x < width; x++)
        {
            const char pixel[4] = { row[x * 4 + 2], row[x * 4 + 1], row[x * 4], '\xFF' };
            file.append(pixel, sizeof(pixel));
        }
    }
    window.context->Unmap(copy, 0);
    copy->Release();
    return files_write(path, file);
}

static void write_profile(const std::string& path, double startup, std::vector<double>& frames,
                          std::vector<double>& queued)
{
    std::sort(queued.begin(), queued.end());
    std::sort(frames.begin(), frames.end());
    PROCESS_MEMORY_COUNTERS_EX memory = {};
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&memory, sizeof(memory));
    char text[400];
    snprintf(text, sizeof(text),
             "start to first frame  %.1f ms\n"
             "a key press and frame %.2f ms typical, %.2f ms at 95%%, %.2f ms at most\n"
             "input to frame queued %.2f ms typical, %.2f ms at 95%%\n"
             "private memory        %.1f MB\n",
             startup, frames[frames.size() / 2], frames[frames.size() * 95 / 100], frames.back(),
             queued[queued.size() / 2], queued[queued.size() * 95 / 100],
             (double)memory.PrivateUsage / 1e6);
    files_write(path, text);
}
#endif
