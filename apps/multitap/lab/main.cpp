#include <QElapsedTimer>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QList>
#include <QPainter>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QTimer>
#include <cmath>
#include <memory>

import multitap.direct;

namespace {
using namespace multitap::lab;

class Demo final : public Source {
public:
    bool enable() override { return true; }
    void disable() override {}
    void poll(Receiver &board) override {
        board.setSessions({1, 2});
        if (!board.direct) return;
        const auto t = (board.now - board.end + 20000) * .001;
        board.receive({1, Kind::Motion, {.motion = {true, float(.5 + .24 * std::cos(t)),
                                                       float(.5 + .21 * std::sin(t))}}});
        board.receive({2, Kind::Motion, {.motion = {false, 0, 0, int(2 * std::cos(t)), int(2 * std::sin(t))}}});
        board.receive({board.selected, std::sin(3*t) > .9 ? Kind::Down : Kind::Up, {.button = 1}});
        board.receive({board.selected, std::cos(3*t) > .9 ? Kind::KeyDown : Kind::KeyUp, {.scan = 44}});
    }
};

class Board final : public QQuickPaintedItem {
public:
    Board(QQuickItem *parent, Receiver &board, bool demo)
        : QQuickPaintedItem(parent), b(board), simulated(demo) {}

    void paint(QPainter *p) override {
        const QColor text("#eceaf9"), muted("#bcbacd"), mint("#80e7be"), gold("#ffc57a");
        const bool local = b.now < b.hold;
        const auto accent = !b.direct || local ? gold : mint;
        p->setRenderHint(QPainter::Antialiasing);
        p->fillRect(boundingRect(), QColor("#23232e"));
        const auto label = [&](qreal y, const QString &caption, QColor color, int size = 15) {
            auto font = p->font();
            font.setPixelSize(size);
            p->setFont(font);
            p->setPen(color);
            p->drawText(QPointF(24, y), caption);
        };
        QString mode = b.direct ? "DIRECT" : "MERGED";
        if (b.baseline || b.direct) mode += QString("     %1 s").arg((b.end - b.now + 999) / 1000);
        const auto name = b.selected ? QString("Guest %1 of %2").arg(b.sessions.indexOf(b.selected) + 1)
                                     .arg(b.sessions.size()) : "Waiting for a Remote Play Together guest";
        label(34, QString("%1     %2     %3").arg(simulated ? "SIMULATION" : "STEAM", mode, name), accent, 18);
        label(64, b.overlay ? "Steam overlay active" : local ? "Host has control" :
              b.status.isEmpty() ? "Trace the ring. Click or tap Space at the four dots." : b.status, text);
        const QRectF field(20, 84, width() - 40, height() - 202);
        p->setBrush(QColor("#15171f"));
        p->setPen(QColor("#464857"));
        p->drawRoundedRect(field, 12, 12);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor("#4c4c63"), 2));
        const auto cx = width() * .5, cy = height() * .5;
        const auto rx = width() * .24, ry = height() * .21;
        p->drawEllipse(QPointF(cx, cy), rx, ry);
        p->setBrush(QColor("#9389cd"));
        for (auto point : {QPointF(cx - rx, cy), QPointF(cx + rx, cy), QPointF(cx, cy - ry), QPointF(cx, cy + ry)})
            p->drawEllipse(point, 7., 7.);
        const auto summary = [](const Motion &m) {
            const auto gap = m.largest < 0 ? QString("—") : QString("%1 ms").arg(m.largest);
            return QString("%1 moves   ·   %2").arg(m.moves).arg(gap);
        };
        label(height() - 89, QString("Max motion gap at poll       Merged   %1        Direct   %2")
              .arg(summary(b.merged), summary(b.remote)), text);
        label(height() - 56, QString("Clicks   %1       Space   %2          Direct filters       M   Mouse %3       K   Keyboard %4")
              .arg(b.clicks).arg(b.spaces).arg(b.mouse ? "on" : "off", b.keyboard ? "on" : "off"), muted);
        label(height() - 23, b.direct ? "Esc   Return to merged input        Move the host mouse to take over"
              : "Tab   Select guest       B   Baseline 20 s       Enter   Direct 20 s       Esc   Stop / quit", muted);
        const QPointF cursor(b.cursor.x() * width(), b.cursor.y() * height());
        p->setPen(QPen(accent, 2));
        p->setBrush(b.pressed ? accent : QColor("#262831"));
        p->drawEllipse(cursor, 10., 10.);
        if (b.space) p->drawEllipse(cursor, 17., 17.);
    }
