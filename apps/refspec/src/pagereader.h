#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QVariantMap>
#include <stop_token>

class PageReader : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap media READ media WRITE setMedia NOTIFY mediaChanged)
public:
    using QObject::QObject;
    ~PageReader() override { pending.request_stop(); }
    QVariantMap media() const { return current; }
    void setMedia(const QVariantMap &value);
    Q_INVOKABLE void load(int side,qint64 offset,int radius,bool preserve,qint64 line,bool old,
                          const QString &path,const QVariantMap &options);
    Q_INVOKABLE void attach(QQuickTextDocument *document,bool marks);
    Q_INVOKABLE int byteOffset(int block,int position) const;
signals:
    void mediaChanged();
    void loaded(QVariantMap page,bool preserve);
    void failed(QString message);
private:
    QVariantMap current;
    QList<QList<quint16>> byteOffsets;
    QPointer<QSyntaxHighlighter> painter;
    std::stop_source pending;
};
