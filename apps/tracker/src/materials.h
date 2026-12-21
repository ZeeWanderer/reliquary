#pragma once
#include <QQuickImageProvider>
class Materials final : public QQuickImageProvider {
public:
    Materials() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &) override;
};
