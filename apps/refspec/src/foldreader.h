#pragma once
#include <QObject>
#include <QVariant>
#include <memory>

// Each comparison pane owns its own expansion state, including detached views.
class FoldReader : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariant input READ input WRITE setInput NOTIFY inputChanged)
    Q_PROPERTY(QVariantList lines READ lines NOTIFY changed)
    Q_PROPERTY(QVariantList split READ split NOTIFY changed)
    Q_PROPERTY(QVariantMap unifiedLayout READ unifiedLayout NOTIFY changed)
    Q_PROPERTY(QVariantMap splitLayout READ splitLayout NOTIFY changed)
    Q_PROPERTY(bool expanded READ expanded NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit FoldReader(QObject *parent=nullptr);
    ~FoldReader() override;
    QVariant input() const;
    void setInput(const QVariant &input);
    QVariantList lines() const;
    QVariantList split() const;
    QVariantMap unifiedLayout() const;
    QVariantMap splitLayout() const;
    bool expanded() const;
    bool busy() const;
    Q_INVOKABLE int position(int ordinal,int pair,bool paired) const;
    Q_INVOKABLE void reveal(int id,const QString &direction,const QVariantMap &options);
signals:
    void inputChanged();
    void restyleRequested();
    void changed();
    void busyChanged();
    void replacing(int gap);
    void replaced();
    void failed(int id,QString message);
private:
    struct State;
    std::unique_ptr<State> d;
};
