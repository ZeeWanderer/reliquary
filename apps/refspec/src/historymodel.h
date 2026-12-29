#pragma once
#include <QAbstractListModel>
#include <QHash>
#include <memory>
#include <stop_token>

class HistoryModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int tracks READ tracks NOTIFY extentChanged)
    Q_PROPERTY(int total READ total NOTIFY extentChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY extentChanged)
public:
    struct Seed;
    using Result = std::shared_ptr<Seed>;
    static Result read(const QString &path,const QStringList &tips,const QString &mode,
                       const QString &query,std::stop_token token,const QStringList &anchors,
                       const QHash<QString,int> &tipsByOrigin,bool tracked,bool firstParent=false,bool topology=false);
    explicit HistoryModel(Result initial);
    ~HistoryModel() override;

    int rowCount(const QModelIndex &parent={}) const override;
    QHash<int,QByteArray> roleNames() const override;
    QVariant data(const QModelIndex &index,int role) const override;
    void restoreRowOffset(qreal offset);
    int tracks() const;
    int total() const;
    QString problem() const;
    Q_INVOKABLE QVariantMap row(int index) const;
    QVariantList cached() const;
    int find(const QString &id) const;
    Q_INVOKABLE QStringList orderedIds(int first,int last) const;
    Q_INVOKABLE int position(const QString &id) const;
    bool awaitOpening(const QString &head);
    void pin(int selected,const QString &base);
    void setActive(bool active);
    // A fractional first row preserves partial scrolls without knowing the view's density.
    Q_INVOKABLE void visit(qreal first,int last);
    Q_INVOKABLE qreal rowOffset() const;
    Q_INVOKABLE bool awaitingCount() const;
    Q_INVOKABLE void retry();
signals:
    void extentChanged();
private:
    struct State;
    std::unique_ptr<State> d;
};
