/*
 * SPDX-FileCopyrightText: 2020 George Florea Bănuș <georgefb899@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "lockmanager.h"

#include <windows.h>

LockManager::LockManager(QObject *parent)
    : QObject(parent)
{
}

void LockManager::setInhibitionOff()
{
    SetThreadExecutionState(ES_CONTINUOUS);
}

void LockManager::setInhibitionOn()
{
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
}

#include "moc_lockmanager.cpp"
