#include "editor.h"
#include "desk.h"
#include "audition.h"
#include "mictest.h"
#include "session.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickImageProvider>
#include <QTimer>
#include <QWindow>
#include <random>
import reliquary.activation;
import reliquary.jobs;

namespace
{
class Metal final : public QQuickImageProvider
{
public:
    Metal() : QQuickImageProvider(Image) {}
    QImage requestImage(const QString &, QSize *size, const QSize &) override
    {
        QImage tile(160, 160, QImage::Format_Grayscale8);
        std::minstd_rand generator(845);
        for (int y = 0; y < tile.height(); ++y)
            for (int x = 0; x < tile.width(); ++x)
                tile.scanLine(y)[x] = 4 + generator() % 101;
        if (size)
            *size = tile.size();
        return tile;
    }
};
} // namespace
void loadEditor(QQmlApplicationEngine &engine, Desk &desk, int page)
{
    // Some Linux font configurations select a COLRv1 font whose glyphs
    // have metrics but no visible ink in Qt Quick. Prefer bitmap color
    // or outline emoji for both the picker and the actual text field.
    QFontDatabase::setApplicationEmojiFontFamilies({"Twemoji", "Noto Emoji", "Symbola"});
    desk.open();
    if (desk.loading()) reliquary::jobs::dispatch();
    engine.addImageProvider("finish", new Metal);
    // Loading the placeholder and then the device can finish in a single
    // frame. Keep the loading message off the scene's animation driver.
    auto *loadingDelay = new QTimer(&engine);
    loadingDelay->setSingleShot(true);
    engine.setInitialProperties({{"host", QVariant::fromValue(&desk)},
                                 {"loadingDelay", QVariant::fromValue(loadingDelay)},
                                 {"audition", QVariant::fromValue(new Audition(&engine))},
                                 {"microphone", QVariant::fromValue(new MicTest(desk, &engine))},
                                 {"startPage", page}});
    engine.loadFromModule("Crosspoint.Editor", "Main");
}

bool presentEditor(QWindow *editor, const QString &action, const QString &token)
{
    if (action == "quit")
        return QMetaObject::invokeMethod(editor, "requestQuit");

    // A second invocation can arrive during a modal edit or file choice.
    // Cancel any deferred close, but never start another task behind it.
    auto *modal = QGuiApplication::modalWindow();
    const bool blocked = modal && (modal->modality() == Qt::ApplicationModal ||
                                   editor->isAncestorOf(modal, QWindow::IncludeTransients));
    QObject *destination = nullptr;
    const QString request = blocked && action != "recover" ? QStringLiteral("show") : action;
    if (!QMetaObject::invokeMethod(editor, "present", Q_RETURN_ARG(QObject *, destination),
                                   Q_ARG(QString, request)) || !destination)
        return false;
    auto *target = blocked ? modal : qobject_cast<QWindow *>(destination);
    if (!target)
        return false;
    // KWin groups a minimized parent with its transient dialogs. Restore
    // the parent state without spending the grant on the wrong window.
    if (blocked && editor->windowStates().testFlag(Qt::WindowMinimized))
        editor->setWindowStates(editor->windowStates() & ~Qt::WindowMinimized);
    reliquary::activateWindow(target, token);
    return true;
}

namespace {
// A disconnected editor can only reveal its interrupted decision. It
// never takes the resident's name or accepts a new session's updates.
class Recovery final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.reliquary.Crosspoint.Recovery")
    QWindow *window;
public:
    explicit Recovery(QWindow *editor) : QObject(editor), window(editor) {}
    Q_SCRIPTABLE Q_INVOKABLE bool Reveal(const QString &grant)
    {
        return window->isVisible() && presentEditor(window, "recover", grant);
    }
};
}

void watchEditorRecovery(Desk &desk, QWindow *editor)
{
    QObject::connect(&desk, &Desk::serviceStoppedChanged, editor, [&desk, editor] {
        if (!desk.serviceStopped || !editor->isVisible()) return;
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(crosspoint::recoveryPath, new Recovery(editor),
                                QDBusConnection::ExportScriptableInvokables))
            return;
        auto request = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                      "org.freedesktop.DBus", "RequestName");
        constexpr uint doNotQueue = 4;
        bus.send(request << crosspoint::recoveryService << doNotQueue);
    }, Qt::SingleShotConnection);
}

#include "editor.moc"
