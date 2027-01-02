#pragma once
#include <QObject>
#include <QPointer>
#include <QLockFile>
#include <memory>
#include <functional>
import reliquary.activation;

class QWindow;

class DesktopInstance final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.tracker.Window")
public:
    using Start = reliquary::Start;
    std::function<Start()> prepare(const QString &directory, bool demo);
    void attach(QWindow *target);
    ~DesktopInstance() override;
public slots:
    Q_SCRIPTABLE void Activate(const QString &token, const QString &directory);
private:
    QPointer<QWindow> window;
    QString service, pendingToken, pendingPath;
    bool pending = false;
    std::shared_ptr<QLockFile> fallback;
};
