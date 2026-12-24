#pragma once

#include <QDir>
#include <QProcessEnvironment>
#include <QSettings>
#include <QTemporaryDir>

// Git, the shell and FSEvents report physical paths. Resolve aliases like
// /var -> /private/var before assigning HOME or comparing worktree names.
inline QDir testHome(const QTemporaryDir &sandbox)
{
    if (!sandbox.isValid() || !QDir::setCurrent(sandbox.path()))
        qFatal("Cannot enter the disposable test directory");
    const auto home=QDir::current();
    for (const auto &key : QProcessEnvironment::systemEnvironment().keys())
        if (key.startsWith("GIT_")) qunsetenv(key.toLatin1());
    for (auto key : {"HOME","XDG_CONFIG_HOME","XDG_CACHE_HOME","XDG_DATA_HOME","GIT_CEILING_DIRECTORIES"})
        qputenv(key,home.path().toUtf8());
#ifdef Q_OS_MACOS
    // Foundation resolves Library separately from HOME and XDG.
    qputenv("CFFIXED_USER_HOME",home.path().toUtf8());
#endif
    qputenv("GIT_CONFIG_NOSYSTEM","1");
    if (!qEnvironmentVariableIsSet("REFSPEC_TEST_VIRTUAL")) {
        qputenv("QT_QPA_PLATFORM","offscreen");
        qputenv("QT_QUICK_BACKEND","software");
    }
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,home.path());
    return home;
}
