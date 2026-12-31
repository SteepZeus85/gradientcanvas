/*---------------------------------------------------------*\
| InstanceGuard.cpp                                         |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "InstanceGuard.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <signal.h>
#endif

namespace
{
    /*-----------------------------------------------------*\
    | The record is padded to a fixed size and rewritten in |
    | place: no temporary file + rename (which can fail on  |
    | Windows while another window is reading the file and |
    | left .owner.XXXXXX files behind)                     |
    \*-----------------------------------------------------*/
    constexpr int RECORD_SIZE = 160;

    enum class ReadResult { Missing, Unreadable, Ok };

    struct OwnerInfo
    {
        QString token;
        qint64  pid     = 0;
        qint64  beat    = 0;
    };

    ReadResult ReadOwner(const QString& path, OwnerInfo& info)
    {
        QFile f(path);

        if(!f.exists())
        {
            return ReadResult::Missing;
        }
        if(!f.open(QIODevice::ReadOnly))
        {
            return ReadResult::Unreadable;
        }

        QJsonParseError err;
        QJsonObject o = QJsonDocument::fromJson(f.readAll().trimmed(), &err).object();
        if(err.error != QJsonParseError::NoError || !o.contains("token"))
        {
            return ReadResult::Unreadable;      /* caught mid-write: just try next tick */
        }

        info.token = o.value("token").toString();
        info.pid   = (qint64)o.value("pid").toDouble();
        info.beat  = (qint64)o.value("heartbeat").toDouble();
        return ReadResult::Ok;
    }
}

bool InstanceGuard::ProcessAlive(qint64 pid)
{
    if(pid <= 0)
    {
        return false;
    }
#ifdef Q_OS_WIN
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if(!h)
    {
        /* access denied means it exists; anything else means it doesn't */
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    DWORD code  = 0;
    bool  alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
#else
    return kill((pid_t)pid, 0) == 0 || errno == EPERM;
#endif
}

InstanceGuard::InstanceGuard(const QString& owner_file, QObject* parent)
    : QObject(parent), path(owner_file),
      token(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    RemoveLeftoverTempFiles();

    timer.setInterval(HEARTBEAT_MS);
    connect(&timer, &QTimer::timeout, this, &InstanceGuard::Tick);
    timer.start();
}

InstanceGuard::~InstanceGuard()
{
    Release();
}

void InstanceGuard::RemoveLeftoverTempFiles()
{
    /*-----------------------------------------------------*\
    | Older versions wrote via QSaveFile, which could leave |
    | GradientCanvas.owner.XXXXXX files behind              |
    \*-----------------------------------------------------*/
    QFileInfo info(path);
    QDir      dir = info.absoluteDir();
    qint64    now = QDateTime::currentMSecsSinceEpoch();

    for(const QFileInfo& f : dir.entryInfoList({info.fileName() + ".*"}, QDir::Files))
    {
        if(now - f.lastModified().toMSecsSinceEpoch() > 60000)
        {
            QFile::remove(f.absoluteFilePath());
        }
    }
}

void InstanceGuard::Claim()
{
    released = false;
    if(!timer.isActive())
    {
        timer.start();
    }

    /*-----------------------------------------------------*\
    | Fail open: if the file can't be written we still      |
    | drive the lights rather than sit in standby forever   |
    \*-----------------------------------------------------*/
    WriteOwnerFile();
    SetOwner(true);
}

void InstanceGuard::Release()
{
    if(released)
    {
        return;
    }
    released = true;
    timer.stop();

    /*-----------------------------------------------------*\
    | Only remove the file if it is still ours, so a        |
    | standby window can take over straight away            |
    \*-----------------------------------------------------*/
    OwnerInfo info;
    if(ReadOwner(path, info) == ReadResult::Ok && info.token == token)
    {
        QFile::remove(path);
    }
    owner = false;
}

void InstanceGuard::Tick()
{
    if(released)
    {
        return;
    }

    OwnerInfo  info;
    ReadResult result = ReadOwner(path, info);
    qint64     now    = QDateTime::currentMSecsSinceEpoch();

    switch(result)
    {
        case ReadResult::Missing:
            Claim();                            /* owner closed */
            return;

        case ReadResult::Unreadable:
            return;                             /* keep the current state */

        case ReadResult::Ok:
            break;
    }

    if(info.token == token)
    {
        WriteOwnerFile();                       /* heartbeat */
        SetOwner(true);
        return;
    }

    /*-----------------------------------------------------*\
    | Someone else owns the lights. Only take over if their |
    | process has gone, or it has been silent for a minute  |
    | (hung, or its process id was reused after a crash)    |
    \*-----------------------------------------------------*/
    bool gone   = !ProcessAlive(info.pid);
    bool silent = (now - info.beat) > STALE_MS;

    if(gone || silent)
    {
        Claim();
    }
    else
    {
        SetOwner(false);
    }
}

bool InstanceGuard::WriteOwnerFile()
{
    QJsonObject o;
    o["token"]      = token;
    o["pid"]        = (double)QCoreApplication::applicationPid();
    o["heartbeat"]  = (double)QDateTime::currentMSecsSinceEpoch();

    QByteArray data = QJsonDocument(o).toJson(QJsonDocument::Compact);
    data = data.leftJustified(RECORD_SIZE, ' ');

    QFile f(path);
    if(!f.open(QIODevice::ReadWrite))
    {
        return false;
    }
    bool ok = f.write(data) == data.size();
    f.resize(data.size());
    f.close();
    return ok;
}

void InstanceGuard::SetOwner(bool is_owner)
{
    if(owner != is_owner)
    {
        owner = is_owner;
        emit OwnershipChanged(owner);
    }
}
