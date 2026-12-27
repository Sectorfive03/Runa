/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "wintaskbar.h"

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <objbase.h>
#include <shobjidl.h>
#include <windows.h>

#include <QCoreApplication>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QWindow>

#include <algorithm>
#include <cstring>
#include <functional>
#include <iterator>

#include "logging/_general.h"

using namespace Qt::StringLiterals;

namespace
{
// Thumbnail toolbar button ids.
constexpr UINT ButtonPrevious = 0;
constexpr UINT ButtonPlayPause = 1;
constexpr UINT ButtonNext = 2;

// The icons are drawn instead of loaded from the icon theme so the taskbar
// buttons work even when no icon theme has been deployed.
QImage drawGlyph(const std::function<void(QPainter &)> &paint)
{
    QImage image(32, 32, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255));
    paint(painter);
    return image;
}

QImage previousImage()
{
    return drawGlyph([](QPainter &p) {
        p.drawRoundedRect(QRectF(4, 7, 3.5, 18), 1, 1);
        QPainterPath triangle;
        triangle.moveTo(26, 7);
        triangle.lineTo(26, 25);
        triangle.lineTo(9, 16);
        triangle.closeSubpath();
        p.drawPath(triangle);
    });
}

QImage nextImage()
{
    return drawGlyph([](QPainter &p) {
        p.drawRoundedRect(QRectF(24.5, 7, 3.5, 18), 1, 1);
        QPainterPath triangle;
        triangle.moveTo(6, 7);
        triangle.lineTo(6, 25);
        triangle.lineTo(23, 16);
        triangle.closeSubpath();
        p.drawPath(triangle);
    });
}

QImage playImage()
{
    return drawGlyph([](QPainter &p) {
        QPainterPath triangle;
        triangle.moveTo(8, 5);
        triangle.lineTo(8, 27);
        triangle.lineTo(27, 16);
        triangle.closeSubpath();
        p.drawPath(triangle);
    });
}

QImage pauseImage()
{
    return drawGlyph([](QPainter &p) {
        p.drawRoundedRect(QRectF(7, 6, 6.5, 20), 1.5, 1.5);
        p.drawRoundedRect(QRectF(18.5, 6, 6.5, 20), 1.5, 1.5);
    });
}

HICON imageToIcon(const QImage &source)
{
    const QImage image = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = image.width();
    header.bV5Height = -image.height(); // top-down
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    HDC dc = GetDC(nullptr);
    void *bits = nullptr;
    HBITMAP color = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO *>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    if (!color || !bits) {
        if (color) {
            DeleteObject(color);
        }
        return nullptr;
    }

    // Format_ARGB32_Premultiplied is stored as BGRA on little endian, which
    // matches the 32 bpp DIB layout.
    for (int y = 0; y < image.height(); ++y) {
        std::memcpy(static_cast<uchar *>(bits) + y * image.bytesPerLine(), image.constScanLine(y), size_t(image.width()) * 4);
    }

    // The alpha channel drives transparency; a blank monochrome mask is the
    // standard companion for 32 bpp icons.
    HBITMAP mask = CreateBitmap(image.width(), image.height(), 1, 1, nullptr);

    ICONINFO info{};
    info.fIcon = TRUE;
    info.hbmColor = color;
    info.hbmMask = mask;
    HICON icon = CreateIconIndirect(&info);

    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}

void setTooltip(THUMBBUTTON &button, const QString &text)
{
    const int maxLength = int(std::size(button.szTip)) - 1;
    const QString clipped = text.size() > maxLength ? text.left(maxLength) : text;
    const qsizetype length = std::min<qsizetype>(clipped.toWCharArray(button.szTip), maxLength);
    button.szTip[length] = L'\0';
}
} // namespace

WindowsTaskbar *WindowsTaskbar::instance()
{
    static WindowsTaskbar *taskbar = new WindowsTaskbar();
    return taskbar;
}

WindowsTaskbar::WindowsTaskbar(QObject *parent)
    : QObject(parent)
{
}

void WindowsTaskbar::init()
{
    if (m_initAttempted) {
        return;
    }
    m_initAttempted = true;

    // Qt usually initialized COM on the GUI thread already; tolerate either
    // apartment model.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    ITaskbarList3 *taskbar = nullptr;
    const HRESULT hr = CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&taskbar));
    if (SUCCEEDED(hr) && taskbar) {
        if (SUCCEEDED(taskbar->HrInit())) {
            m_taskbar = taskbar;
        } else {
            taskbar->Release();
        }
    }

    if (!m_taskbar) {
        qCDebug(RunaplayerGeneral) << "Windows taskbar integration is not available";
        return;
    }

    if (QCoreApplication::instance()) {
        QCoreApplication::instance()->installNativeEventFilter(this);
    }
    createIcons();
}

void WindowsTaskbar::createIcons()
{
    m_previousIcon = imageToIcon(previousImage());
    m_playIcon = imageToIcon(playImage());
    m_pauseIcon = imageToIcon(pauseImage());
    m_nextIcon = imageToIcon(nextImage());
}

