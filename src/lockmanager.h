/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LOCKMANAGER_H
#define LOCKMANAGER_H

#include <QObject>

// Keeps the display awake while a video is playing (Windows
// SetThreadExecutionState).
class LockManager : public QObject
{
    Q_OBJECT

public:
    explicit LockManager(QObject *parent = nullptr);
    ~LockManager() = default;

public Q_SLOTS:
    void setInhibitionOn();
    void setInhibitionOff();
};

#endif // LOCKMANAGER_H
