#pragma once
#include <QAbstractListModel>
#include <QJsonObject>
#include <QMap>
#include <QVariantMap>
#include <QUrl>

// Created only on the editor's Installed page. No catalog state or
// discovery work follows the active profile into the resident.
class GameCatalog final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QObject *pictures READ pictures CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(QString status MEMBER status NOTIFY statusChanged)
    Q_PROPERTY(bool failed MEMBER failed NOTIFY statusChanged)
    Q_PROPERTY(bool ready MEMBER ready NOTIFY statusChanged)
    Q_PROPERTY(bool writable MEMBER writable NOTIFY statusChanged)
    Q_PROPERTY(QVariantList facets MEMBER facets NOTIFY resultsChanged)
    Q_PROPERTY(QVariantMap selected READ selected NOTIFY selectionChanged)
    Q_PROPERTY(int cursor READ cursor NOTIFY selectionChanged)
    Q_PROPERTY(int count READ count NOTIFY resultsChanged)
public:
    GameCatalog(QString directory, QString root, bool sample, QObject *parent);
    QHash<int, QByteArray> roleNames() const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    int count() const { return matches.size(); }
    int cursor() const { return current; }
    QObject *pictures() const { return artwork; }
    bool busy() const { return working; }
    QVariantMap selected() const;
    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void open(bool rescan);
    Q_INVOKABLE void filter(const QString &text, const QString &section, const QString &source,
                            bool favorites, const QStringList &tags, const QString &order);
    Q_INVOKABLE void change(const QString &key, const QString &action, const QString &value);
    Q_INVOKABLE void addProgram(const QUrl &file, const QString &replace);
    Q_INVOKABLE void pickWindow(const QString &key);
    Q_INVOKABLE void cancelPick();
    Q_INVOKABLE void clearMessage();
signals:
    void statusChanged();
    void resultsChanged();
    void selectionChanged();
    void savingChanged(bool saving);
    void saved();
    void windowPicked(const QString &id);
    void revealing(const QString &section);
private:
    void rebuild(bool keep, QList<QVariantMap> *replacement = nullptr, const QString &preferred = {});
    void finish(QString error, const QString &message = {});
    const QString directory, steam;
    const bool demo;
    bool ready = false, working = false, failed = false, writable = false;
    QObject *const artwork;
    QObject *picker = nullptr;
    QString status;
    QJsonObject library;
    QVariantList installed;
    QList<QVariantMap> items;
    QList<int> matches;
    QVariantList facets;
    int current = -1;
    QString needle, section, source, order;
    bool favoritesOnly = false;
    QStringList tags;
};
