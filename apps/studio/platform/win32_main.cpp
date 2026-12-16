#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#define _UNICODE
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "panobeauty/studio/studio_app.h"

namespace {

using panobeauty::Image;
using panobeauty::Rgba;
using panobeauty::PanKey;
using panobeauty::studio::StudioApp;

constexpr int kFrameWidth = 1280;
constexpr int kFrameHeight = 720;
constexpr UINT_PTR kTimerId = 1;

struct AppState {
  std::unique_ptr<StudioApp> app;
  HDC mem_dc = nullptr;
  HBITMAP bitmap = nullptr;
  HGDIOBJ old_bitmap = nullptr;
  std::uint32_t* dib_pixels = nullptr;
  LARGE_INTEGER qpc_freq{};
  LARGE_INTEGER last_tick{};
  LARGE_INTEGER last_move{};
  bool has_last_move = false;
  int frames_since_title = 0;
};

void copy_frame_to_dib(const Image& image, std::uint32_t* dst) {
  const int w = kFrameWidth;
  const int h = kFrameHeight;
  for (int y = 0; y < h; ++y) {
    const Rgba* src = image.row(y);
    std::uint32_t* out = dst + static_cast<std::ptrdiff_t>(y) * w;
    for (int x = 0; x < w; ++x) {
      const Rgba& p = src[x];
      out[x] = static_cast<std::uint32_t>(p.b) |
               (static_cast<std::uint32_t>(p.g) << 8) |
               (static_cast<std::uint32_t>(p.r) << 16);
    }
  }
}

void map_client_point(HWND hwnd, LPARAM lparam, double* fx, double* fy) {
  RECT rc{};
  GetClientRect(hwnd, &rc);
  const double cw = static_cast<double>(rc.right > 0 ? rc.right : 1);
  const double ch = static_cast<double>(rc.bottom > 0 ? rc.bottom : 1);
  const double x = static_cast<double>(static_cast<short>(LOWORD(lparam)));
  const double y = static_cast<double>(static_cast<short>(HIWORD(lparam)));
  *fx = x * static_cast<double>(kFrameWidth) / cw;
  *fy = y * static_cast<double>(kFrameHeight) / ch;
}

double seconds_since(const LARGE_INTEGER& now, const LARGE_INTEGER& then, double freq) {
  return static_cast<double>(now.QuadPart - then.QuadPart) / freq;
}

void save_screenshot(HWND hwnd, AppState* st) {
  std::filesystem::path target = std::filesystem::current_path() / "panobeauty_screenshot.png";
  const bool ok = st->app->save_screenshot(target.string());
  SetWindowTextW(hwnd, ok ? L"panobeauty studio - screenshot saved: panobeauty_screenshot.png"
                          : L"panobeauty studio - screenshot failed");
  st->frames_since_title = 0;
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
  auto* st = reinterpret_cast<AppState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (message) {
    case WM_TIMER: {
      if (st == nullptr || st->app == nullptr) {
        return 0;
      }
      LARGE_INTEGER now{};
      QueryPerformanceCounter(&now);
      double dt = seconds_since(now, st->last_tick, static_cast<double>(st->qpc_freq.QuadPart));
      st->last_tick = now;
      if (dt > 0.25) {
        dt = 0.25;
      }
      st->app->update(dt);
      st->app->render();
      copy_frame_to_dib(st->app->frame(), st->dib_pixels);
      InvalidateRect(hwnd, nullptr, FALSE);
      if (++st->frames_since_title >= 10) {
        st->frames_since_title = 0;
        const std::string status = st->app->status();
        const std::wstring wide(status.begin(), status.end());
        SetWindowTextW(hwnd, wide.c_str());
      }
      return 0;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc{};
      GetClientRect(hwnd, &rc);
      if (st != nullptr && st->mem_dc != nullptr && rc.right > 0 && rc.bottom > 0) {
        SetStretchBltMode(hdc, HALFTONE);
        SetBrushOrgEx(hdc, 0, 0, nullptr);
        StretchBlt(hdc, 0, 0, rc.right, rc.bottom, st->mem_dc, 0, 0, kFrameWidth, kFrameHeight,
                   SRCCOPY);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_LBUTTONDOWN: {
      if (st != nullptr && st->app != nullptr) {
        double fx = 0.0;
        double fy = 0.0;
        map_client_point(hwnd, lparam, &fx, &fy);
        SetFocus(hwnd);
        SetCapture(hwnd);
        st->has_last_move = false;
        st->app->pointer_down(fx, fy);
      }
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (st != nullptr && st->app != nullptr && GetCapture() == hwnd) {
        double fx = 0.0;
        double fy = 0.0;
        map_client_point(hwnd, lparam, &fx, &fy);
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const double freq = static_cast<double>(st->qpc_freq.QuadPart);
        double dt = st->has_last_move ? seconds_since(now, st->last_move, freq) : 0.0;
        if (dt < 0.0) {
          dt = 0.0;
        }
        st->last_move = now;
        st->has_last_move = true;
        st->app->pointer_move(fx, fy, dt);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (st != nullptr && st->app != nullptr) {
        if (GetCapture() == hwnd) {
          ReleaseCapture();
        }
        st->has_last_move = false;
        st->app->pointer_up();
      }
      return 0;
    }
    case WM_MOUSEWHEEL: {
      if (st != nullptr && st->app != nullptr) {
        const int delta = GET_WHEEL_DELTA_WPARAM(wparam);
        st->app->wheel(static_cast<double>(delta) / static_cast<double>(WHEEL_DELTA));
      }
      return 0;
    }
    case WM_KEYDOWN: {
      if (st == nullptr || st->app == nullptr) {
        return 0;
      }
      const bool first_press = (lparam & 0x40000000LL) == 0;
      switch (wparam) {
        case VK_LEFT:
          st->app->set_pan_key(PanKey::Left, true);
          break;
        case VK_RIGHT:
          st->app->set_pan_key(PanKey::Right, true);
          break;
        case VK_UP:
          st->app->set_pan_key(PanKey::Up, true);
          break;
        case VK_DOWN:
          st->app->set_pan_key(PanKey::Down, true);
          break;
        case '1':
          if (first_press) {
            st->app->set_mode(panobeauty::studio::StudioMode::Panorama);
          }
          break;
        case '2':
          if (first_press) {
            st->app->set_mode(panobeauty::studio::StudioMode::Beauty);
          }
          break;
        case VK_SPACE:
          if (first_press) {
            st->app->toggle_compare();
          }
          break;
        case 'S':
          if (first_press) {
            save_screenshot(hwnd, st);
          }
          break;
        default:
          break;
      }
      return 0;
    }
    case WM_KEYUP: {
      if (st != nullptr && st->app != nullptr) {
        switch (wparam) {
          case VK_LEFT:
            st->app->set_pan_key(PanKey::Left, false);
            break;
          case VK_RIGHT:
            st->app->set_pan_key(PanKey::Right, false);
            break;
          case VK_UP:
            st->app->set_pan_key(PanKey::Up, false);
            break;
          case VK_DOWN:
            st->app->set_pan_key(PanKey::Down, false);
            break;
          default:
            break;
        }
      }
      return 0;
    }
    case WM_KILLFOCUS: {
      if (st != nullptr && st->app != nullptr) {
        st->app->clear_pan_keys();
        st->app->pointer_up();
        st->has_last_move = false;
      }
      return 0;
    }
    case WM_SIZE:
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_DESTROY: {
      KillTimer(hwnd, kTimerId);
      if (st != nullptr) {
        if (st->mem_dc != nullptr && st->old_bitmap != nullptr) {
          SelectObject(st->mem_dc, st->old_bitmap);
        }
        if (st->bitmap != nullptr) {
          DeleteObject(static_cast<HGDIOBJ>(st->bitmap));
        }
        if (st->mem_dc != nullptr) {
          DeleteDC(st->mem_dc);
        }
        delete st;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
      }
      PostQuitMessage(0);
      return 0;
    }
    default:
      return DefWindowProcW(hwnd, message, wparam, lparam);
  }
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE prev_instance, PWSTR command_line,
                      int show_command) {
  (void)prev_instance;
  (void)command_line;

  auto* state = new AppState();
  state->app = std::make_unique<StudioApp>(kFrameWidth, kFrameHeight);
  QueryPerformanceFrequency(&state->qpc_freq);
  QueryPerformanceCounter(&state->last_tick);

  HDC screen_dc = GetDC(nullptr);
  state->mem_dc = CreateCompatibleDC(screen_dc);
  ReleaseDC(nullptr, screen_dc);
  if (state->mem_dc == nullptr) {
    delete state;
    return 1;
  }

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = kFrameWidth;
  bmi.bmiHeader.biHeight = -kFrameHeight;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  state->bitmap = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (state->bitmap == nullptr || bits == nullptr) {
    if (state->bitmap != nullptr) {
      DeleteObject(static_cast<HGDIOBJ>(state->bitmap));
    }
    DeleteDC(state->mem_dc);
    delete state;
    return 1;
  }
  state->dib_pixels = static_cast<std::uint32_t*>(bits);
  state->old_bitmap = SelectObject(state->mem_dc, static_cast<HGDIOBJ>(state->bitmap));

  WNDCLASSW wc{};
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = window_proc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  wc.lpszClassName = L"PanobeautyStudioWindow";
  if (RegisterClassW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    if (state->old_bitmap != nullptr) {
      SelectObject(state->mem_dc, state->old_bitmap);
    }
    DeleteObject(static_cast<HGDIOBJ>(state->bitmap));
    DeleteDC(state->mem_dc);
    delete state;
    return 1;
  }

  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"panobeauty studio", WS_OVERLAPPEDWINDOW,
                              CW_USEDEFAULT, CW_USEDEFAULT, kFrameWidth + 16,
                              kFrameHeight + 40, nullptr, nullptr, instance, nullptr);
  if (hwnd == nullptr) {
    SelectObject(state->mem_dc, state->old_bitmap);
    DeleteObject(static_cast<HGDIOBJ>(state->bitmap));
    DeleteDC(state->mem_dc);
    delete state;
    return 1;
  }
  SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
  SetTimer(hwnd, kTimerId, 16, nullptr);
  ShowWindow(hwnd, show_command);
  UpdateWindow(hwnd);

  MSG msg{};
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return static_cast<int>(msg.wParam);
}