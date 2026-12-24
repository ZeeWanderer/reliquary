#pragma once

#include <QKeySequence>
#include <QObject>
#include <QtQml/qqmlregistration.h>

// Use the same formatter as Shortcut.nativeText for unregistered menu keys.
class ShortcutText : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    Q_INVOKABLE QString nativeText(const QString &portable) const
    {
        const auto keys = QKeySequence::fromString(portable, QKeySequence::PortableText);
        return keys.toString(QKeySequence::NativeText);
    }
};
