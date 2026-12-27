#pragma once

#include <QPointer>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

class WindowPlacement : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY modeChanged)
    Q_PROPERTY(bool maximized READ maximized NOTIFY modeChanged)
    Q_PROPERTY(bool framed READ framed NOTIFY modeChanged)
    Q_PROPERTY(bool manual MEMBER manual NOTIFY manualChanged)
    Q_PROPERTY(int verticalMargins MEMBER verticalMargins NOTIFY marginsChanged)
public:
    bool fullscreen() const { return mode == QWindow::FullScreen; }
    bool maximized() const { return mode == QWindow::Maximized || (fullscreen() && fromMaximized); }
    bool framed() const { return mode == QWindow::Windowed && !awaitingNormal; }

    Q_INVOKABLE void open(QWindow *host, const QString &role, QSize opening);
    Q_INVOKABLE void minimize();
    Q_INVOKABLE void toggleFullscreen();
    Q_INVOKABLE void toggleMaximized();
signals:
    void modeChanged();
    void manualChanged();
    void marginsChanged();
private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void observeMode(QWindow::Visibility visibility);
    QSize normalSurfaceSize() const;
    void acceptNormalSize();
    void restoreAfterStateChange();
    void rememberSize();
    void save();

    QPointer<QWindow> window;
    QString group;
    QString normalPosition;
    QSize normal;
    QWindow::Visibility mode = QWindow::Windowed;
    bool provisional = false;
    bool normalEdited = false;
    bool modeEdited = false;
    bool awaitingNormal = false;
    bool fromMaximized = false;
    bool manual = true;
    int verticalMargins = 0;
};
