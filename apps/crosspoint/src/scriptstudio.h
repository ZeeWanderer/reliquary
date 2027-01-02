#pragma once
#include <QJsonObject>
#include <QObject>
#include <QUrl>
#include <QVariantList>

class Desk;
class QProcess;
class QFileSystemWatcher;

class ScriptStudio final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
public:
    explicit ScriptStudio(Desk *parent);
    bool busy() const { return working; }
    bool running() const { return process; }
    Q_INVOKABLE QVariantList catalog() const { return rows; }
    Q_INVOKABLE QString source(const QString &id) const;
    Q_INVOKABLE QString copyName(const QString &title) const;
    Q_INVOKABLE void target(const QString &uid, bool pointer, const QVariantMap &bindings);
    Q_INVOKABLE QVariantMap review() const;
    Q_INVOKABLE void permit(int outputs, const QStringList &selection = {});
    Q_INVOKABLE void open(const QString &owner);
    Q_INVOKABLE void change(const QString &action, const QString &id, const QString &name,
                            const QString &text, bool reviewed);
    Q_INVOKABLE QUrl exportTarget(const QUrl &folder, const QString &title) const;
    Q_INVOKABLE void file(const QUrl &url, bool exporting, const QString &text);
    Q_INVOKABLE void test(const QString &text, int event, int number);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void workspace(const QString &id, int line);
    Q_INVOKABLE void detach();
    Q_INVOKABLE void release();
signals:
    void busyChanged();
    void runningChanged();
    void ready(QString operation, QString id, QString linked, QString error);
    void fileReady(bool exporting, QString source, QString error);
    void result(QString output, QString error);
    void workspaceReady(QString source, QString path, QString error);
    void fileChanged();
private:
    friend class Desk;
    Desk *host;
    QString profile, revision;
    static QVariantList catalogRows(const QJsonObject &entries, const QJsonObject &links);
    QVariantList rows, macroRows;
    QString library;
    QJsonObject definitions;
    bool approved = false;
    QString unit;
    bool mouse = false;
    QStringList controls;
    QJsonObject links, entries, access;
    bool working = false, loaded = false;
    QProcess *process = nullptr;
    QFileSystemWatcher *watcher = nullptr;
};
