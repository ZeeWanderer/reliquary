#pragma once
#include <QObject>
#include <QColor>
#include <QtQml/qqmlregistration.h>
import reliquary.finish;

// Each settings scope owns its outstanding request. A late result cannot
// replace a newer sample, undo a cancellation or cross a repository switch.
class FinishPreview : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int request READ request WRITE setRequest NOTIFY requestChanged)
public:
    int request() const { return ticket; }
    void setRequest(int value) {
        if (ticket==value) return;
        ticket=value;
        emit requestChanged();
    }
    Q_INVOKABLE bool take(int value) {
        if (value<0 || value!=ticket) return false;
        setRequest(-1);
        return true;
    }
    Q_INVOKABLE double lightContrast(QColor ink, QColor support, QColor backing) const {
        return reliquary::finish::lightContrast(ink,support,backing);
    }
    Q_INVOKABLE double contrast(QColor ink, QColor support, QColor backing) const {
        return reliquary::finish::contrast(ink,support,backing);
    }
signals:
    void requestChanged();
private:
    int ticket = -1;
};
