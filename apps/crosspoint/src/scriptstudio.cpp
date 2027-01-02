#include "scriptstudio.h"
#include "desk.h"
#include <QCoreApplication>
#include <QDir>
#include <QHash>
#include <QProcess>
#include <QSet>
#include <QTimer>
#include <algorithm>
#include <stop_token>
#include <utility>
import crosspoint.scripts;
import crosspoint.assignments;
import crosspoint.mousebuttons;
import reliquary.jobs;

QObject *Desk::scripts()
{
    if (!studio) studio = new ScriptStudio(this);
    return studio;
}

ScriptStudio::ScriptStudio(Desk *parent) : QObject(parent), host(parent) {}

QVariantList ScriptStudio::catalogRows(const QJsonObject &entries, const QJsonObject &links)
{
    QHash<QString, QStringList> uses;
    for (auto it = links.begin(); it != links.end(); ++it)
        uses[it.value().toString()].append(it.key());
    struct Row { QString id, name; };
    QList<Row> sorted;
    sorted.reserve(entries.size());
    for (auto it = entries.begin(); it != entries.end(); ++it)
        sorted.append(Row{it.key(), it.value().toObject().value("name").toString()});
    std::ranges::sort(sorted, [](const Row &a, const Row &b) {
        const int order = a.name.localeAwareCompare(b.name);
        return order < 0 || (!order && a.id < b.id);
    });
    QVariantList items;
    items.reserve(sorted.size());
    for (const auto &row : std::as_const(sorted))
        items.append(QVariantMap{{"id", row.id}, {"name", row.name}, {"uses", uses.value(row.id)}});
    return items;
}

QString ScriptStudio::source(const QString &id) const
{
    return entries.value(id).toObject().value("source").toString();
}

QString ScriptStudio::copyName(const QString &title) const
{
    QSet<QString> used;
    for (const auto &entry : entries)
        used.insert(entry.toObject().value("name").toString().toCaseFolded());
    for (int i = 1; ; ++i) {
        const auto suffix = i == 1 ? QStringLiteral(" copy") : QStringLiteral(" copy %1").arg(i);
        auto base = title.left(80 - suffix.size());
        if (!base.isEmpty() && base.back().isHighSurrogate())
            base.chop(1);
        const auto candidate = base.trimmed() + suffix;
        if (!used.contains(candidate.toCaseFolded())) return candidate;
    }
}

void ScriptStudio::target(const QString &uid, bool pointer, const QVariantMap &bindings)
{
    if (loaded || working) return;
    unit = uid;
    mouse = pointer;
    controls.clear();
    if (host->demo())
        if (auto map = crosspoint::actions::compile(bindings, mouse))
            controls = map->scriptControls(mouse);
}

QVariantMap ScriptStudio::review() const
{
    const auto grant = access.value(profile).toObject().value(unit).toObject();
    QStringList labels;
    for (const auto &field : controls) {
        auto name = field.section(':', -1);
        if (name.startsWith('F')) name += " → G" + name.sliced(1);
        else if (const auto *button = crosspoint::mousebuttons::binding(field))
            name = QStringLiteral("%1 → %2").arg(QLatin1StringView(button->label))
                .arg(crosspoint::actions::scriptNumber(button->bit()));
        else name = name.toUpper();
        if (field.startsWith("layer:")) name.prepend("G-Shift + ");
        labels.append(name);
    }
    return {{"controls", labels}, {"outputs", grant.value("outputs").toInt()},
            {"revision", crosspoint::scripts::accessRevision(profile, unit, grant)},
            {"anyAccess", !access.value(profile).toObject().isEmpty()},
            {"macros", macroRows}, {"selection", approved ? grant.value("macros").toObject().keys() : QStringList{}},
            {"matches", approved}};
}

void ScriptStudio::permit(int outputs, const QStringList &selection)
{
    if (!working && loaded && outputs >= 0 && outputs <= crosspoint::scripts::allOutputs)
        host->scriptOperation(profile, outputs ? "allow" : "forget", links.value(profile).toString(),
                              {}, {}, true, outputs, selection);
}

void ScriptStudio::open(const QString &owner)
{
    if (working) return;
    loaded = false;
    profile = owner;
    host->scriptOperation(owner, "open", {}, {}, {}, false);
}

