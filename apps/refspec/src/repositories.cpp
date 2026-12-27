#include "repositories.h"
#include <QDir>
#include <QJsonDocument>
#include <QSet>
#include <utility>

import refspec.git;
import refspec.requests;
import reliquary.settings;

namespace jobs = reliquary::jobs;

void Repositories::finish(const QPair<QStringList,QString> &result)
{
    running = false;
    if (std::exchange(inspecting,false)) {
        report = stop.stop_requested() ? "Refresh cancelled" : result.second;
    } else if (stop.stop_requested()) {
        report = "Scan cancelled";
    } else {
        const auto [paths,note] = result;
        const auto added = append(paths);
        report = QString("Found %1   ·   Added %2").arg(paths.size()).arg(added);
        if (!note.isEmpty()) report += "   ·   "+note;
        if (added) save();
    }
    emit progress();
}

Repositories::~Repositories() { stop.request_stop(); }

void Repositories::restore()
{
    persistent = true;
    reliquary::Settings settings;
    if (settings.contains("repositories")) {
        auto prior = QJsonDocument::fromJson(settings.value("repositories").toByteArray()).toVariant().toList();
        if (rows.isEmpty()) {
            rows=std::move(prior);
            emit changed();
        } else {
            // The shell can already be in use while the first snapshot loads.
            for (const auto &row : prior) {
                const auto index=find(row.toMap().value("path").toString());
                if (index<0) rows.append(row);
                else rows[index]=row;
            }
            save();
        }
    } else {
        // Import old labels once. Do not stat possibly offline drives at startup.
        append(settings.value("recent").toStringList()+settings.value("session/tabs").toStringList());
        save();
        settings.remove("recent");
    }
}

void Repositories::save()
{
    if (persistent)
        reliquary::Settings().setValue("repositories",QJsonDocument::fromVariant(rows).toJson(QJsonDocument::Compact));
    emit changed();
}

int Repositories::append(const QStringList &paths)
{
    QSet<QString> known;
    for (const auto &row : std::as_const(rows)) known.insert(row.toMap().value("path").toString());
    const int before = rows.size();
    for (const auto &path : paths) {
        if (!QDir::isAbsolutePath(path) || known.contains(path)) continue;
        rows << QVariantMap{{"path",path},{"group",""},{"pinned",false}};
        known.insert(path);
    }
    return rows.size()-before;
}

int Repositories::find(const QString &path) const
{
    for (int i=0;i<rows.size();++i)
        if (rows.at(i).toMap().value("path")==path) return i;
    return -1;
}

void Repositories::opened(const QString &path,bool newTab)
{
    const int index = find(path);
    if (index==0) return;
    if (index<0) {
        // Refreshing a tab must not undo an explicit removal from the list.
        if (!newTab || !append({path})) return;
        rows.move(rows.size()-1,0);
    } else rows.move(index,0);
    save();
}

void Repositories::pin(const QString &path)
{
    const int i = find(path);
    if (i<0) return;
    auto entry = rows.at(i).toMap();
    entry["pinned"] = !entry.value("pinned").toBool();
    rows[i] = entry;
    save();
}

void Repositories::group(const QString &path,const QString &name)
{
    const int i = find(path);
    if (i<0) return;
    auto entry = rows.at(i).toMap();
    QStringList parts;
    for (const auto &part : name.split('/'))
        if (!part.trimmed().isEmpty()) parts << part.trimmed();
    entry["group"] = parts.join('/');
    rows[i] = entry;
    save();
}

void Repositories::forget(const QString &path)
{
    const int i = find(path);
    if (i<0) return;
    rows.removeAt(i);
    save();
}

void Repositories::refresh(const QString &path)
{
    if (running || find(path)<0) return;
    stop=std::stop_source{};
    inspecting=running=true;
    report="Checking "+path;
    emit progress();
    auto read=[path,token=stop.get_token()]() -> QPair<QStringList,QString> {
        try {
            const auto repo=refspec::projectSummary(path,token);
            const auto head=repo.head.isEmpty() ? QString("Unborn") : repo.head.left(10);
            return {{},QStringList{path,repo.branch,head,repo.divergence}.join("   ").trimmed()};
        } catch (const std::exception &e) {
            return {{},path+"   "+QString::fromUtf8(e.what())};
        }
    };
    if (!refspec::request(this,"refspec.repositories",jobs::Priority::Visible,std::move(read),
                          [this](const auto &result){ finish(result); },{},stop)) {
        running=inspecting=false;
        report="Busy. Try again.";
        emit progress();
    }
}

void Repositories::scan(const QUrl &folder)
{
    if (running || !folder.isLocalFile()) return;
    stop = std::stop_source{};
    running = true;
    report = "Scanning folders…";
    emit progress();
    auto read=[path=folder.toLocalFile(),token=stop.get_token()] {
        return refspec::findRepositories(path,token);
    };
    if (!refspec::request(this,"refspec.repositories",jobs::Priority::Visible,std::move(read),
                          [this](const auto &result){ finish(result); },{},stop)) {
        running=inspecting=false;
        report="Busy. Try again.";
        emit progress();
    }
}

void Repositories::cancel() { stop.request_stop(); }

void Repositories::clearMessage()
{
    if (running) return;
    report.clear();
    emit progress();
}
