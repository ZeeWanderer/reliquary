#include <QGuiApplication>
#include <QSemaphore>
#include <QTimer>
#include <QWindow>
#include <stop_token>
import reliquary.application;
import reliquary.jobs;

using namespace reliquary;

int main(int argc,char **argv)
{
    QGuiApplication app(argc,argv);
    jobs::DrainOnExit drain;
    QWindow primary;
    QSemaphore gate;
    int deliveries=0;
    watchClose(&primary);
    primary.show();

    auto hold=[&](jobs::Delivery done) {
        if (!jobs::submit(&primary,"publish",jobs::Lane::Write,jobs::Priority::Foreground,
            [&,done](std::stop_token) {
                if (!gate.tryAcquire(1,4000)) qFatal("Publication timed out");
                return done;
            })) qFatal("Publication refused");
        QTimer::singleShot(50,&primary,[&] {
            if (primary.isVisible()) qFatal("A blocked write kept the window open");
            gate.release();
        });
    };

    QTimer::singleShot(0,&primary,[&] {
        hold([&] {
            ++deliveries;
            // A late failure must reopen the same primary and invalidate exit.
            recoverClose();
            QTimer::singleShot(50,&primary,[&] {
                if (!primary.isVisible()) qFatal("No recovery surface");
                hold([&] {
                    ++deliveries;
                    hold([&] { ++deliveries; });
                });
                primary.close();
                QCoreApplication::quit();
            });
        });
        primary.close();
        primary.show(); // incoming activation while the first close is pending
        QTimer::singleShot(10,&primary,[&] { QCoreApplication::quit(); });
    });
    QTimer::singleShot(5000,&primary,[] { QCoreApplication::exit(2); });
    return app.exec()==0 && deliveries==3 && !jobs::pendingWrites() ? 0 : 1;
}