void WindowsTaskbar::setProgress(QWindow *window, double progress, bool paused)
{
    if (!window) {
        return;
    }
    init();
    if (!m_taskbar) {
        return;
    }

    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) {
        return;
    }
    auto *taskbar = static_cast<ITaskbarList3 *>(m_taskbar);

    const TBPFLAG state = paused ? TBPF_PAUSED : TBPF_NORMAL;
    if (m_progressHwnd != hwnd || m_progressState != int(state)) {
        if (m_progressHwnd && m_progressHwnd != hwnd) {
            // The window was recreated; clear the state on the old one.
            taskbar->SetProgressState(static_cast<HWND>(m_progressHwnd), TBPF_NOPROGRESS);
        }
        if (SUCCEEDED(taskbar->SetProgressState(hwnd, state))) {
            m_progressHwnd = hwnd;
            m_progressState = int(state);
        }
    }

    progress = std::clamp(progress, 0.0, 1.0);
    taskbar->SetProgressValue(hwnd, ULONGLONG(progress * 10000.0), 10000ULL);
}

void WindowsTaskbar::clearProgress(QWindow *window)
{
    if (!m_taskbar) {
        return;
    }
    HWND hwnd = window ? reinterpret_cast<HWND>(window->winId()) : nullptr;
    if (!hwnd) {
        hwnd = static_cast<HWND>(m_progressHwnd);
    }
    if (hwnd) {
        auto *taskbar = static_cast<ITaskbarList3 *>(m_taskbar);
        taskbar->SetProgressState(hwnd, TBPF_NOPROGRESS);
    }
    m_progressHwnd = nullptr;
    m_progressState = 0;
}

void WindowsTaskbar::ensureThumbnailButtons(QWindow *window, bool playing)
{
    if (!window) {
        return;
    }
    init();
    if (!m_taskbar) {
        return;
    }

    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) {
        return;
    }

    if (!m_buttonHwnd || m_buttonHwnd != hwnd) {
        m_buttonHwnd = hwnd;
        m_buttonsAdded = false;
        m_playing = playing;
        addButtons(hwnd);
    } else if (m_buttonsAdded && m_playing != playing) {
        m_playing = playing;
        updateButtons(hwnd, playing);
    }
}

void WindowsTaskbar::addButtons(void *hwndPtr)
{
    HWND hwnd = static_cast<HWND>(hwndPtr);
    auto *taskbar = static_cast<ITaskbarList3 *>(m_taskbar);

    THUMBBUTTON buttons[3]{};
    const UINT ids[3] = {ButtonPrevious, ButtonPlayPause, ButtonNext};
    const void *icons[3] = {m_previousIcon, m_playing ? m_pauseIcon : m_playIcon, m_nextIcon};
    const QString tips[3] = {tr("Previous"), m_playing ? tr("Pause") : tr("Play"), tr("Next")};

    for (int i = 0; i < 3; ++i) {
        buttons[i].dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        buttons[i].iId = ids[i];
        buttons[i].hIcon = static_cast<HICON>(const_cast<void *>(icons[i]));
        buttons[i].dwFlags = icons[i] ? THBF_ENABLED : THBF_DISABLED;
        setTooltip(buttons[i], tips[i]);
    }

    const HRESULT hr = taskbar->ThumbBarAddButtons(hwnd, UINT(std::size(buttons)), buttons);
    m_buttonsAdded = SUCCEEDED(hr);
    if (!m_buttonsAdded) {
        qCDebug(RunaplayerGeneral) << "Could not add taskbar thumbnail buttons" << Qt::hex << quint32(hr);
    }
}

void WindowsTaskbar::updateButtons(void *hwndPtr, bool playing)
{
    HWND hwnd = static_cast<HWND>(hwndPtr);
    auto *taskbar = static_cast<ITaskbarList3 *>(m_taskbar);

    THUMBBUTTON button{};
    button.dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
    button.iId = ButtonPlayPause;
    button.hIcon = static_cast<HICON>(playing ? m_pauseIcon : m_playIcon);
    button.dwFlags = button.hIcon ? THBF_ENABLED : THBF_DISABLED;
    setTooltip(button, playing ? tr("Pause") : tr("Play"));

    taskbar->ThumbBarUpdateButtons(hwnd, 1, &button);
}

bool WindowsTaskbar::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
{
    Q_UNUSED(result)
    if (!m_buttonsAdded || !m_buttonHwnd || !message) {
        return false;
    }
    if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG") {
        return false;
    }

    const auto *msg = static_cast<const MSG *>(message);
    if (msg->message != WM_COMMAND || msg->hwnd != static_cast<HWND>(m_buttonHwnd) || HIWORD(msg->wParam) != THBN_CLICKED) {
        return false;
    }

    switch (LOWORD(msg->wParam)) {
    case ButtonPrevious:
        Q_EMIT previousClicked();
        return true;
    case ButtonPlayPause:
        Q_EMIT playPauseClicked();
        return true;
    case ButtonNext:
        Q_EMIT nextClicked();
        return true;
    default:
        return false;
    }
}
