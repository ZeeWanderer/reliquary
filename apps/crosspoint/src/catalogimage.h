#pragma once
#include <QCache>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSet>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <memory>

class CatalogImage;

// Owned by the editor's on-demand library. Requests live only as long as
// their visible items. The selected title takes precedence over grid cells.
class GamePictures final : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    explicit GamePictures(QObject *parent);
    void reset(const QString &steamHome);
    Q_INVOKABLE void clear();
    static constexpr int budget = 6 * 1024 * 1024;
    int bytes() const { return cache.totalCost(); }
    int outstanding() const { return waiting.size() + running.size(); }
    int reads() const { return submitted; }
signals:
    void invalidated();
private:
    friend class CatalogImage;
    struct Icons;
    std::shared_ptr<Icons> icons;
    QString steam;
    int submitted = 0;
    QCache<QString, QImage> cache{budget};
    QList<CatalogImage *> waiting;
    QSet<CatalogImage *> running;
    QTimer wake;
    void withdraw(CatalogImage *item);
    void pump();
};

class CatalogImage : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QObject *collection READ collection WRITE setCollection NOTIFY collectionChanged)
    Q_PROPERTY(QString entry MEMBER entry NOTIFY sourceChanged)
    Q_PROPERTY(QString icon MEMBER icon NOTIFY sourceChanged)
    Q_PROPERTY(int pixels MEMBER pixels NOTIFY sourceChanged)
    Q_PROPERTY(bool backdrop MEMBER backdrop NOTIFY sourceChanged)
    Q_PROPERTY(bool detail MEMBER detail NOTIFY sourceChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
public:
    CatalogImage();
    ~CatalogImage() override;
    QObject *collection() const { return owner; }
    void setCollection(QObject *value);
    bool ready() const { return !image.isNull(); }
signals:
    void sourceChanged();
    void collectionChanged();
    void readyChanged();
protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
private:
    friend class GamePictures;
    void request();
    void show(const QImage &result);
    QPointer<GamePictures> owner;
    QString entry, icon, token;
    int pixels = 0;
    bool detail = false, backdrop = false, upload = false;
    QImage image;
};
