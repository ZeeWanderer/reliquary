module;
#include <QCommandLineParser>
#include <QTemporaryDir>
#include <memory>

export module tracker.commandline;

export class CommandLine final : public QCommandLineParser {
public:
    explicit CommandLine(const QCoreApplication &app);
    QString catalogue();

private:
    std::unique_ptr<QTemporaryDir> demo;
};
