module;
#include <QEvent>
#include <QGuiApplication>
#include <QPointer>
#include <QTimer>
#include <QWindow>
#ifdef RELIQUARY_PLASMA
#include "resident.h"
#endif

module reliquary.application;
import reliquary.jobs;
import reliquary.settings;
#ifdef RELIQUARY_PLASMA
import reliquary.activation;
#endif

namespace reliquary {
namespace {
class Closing final : public QObject {
    QPointer<QWindow> window;
    const bool automatic, offerTray;
    bool pending=false;
    quint64 generation=0;
    int result=0;
#ifdef RELIQUARY_PLASMA
    QPointer<Resident> item;
#endif

    void cancel()
    {
        pending=false;
        ++generation;
#ifdef RELIQUARY_PLASMA
        if (item) item->deleteLater();
        item=nullptr;
#endif
    }

    void status(quint64 ticket)
    {
        if (ticket!=generation || !jobs::pendingWrites() || !window) return;
#ifdef RELIQUARY_PLASMA
        if (!offerTray) return;
        item=new Resident(QGuiApplication::applicationDisplayName(),"document-save");
        item->setParent(this);
        item->setToolTip("Finishing changes…");
        connect(item,&Resident::requested,this,[this,ticket](const QString &token) {
            if (ticket==generation) reopen(token);
        });
        // A second Quit must never interrupt an accepted publication.
        connect(item,&Resident::quitRequested,this,[this,ticket] {
            if (ticket==generation && item) item->setToolTip("Waiting for changes to finish…");
        });
        connect(item,&Resident::availabilityChanged,this,[this,ticket](bool available) {
            if (ticket==generation && !available && jobs::pendingWrites(false)) reopen();
        });
        QTimer::singleShot(600,this,[this,ticket] {
            if (ticket==generation && item && !item->available() && jobs::pendingWrites(false)) reopen();
        });
#else
        if (jobs::pendingWrites(false)) reopen();
#endif
    }

    void settle(quint64 ticket)
    {
        if (ticket!=generation) return;
        jobs::fence(this,[this,ticket] {
            if (ticket!=generation) return;
            // A delivered receipt can launch the next stage of a publication.
            if (jobs::pendingWrites()) return settle(ticket);
            if (window && window->isVisible()) return cancel();
            cancel();
            QCoreApplication::exit(result);
        });
    }

    bool eventFilter(QObject *target,QEvent *event) override
    {
        if (target!=qApp || event->type()!=QEvent::Quit || !window) return false;
        if (!pending) {
            // Close the primary through its normal prompt and draft guards.
            // The shelf decides when its independent readers have all left.
            if (window->isVisible()) window->close();
            else begin();
        }
        return true;
    }

public:
    Closing(QWindow *primary,bool tray)
        : QObject(qApp),window(primary),automatic(QGuiApplication::quitOnLastWindowClosed()),offerTray(tray)
    {
        qApp->installEventFilter(this);
        if (automatic) {
            QGuiApplication::setQuitOnLastWindowClosed(false);
            connect(qApp,&QGuiApplication::lastWindowClosed,this,[this] { begin(); });
        }
        connect(window,&QWindow::visibleChanged,this,[this](bool visible) {
            if (visible && pending) cancel();
        });
    }

    void reopen(const QString &token={})
    {
        if (!pending || !window) return;
        cancel();
#ifdef RELIQUARY_PLASMA
        activateWindow(window,token);
#else
        window->show();
        window->requestActivate();
#endif
    }

    void begin(int code=0)
    {
        if (pending) return;
        pending=true;
        result=code;
        const auto ticket=++generation;
        // Let all closing handlers capture their final edits before fencing.
        QTimer::singleShot(0,this,[this,ticket] {
            if (ticket!=generation) return;
            saveSettings(this,[this,ticket](bool saved) {
                if (ticket!=generation) return;
                // The settings writer retains failed patches for final drain.
                if (!saved) qWarning("Could not save preferences. Retrying during shutdown.");
                settle(ticket);
            });
        });
        QTimer::singleShot(750,this,[this,ticket] { status(ticket); });
    }

    void finish(int code)
    {
        if (window) window->hide();
        begin(code);
    }
};
QPointer<Closing> closing;
}

void watchClose(QWindow *window,bool temporaryTray)
{
    Q_ASSERT(window && !closing);
    closing=new Closing(window,temporaryTray);
}
void recoverClose() { if (closing) closing->reopen(); }
void finishClose(int code)
{
    if (closing) closing->finish(code);
    else QCoreApplication::exit(code);
}
}
