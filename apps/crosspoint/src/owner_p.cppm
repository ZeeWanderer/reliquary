module;
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStringList>

module crosspoint.inspection:owner_p;

namespace crosspoint::inspection
{
// One bounded, non-activating call through the session executable keeps
// the CLI and the long-lived stdio server independent of Qt D-Bus.
QJsonObject sessionRequest(const QStringList &arguments, const QJsonObject &payload = {})
{
    QProcess probe;
    if (payload.isEmpty()) probe.setStandardInputFile(QProcess::nullDevice());
    probe.setStandardErrorFile(QProcess::nullDevice());
    probe.start(QCoreApplication::applicationDirPath() + "/" CROSSPOINT_SESSION, arguments);
    if (!payload.isEmpty()) {
        probe.write(QJsonDocument(payload).toJson(QJsonDocument::Compact));
        probe.closeWriteChannel();
    }
    if (probe.waitForFinished(1800) && probe.exitStatus() == QProcess::NormalExit && !probe.exitCode()) {
        const auto data = QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
        if (!data.isEmpty())
            return data;
    }
    if (probe.state() != QProcess::NotRunning) {
        probe.kill();
        probe.waitForFinished(500);
    }
    return {{"owner", "unavailable"}};
}
} // namespace crosspoint::inspection
