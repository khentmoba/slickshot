// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Flameshot Contributors

#include "windowpicker.h"

#include <QCursor>
#include <QGuiApplication>
#include <QScreen>

#if defined(Q_OS_WIN)
#include <dwmapi.h>
#include <windows.h>
#elif defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
#include <xcb/xcb.h>

#include <unistd.h>

#include <cstring>
#endif

namespace {

#if defined(Q_OS_WIN)

/**
 * The DWM reports the visible frame (without the invisible resize border and
 * drop shadow) through DWMWA_EXTENDED_FRAME_BOUNDS; fall back to the full
 * window rectangle when DWM is not running.
 */
RECT frameBounds(HWND hwnd)
{
    RECT rect{};
    if (FAILED(DwmGetWindowAttribute(
          hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect)))) {
        if (!GetWindowRect(hwnd, &rect)) {
            return RECT{};
        }
    }
    return rect;
}

bool isCloaked(HWND hwnd)
{
    DWORD cloaked = 0;
    if (FAILED(DwmGetWindowAttribute(
          hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
        return false;
    }
    return cloaked != 0;
}

bool isOwnWindow(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid == GetCurrentProcessId();
}

bool isDesktopWindow(HWND hwnd)
{
    wchar_t name[64] = {};
    if (GetClassNameW(hwnd, name, 64) == 0) {
        return false;
    }
    return wcscmp(name, L"Progman") == 0 || wcscmp(name, L"WorkerW") == 0;
}

struct PickState
{
    POINT point;
    HWND found;
};

BOOL CALLBACK pickWindowProc(HWND hwnd, LPARAM lparam)
{
    auto* state = reinterpret_cast<PickState*>(lparam);
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        return TRUE;
    }
    if (isOwnWindow(hwnd) || isDesktopWindow(hwnd) || isCloaked(hwnd)) {
        return TRUE;
    }
    const RECT rect = frameBounds(hwnd);
    if (rect.right <= rect.left || rect.bottom <= rect.top) {
        return TRUE;
    }
    if (!PtInRect(&rect, state->point)) {
        return TRUE;
    }
    // EnumWindows walks top-level windows in front-to-back order.
    state->found = hwnd;
    return FALSE;
}

#elif defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)

bool isOwnWindow(xcb_connection_t* connection,
                 xcb_window_t window,
                 xcb_atom_t pidAtom)
{
    if (pidAtom == XCB_ATOM_NONE) {
        return false;
    }
    xcb_get_property_reply_t* reply = xcb_get_property_reply(
      connection,
      xcb_get_property(connection, 0, window, pidAtom, XCB_ATOM_CARDINAL, 0, 1),
      nullptr);
    if (reply == nullptr) {
        return false;
    }
    bool own = false;
    if (reply->format == 32 && xcb_get_property_value_length(reply) >= 4) {
        const auto pid =
          *reinterpret_cast<const uint32_t*>(xcb_get_property_value(reply));
        own = pid == static_cast<uint32_t>(getpid());
    }
    free(reply);
    return own;
}

struct WindowRect
{
    bool valid = false;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

WindowRect topLevelWindowAt(int x, int y)
{
    WindowRect result;
    xcb_connection_t* connection = xcb_connect(nullptr, nullptr);
    if (xcb_connection_has_error(connection)) {
        xcb_disconnect(connection);
        return result;
    }
    const xcb_setup_t* setup = xcb_get_setup(connection);
    xcb_screen_iterator_t screens = xcb_setup_roots_iterator(setup);
    if (screens.rem == 0) {
        xcb_disconnect(connection);
        return result;
    }
    const xcb_window_t root = screens.data->root;

    static constexpr char PID_ATOM[] = "_NET_WM_PID";
    xcb_intern_atom_reply_t* atomReply = xcb_intern_atom_reply(
      connection,
      xcb_intern_atom(connection, 0, std::strlen(PID_ATOM), PID_ATOM),
      nullptr);
    const xcb_atom_t pidAtom = atomReply ? atomReply->atom : XCB_ATOM_NONE;
    free(atomReply);

    xcb_query_tree_reply_t* tree = xcb_query_tree_reply(
      connection, xcb_query_tree(connection, root), nullptr);
    if (tree != nullptr) {
        const xcb_window_t* children = xcb_query_tree_children(tree);
        const int count = xcb_query_tree_children_length(tree);
        for (int i = count - 1; i >= 0; --i) {
            const xcb_window_t candidate = children[i];
            xcb_get_window_attributes_reply_t* attrs =
              xcb_get_window_attributes_reply(
                connection,
                xcb_get_window_attributes(connection, candidate),
                nullptr);
            if (attrs == nullptr) {
                continue;
            }
            const bool viewable = attrs->map_state == XCB_MAP_STATE_VIEWABLE &&
                                  attrs->_class != XCB_WINDOW_CLASS_INPUT_ONLY;
            free(attrs);
            if (!viewable) {
                continue;
            }
            xcb_get_geometry_reply_t* geometry = xcb_get_geometry_reply(
              connection, xcb_get_geometry(connection, candidate), nullptr);
            if (geometry == nullptr) {
                continue;
            }
            const bool contains = x >= geometry->x && y >= geometry->y &&
                                  x < geometry->x + geometry->width &&
                                  y < geometry->y + geometry->height;
            const bool usable = geometry->width > 0 && geometry->height > 0;
            if (contains && usable &&
                !isOwnWindow(connection, candidate, pidAtom)) {
                result.valid = true;
                result.x = geometry->x;
                result.y = geometry->y;
                result.width = geometry->width;
                result.height = geometry->height;
                free(geometry);
                break;
            }
            free(geometry);
        }
        free(tree);
    }
    xcb_disconnect(connection);
    return result;
}

#endif

} // namespace

QRect WindowPicker::windowRectAt(const QPoint& globalPos)
{
#if defined(Q_OS_WIN)
    QScreen* screen = QGuiApplication::screenAt(globalPos);
    const qreal dpr = screen ? screen->devicePixelRatio() : 1.0;

    POINT physicalPoint{};
    if (QCursor::pos() == globalPos && GetCursorPos(&physicalPoint)) {
        // Use the exact OS physical cursor position to avoid mixed-DPI drift.
    } else if (screen != nullptr) {
        struct MonitorLookup
        {
            QString targetName;
            bool found = false;
            RECT rcMonitor{};
        } lookup{ screen->name() };
        EnumDisplayMonitors(
          nullptr,
          nullptr,
          [](HMONITOR hmon, HDC, LPRECT, LPARAM lParam) -> BOOL {
              auto* data = reinterpret_cast<MonitorLookup*>(lParam);
              MONITORINFOEXW info{};
              info.cbSize = sizeof(info);
              if (GetMonitorInfoW(hmon, &info) &&
                  QString::fromWCharArray(info.szDevice) == data->targetName) {
                  data->rcMonitor = info.rcMonitor;
                  data->found = true;
                  return FALSE;
              }
              return TRUE;
          },
          reinterpret_cast<LPARAM>(&lookup));
        if (lookup.found) {
            const QPoint localLogical =
              globalPos - screen->geometry().topLeft();
            physicalPoint.x =
              lookup.rcMonitor.left + qRound(localLogical.x() * dpr);
            physicalPoint.y =
              lookup.rcMonitor.top + qRound(localLogical.y() * dpr);
        } else {
            // No name match: resolve the monitor physically instead of
            // scaling absolute logical coordinates (which double-counts
            // the physical virtual-desktop offset on negative-origin
            // monitors).
            const HMONITOR nearest = MonitorFromPoint(
              { qRound(globalPos.x() * dpr), qRound(globalPos.y() * dpr) },
              MONITOR_DEFAULTTONEAREST);
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof(mi);
            if (nearest && GetMonitorInfoW(nearest, &mi)) {
                const QPoint localLogical =
                  globalPos - screen->geometry().topLeft();
                physicalPoint.x =
                  mi.rcMonitor.left + qRound(localLogical.x() * dpr);
                physicalPoint.y =
                  mi.rcMonitor.top + qRound(localLogical.y() * dpr);
            } else {
                physicalPoint.x = qRound(globalPos.x() * dpr);
                physicalPoint.y = qRound(globalPos.y() * dpr);
            }
        }
    } else {
        physicalPoint.x = qRound(globalPos.x() * dpr);
        physicalPoint.y = qRound(globalPos.y() * dpr);
    }

    PickState state{ physicalPoint, nullptr };
    EnumWindows(&pickWindowProc, reinterpret_cast<LPARAM>(&state));
    if (state.found == nullptr) {
        return {};
    }
    const RECT rect = frameBounds(state.found);
    if (rect.right <= rect.left || rect.bottom <= rect.top) {
        return {};
    }

    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    HMONITOR hmon = MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST);
    if (hmon != nullptr && GetMonitorInfoW(hmon, &mi)) {
        const QString deviceName = QString::fromWCharArray(mi.szDevice);
        QScreen* targetScreen = screen;
        for (QScreen* s : QGuiApplication::screens()) {
            if (s->name() == deviceName) {
                targetScreen = s;
                break;
            }
        }
        const qreal targetDpr =
          targetScreen ? targetScreen->devicePixelRatio() : dpr;
        const QPoint targetOrigin =
          targetScreen ? targetScreen->geometry().topLeft() : QPoint(0, 0);
        const QPoint logicalTopLeft =
          targetOrigin +
          QPoint(qRound((rect.left - mi.rcMonitor.left) / targetDpr),
                 qRound((rect.top - mi.rcMonitor.top) / targetDpr));
        return QRect(logicalTopLeft,
                     QSize(qRound((rect.right - rect.left) / targetDpr),
                           qRound((rect.bottom - rect.top) / targetDpr)));
    }

    // GetMonitorInfoW on the window's monitor failed: `rect` is in global
    // physical (virtual-desktop) coordinates. Convert to logical globals
    // relative to that monitor's physical origin — adding the screen's
    // logical origin on top would double-count it (e.g. −1920 + −1920).
    const HMONITOR fallbackMon =
      MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW fallbackInfo{};
    fallbackInfo.cbSize = sizeof(fallbackInfo);
    if (fallbackMon && GetMonitorInfoW(fallbackMon, &fallbackInfo)) {
        const RECT fallbackRc = fallbackInfo.rcMonitor;
        // Resolve the FALLBACK monitor's screen by device name and use ITS
        // origin/DPR, exactly like the primary path above: the cursor's
        // screen (screen/dpr) is the wrong monitor on mixed-DPI setups when
        // the clicked window lives elsewhere.
        const QString fallbackName =
          QString::fromWCharArray(fallbackInfo.szDevice);
        QScreen* fallbackScreen = nullptr;
        for (QScreen* s : QGuiApplication::screens()) {
            if (s->name() == fallbackName) {
                fallbackScreen = s;
                break;
            }
        }
        const qreal fallbackDpr =
          fallbackScreen ? fallbackScreen->devicePixelRatio() : dpr;
        const QPoint fallbackOrigin =
          fallbackScreen
            ? fallbackScreen->geometry().topLeft()
            : (screen ? screen->geometry().topLeft() : QPoint(0, 0));
        return QRect(
          fallbackOrigin +
            QPoint(qRound((rect.left - fallbackRc.left) / fallbackDpr),
                   qRound((rect.top - fallbackRc.top) / fallbackDpr)),
          QSize(qRound((rect.right - rect.left) / fallbackDpr),
                qRound((rect.bottom - rect.top) / fallbackDpr)));
    }
    // Both monitor lookups failed: rect is in global physical coordinates,
    // so the logical global rect is rect/dpr directly — no origin to add
    // (the primary monitor's physical origin is (0,0)).
    return QRect(qRound(rect.left / dpr),
                 qRound(rect.top / dpr),
                 qRound((rect.right - rect.left) / dpr),
                 qRound((rect.bottom - rect.top) / dpr));
#elif defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        return {};
    }
    QScreen* screen = QGuiApplication::screenAt(globalPos);
    const qreal dpr = screen ? screen->devicePixelRatio() : 1.0;
    const WindowRect window = topLevelWindowAt(qRound(globalPos.x() * dpr),
                                               qRound(globalPos.y() * dpr));
    if (!window.valid) {
        return {};
    }
    // Resolve the picked window's OWN screen (mirrors the Windows branch
    // above): a window on a monitor with a different scale would otherwise
    // be rescaled by the cursor screen's DPR and land at the wrong logical
    // rect. X11 geometry is in root-window (physical) coordinates, so find
    // the screen whose physical rect contains the window's top-left, then
    // convert relative to that screen's physical origin.
    const QPoint physTopLeft(window.x, window.y);
    QScreen* targetScreen = nullptr;
    for (QScreen* s : QGuiApplication::screens()) {
        const qreal sDpr = s->devicePixelRatio();
        const QRect phys = QRect(QPoint(qRound(s->geometry().x() * sDpr),
                                        qRound(s->geometry().y() * sDpr)),
                                 QSize(qRound(s->geometry().width() * sDpr),
                                       qRound(s->geometry().height() * sDpr)));
        if (phys.contains(physTopLeft)) {
            targetScreen = s;
            break;
        }
    }
    if (targetScreen != nullptr) {
        const qreal targetDpr = targetScreen->devicePixelRatio();
        const QPoint origin = targetScreen->geometry().topLeft();
        const QPoint physOrigin(qRound(origin.x() * targetDpr),
                                qRound(origin.y() * targetDpr));
        return QRect(origin +
                       QPoint(qRound((window.x - physOrigin.x()) / targetDpr),
                              qRound((window.y - physOrigin.y()) / targetDpr)),
                     QSize(qRound(window.width / targetDpr),
                           qRound(window.height / targetDpr)));
    }
    return QRect(qRound(window.x / dpr),
                 qRound(window.y / dpr),
                 qRound(window.width / dpr),
                 qRound(window.height / dpr));
#else
    Q_UNUSED(globalPos)
    return {};
#endif
}