void ScriptStudio::release()
{
    detach();
    stop();
    if (!host->demo() && !working) {
        rows = {};
        entries = {};
        links = {};
        access = {};
        revision.clear();
    }
    library.clear();
    definitions = {};
    macroRows = {};
    approved = false;
    loaded = false;
}

void ScriptStudio::change(const QString &action, const QString &id, const QString &name,
                          const QString &text, bool reviewed)
{
    if (!working && loaded && (action == "save" || action == "delete" || action == "link"))
        host->scriptOperation(profile, action, id, name, text, reviewed);
}

QUrl ScriptStudio::exportTarget(const QUrl &folder, const QString &title) const
{
    // Titles can contain path separators. They suggest one leaf in the chosen directory.
    auto name = title.size() <= 84 ? title.trimmed() : QString{};
    name.replace('/', '_').replace('\\', '_');
    if (name.endsWith(".lua", Qt::CaseInsensitive)) name.chop(4);
    while (name.startsWith('.')) name.remove(0, 1);
    if (name.isEmpty() || name.size() > 80) name = "Script";
    const QDir dir(folder.isLocalFile() ? folder.toLocalFile() : QDir::homePath());
    return QUrl::fromLocalFile(dir.filePath(name + ".lua"));
}

void ScriptStudio::file(const QUrl &url, bool exporting, const QString &text)
{
    namespace jobs = reliquary::jobs;
    if (working) return;
    working = jobs::submit(this, "crosspoint.script.file", exporting ? jobs::Lane::Write : jobs::Lane::Io,
        jobs::Priority::Visible, [this, url, exporting, text](std::stop_token) {
            QString issue;
            QString data;
            if (exporting) {
                if (!crosspoint::scripts::exportFile(url, text))
                    issue = "Choose a writable .lua file and valid source up to 128 KiB.";
            } else if (const auto value = crosspoint::scripts::loadFile(url)) data = *value;
            else issue = "Choose a local UTF-8 text file up to 128 KiB.";
            return [this, exporting, issue, data] {
                working = false;
                emit busyChanged();
                emit fileReady(exporting, data, issue);
            };
        }, {.onFailure=[this,exporting] {
            working = false;
            emit busyChanged();
            emit fileReady(exporting, {}, "File operation interrupted. Check the file.");
        }});
    emit busyChanged();
    if (!working) emit fileReady(exporting, {}, "File service busy. Try again.");
}

void ScriptStudio::test(const QString &text, int event, int number)
{
    if (working || process) return;
    if (!crosspoint::scripts::validSource(text) || event < 0 || event > 3 || number < 1 ||
        number > (event == 2 ? 3 : event == 3 ? 11 : 18)) {
        emit result({}, "Check the event and source. Scripts must be UTF-8 text up to 128 KiB.");
        return;
    }
    auto *run = new QProcess(this);
    process = run;
    run->setProcessEnvironment(QProcessEnvironment{});
    run->setWorkingDirectory("/");
    run->setUnixProcessParameters({QProcess::UnixProcessFlag::CloseFileDescriptors |
                                   QProcess::UnixProcessFlag::ResetSignalHandlers});
    auto finish = [this, run](QString error) {
        if (run->state() == QProcess::NotRunning) run->deleteLater();
        if (process != run) return;
        process = nullptr;
        const auto output = QString::fromUtf8(run->readAllStandardOutput());
        emit runningChanged();
        emit result(output, error);
    };
    connect(run, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError issue) {
        if (issue == QProcess::FailedToStart) finish("The Lua test worker could not start.");
    });
    connect(run, &QProcess::finished, this, [run, finish](int code, QProcess::ExitStatus status) {
        auto problem = QString::fromUtf8(run->readAllStandardError()).trimmed();
        if ((status != QProcess::NormalExit || code != 0) && problem.isEmpty())
            problem = "Test worker stopped unexpectedly or exceeded its resource limit.";
        finish(problem);
    });
    QTimer::singleShot(3000, run, [this, run, finish] {
        if (process == run) {
            run->kill();
            finish("Test exceeded three seconds.");
        }
    });
    emit runningChanged();
    run->start(QCoreApplication::applicationDirPath() + "/" CROSSPOINT_LUA,
               {QString::number(event), QString::number(number)});
    if (process == run) {
        run->write(text.toUtf8());
        run->closeWriteChannel();
    }
}

void ScriptStudio::stop()
{
    if (auto *run = std::exchange(process, nullptr)) {
        run->kill();
        emit runningChanged();
        emit result({}, "Test stopped.");
    }
}
