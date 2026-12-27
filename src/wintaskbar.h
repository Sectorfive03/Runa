/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WINTASKBAR_H
#define WINTASKBAR_H

#include <QAbstractNativeEventFilter>
#include <QObject>

class QWindow;

// Native Windows taskbar integration.
//
// Adds playback progress to the taskbar button and the previous /
// play-pause / next buttons to the taskbar thumbnail preview.
class WindowsTaskbar : public QObject, private QAbstractNativeEventFilter
{
    Q_OBJECT

public:
    static WindowsTaskbar *instance();

    // Shows progress (0..1) on the window's taskbar button. While paused the
    // bar uses the yellow paused state.
    void setProgress(QWindow *window, double progress, bool paused);
    void clearProgress(QWindow *window);

    // Adds the thumbnail toolbar buttons the first time the window is seen
    // and keeps the play/pause button in sync with the playback state.
    void ensureThumbnailButtons(QWindow *window, bool playing);

Q_SIGNALS:
    void previousClicked();
    void playPauseClicked();
    void nextClicked();

protected:
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;

private:
    explicit WindowsTaskbar(QObject *parent = nullptr);

    void init();
    void createIcons();
    void addButtons(void *hwnd);
    void updateButtons(void *hwnd, bool playing);

    void *m_taskbar{nullptr}; // ITaskbarList3
    void *m_buttonHwnd{nullptr}; // HWND the thumbnail buttons were added to
    void *m_progressHwnd{nullptr}; // HWND that currently has a progress state
    void *m_previousIcon{nullptr};
    void *m_playIcon{nullptr};
    void *m_pauseIcon{nullptr};
    void *m_nextIcon{nullptr};
    int m_progressState{0};
    bool m_initAttempted{false};
    bool m_buttonsAdded{false};
    bool m_playing{false};
};

#endif // WINTASKBAR_H