private:
    Receiver &b;
    bool simulated;
};

class Exercise final : public QQuickWindow {
    Receiver &b;
    Board board;
    QElapsedTimer time;
    QTimer timer;

    void keyPressEvent(QKeyEvent *event) override {
        if (event->isAutoRepeat() || !b.focused || b.overlay) return;
        switch (event->key()) {
        case Qt::Key_Enter:
        case Qt::Key_Return: b.start(); break;
        case Qt::Key_Tab: b.next(); break;
        case Qt::Key_B: b.start(true); break;
        case Qt::Key_Escape: if (b.direct || b.baseline) b.stop(); else close(); break;
        case Qt::Key_M: b.allow(!b.mouse, b.keyboard); break;
        case Qt::Key_K: b.allow(b.mouse, !b.keyboard); break;
        case Qt::Key_Space: if (!b.direct && !b.space) { b.space = true; ++b.spaces; } break;
        }
    }
    void keyReleaseEvent(QKeyEvent *event) override {
        if (!b.direct && event->key() == Qt::Key_Space) b.space = false;
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        b.tick(time.elapsed());
        if (width() && height()) b.local({event->position().x() / width(), event->position().y() / height()});
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton) return;
        if (b.direct) mouseMoveEvent(event);
        if (!b.direct) { b.pressed = true; ++b.clicks; }
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (!b.direct && event->button() == Qt::LeftButton) b.pressed = false;
    }
public:
    Exercise(Receiver &receiver, bool demo) : b(receiver), board(contentItem(), receiver, demo) {
        setTitle("Multitap · Direct Input lab");
        setMinimumSize({700, 460});
        resize(900, 520);
        setColor(QColor("#23232e"));
        connect(this, &QWindow::activeChanged, this, [this] { b.setFocused(isActive()); });
        connect(&timer, &QTimer::timeout, this, [this] {
            b.tick(time.elapsed());
            b.pixels = size() * devicePixelRatio();
            b.source.poll(b);
            board.setSize(size());
            board.update();
        });
        time.start();
        timer.setTimerType(Qt::PreciseTimer);
        timer.start(8);
    }
};
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const auto args = app.arguments();
    const auto mode = args.value(1);
    if (args.size() == 2 && mode == "--self-test") return multitap::lab::tests();
    const bool capture = args.size() == 3 && mode == "--capture";
    const bool demo = capture || (args.size() == 2 && mode == "--demo");
    if (!demo && !(args.size() == 3 && mode == "--live")) {
        qWarning("Usage: test-multitap-direct --demo | --self-test | --capture FILE | --live /path/to/libsteam_api.so");
        return 2;
    }
    std::unique_ptr<multitap::lab::Source> source;
    if (demo) source = std::make_unique<Demo>();
    else source = multitap::lab::live(args[2]);
    if (!source) return 1;
    multitap::lab::Receiver receiver(*source);
    Exercise window(receiver, demo);
    window.show();
    if (capture) {
        receiver.setFocused(true);
        source->poll(receiver);
        receiver.start();
        QTimer::singleShot(300, &window, [&] {
            app.exit(receiver.direct && receiver.remote.moves && window.grabWindow().save(args[2]) ? 0 : 1);
        });
    }
    const int result = app.exec();
    receiver.stop();
    return result;
}
