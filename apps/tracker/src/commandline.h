#pragma once

#include <QCommandLineParser>
#include <QTemporaryDir>
#include <memory>

class CommandLine final : public QCommandLineParser {
public:
    explicit CommandLine(const QCoreApplication &app);
    QString catalogue();

private:
    std::unique_ptr<QTemporaryDir> demo;
};
