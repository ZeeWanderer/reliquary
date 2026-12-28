module;

#include <QHash>
#include <QQuickAsyncImageProvider>
#include <memory>

export module library.covers;
import library.catalog;

export class Covers final : public QQuickAsyncImageProvider {
public:
    Covers();
    ~Covers() override;

    // Resolve this alongside the catalog read, including path validation.
    struct Sources {
        QHash<QString,QString> paths;
        QString directory;
    };
    static Sources prepareSources(const QString &folder, const QList<Book> &books);
    void install(Sources sources);
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &) override;
    void viewport(QStringList visible, QStringList ahead, QSize box, int columns = 0, int firstRow = 0);

    struct Stats {
        int memory = 0, disk = 0, decoded = 0, warmed = 0, written = 0;
        qsizetype bytes = 0;
        int active = 0, queued = 0, writes = 0;
    };
    Stats stats() const;
    // Tests and process teardown only. Destroying a view just detaches.
    static void waitForDone();
    struct DrainOnExit { ~DrainOnExit() { waitForDone(); } };
private:
    struct State;
    std::shared_ptr<State> state;
};
