#pragma once

#include <QDBusMessage>
#include <QObject>

namespace crosspoint
{
// QDBusConnection dispatches signals through a meta-object slot.
class PortalReceiver : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

public slots:
    virtual void notified(const QDBusMessage &message) = 0;
};
}
