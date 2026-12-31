#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

inline QDir hardwareDirectory()
{
    #ifdef VECTORRF_PUBLIC_PACKAGE
        return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/hardware");
    #else
        return QDir(QCoreApplication::applicationDirPath() + "/../.local");
    #endif
}
