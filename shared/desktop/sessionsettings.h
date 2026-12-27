#pragma once
#include <QObject>
#include <QVariant>
#include <QQmlParserStatus>
#include <QtQml/qqmlregistration.h>

// QML-declared properties read the in-memory projection, including during
// construction and close. Persist only explicit changes after initial load.
class SessionSettings : public QObject, public QQmlParserStatus {
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QString category MEMBER category)
public:
    using QObject::QObject;
    void classBegin() override {}
    void componentComplete() override;
    Q_INVOKABLE QVariant value(const QString &key, const QVariant &fallback = {}) const;
    Q_INVOKABLE void setValue(const QString &key, const QVariant &value);
private slots:
    void changed();
private:
    QString category;
    bool loading=false;
};
