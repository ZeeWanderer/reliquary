#include "shelf.h"
#include "desktopinstance.h"
#include "readerlaunch.h"
#include "reader.h"
#include <QDir>
#include <optional>
#include <stop_token>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickAsyncImageProvider>
#include <QQuickWindow>

import reliquary.application;
import reliquary.jobs;
import reliquary.settings;
import reliquary.mcp_entry;
import library.shelfimages;
import library.rendering;

int main(int argc, char **argv)
{
    if (argc == 3 && QByteArrayView(argv[1]) == "--refresh-instructions") {
        QCoreApplication app(argc, argv);
        try {
            Catalog(app.arguments().at(2),Catalog::Access::ReadOnly).refreshInstructions();
            return 0;
        } catch (const std::exception &e) {
            qCritical("%s",e.what());
            return 1;
        }
    }
    if (argc > 1 && QByteArrayView(argv[1]) == "--mcp")
        return reliquary::mcp::forward(argv, 1, LIBRARY_MCP);
    // Inspect argv[0] before Qt resolves the executable symlink.
    const bool readerLauncher = QFileInfo(QString::fromLocal8Bit(argv[0])).fileName() == "library-reader";
    auto app = reliquary::desktopApplication(argc, argv);
    app.setOrganizationName("library");
    app.setApplicationName("library");
    reliquary::jobs::DrainOnExit drain;
    reliquary::startSettings();
    const auto args = app.arguments().mid(1);
    const bool managed = args.size() == 2 && args.first() == "--managed-reader";
    const bool explicitReader = args.value(0) == "--reader";
    const auto input = args.value(explicitReader ? 1 : 0);
    const QString path = input.startsWith("file:") ? QUrl(input).toLocalFile() : input;
    const bool reader = readerLauncher || managed || explicitReader;
    QVariantMap properties;
    if (managed) {
        const auto book = QJsonDocument::fromJson(args.last().toUtf8()).object();
        for (auto key : {"path","fileId","bookTitle","author","libraryRoot","libraryId"})
            properties.insert(key,book.value(key).toString());
        if (properties["libraryRoot"].toString().isEmpty() || properties["fileId"].toString().isEmpty()
            || properties["libraryId"].toString().isEmpty() || !QFileInfo(properties["path"].toString()).isAbsolute())
            return 2;
    } else if (args.size() > (explicitReader ? 2 : 1) || (path.isEmpty() && !input.isEmpty())) {
        qWarning("Usage: library [folder | ebook] or library-reader [local ebook]");
        return 2;
    }

    DesktopInstance instance;
    const auto file=managed ? properties.value("path").toString() : path;
    const bool picker=reader && file.isEmpty();
    auto claim=picker ? DesktopInstance::Claim{} : instance.prepare();
    if (!picker && !claim) return 1;
    using Start=DesktopInstance::Start;
    struct Route { Start status; bool reader; QString path; };
    auto route=[reader,file,claim](std::stop_token) -> Route {
        if (!claim) return {Start::Primary,true,{}};
        const bool book=reader || (!file.isEmpty() && QFileInfo(file).isFile());
        const auto absolute=file.isEmpty() ? QString{} : QFileInfo(file).absoluteFilePath();
        return {claim(book ? absolute : QString{},book ? QString{} : absolute),book,absolute};
    };

    Covers::DrainOnExit drainCovers;
    std::optional<Shelf> model;
    std::optional<ReaderSessions> readers;
    QQmlApplicationEngine engine;
    return reliquary::jobs::launch(std::move(route),[&](Route result) {
        if (result.status!=Start::Primary) return app.exit(result.status==Start::Forwarded ? 0 : 1);
        app.setApplicationDisplayName(result.reader ? "Library Reader" : "Library");
        app.setDesktopFileName(result.reader ? "library-reader" : "library");
        if (result.reader) {
            if (picker) properties.insert("instance",QVariant::fromValue(&instance));
            else properties.insert("path",result.path);
            app.setWindowIcon(QIcon(":/resources/icons/library-reader.svg"));
            reliquary::adoptReadySettings();
            const auto open = [&](const QVariantMap &book) {
                const auto path = book.value("path").toString();
                engine.setInitialProperties(book);
                const auto count = engine.rootObjects().size();
                engine.loadFromModule("Library.App",path.isEmpty() ? QString("ReaderStart") : readerWindowFor(path));
                auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(count));
                if (window) {
                    instance.attach(window);
                    if (!path.isEmpty()) {
                        reliquary::watchClose(window);
                        if (auto *reader=window->findChild<ReaderDocument *>())
                            QObject::connect(reader,&ReaderDocument::saveFailed,window,&reliquary::recoverClose);
                    }
                    if (managed) ReaderSessions::attach(window);
                }
                return window;
            };
            auto *window = open(properties);
            if (!window) return app.exit(1);
            if (!properties.contains("path")) {
                QObject::connect(&instance,&DesktopInstance::selectionResolved,window,[&app,open,window](const QString &file) {
                    if (!file.isEmpty() && !open({{"path",file}})) app.exit(1);
                    window->close();
                    window->deleteLater();
                });
            }
            return;
        }

        app.setQuitOnLastWindowClosed(false);
        auto *covers = new Covers;
        auto &shelf=model.emplace(covers);
        if (!result.path.isEmpty()) shelf.open(QUrl::fromLocalFile(result.path));
        else reliquary::settingsReady(&shelf,[&shelf] {
            const auto root = reliquary::Settings().value("lastLibrary").toString();
            if (!root.isEmpty() && !shelf.busy() && shelf.root().isEmpty())
                shelf.open(QUrl::fromLocalFile(root));
        });
        auto &sessions=readers.emplace(&shelf);
        installShelfImages(engine, covers);
        engine.setInitialProperties({{"shelf",QVariant::fromValue(&shelf)},
                                     {"sessions",QVariant::fromValue(&sessions)}});
        engine.loadFromModule("Library.App", "Main");
        if (engine.rootObjects().isEmpty()) return app.exit(1);
        auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        instance.attach(window,&shelf);
        reliquary::watchClose(window);
        QObject::connect(&shelf,&Shelf::problem,window,&reliquary::recoverClose);
    });
}
