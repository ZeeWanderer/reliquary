#include "shelf.h"
#include "desktopinstance.h"
#include "readerlaunch.h"
#include <QDir>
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
    const bool reader = readerLauncher || managed || explicitReader ||
        (!path.isEmpty() && QFileInfo(path).isFile());
    app.setApplicationDisplayName(reader ? "Library Reader" : "Library");
    app.setDesktopFileName(reader ? "library-reader" : "library");

    DesktopInstance instance;
    if (reader) {
        QVariantMap properties;
        if (managed) {
            const auto book = QJsonDocument::fromJson(args.last().toUtf8()).object();
            for (auto key : {"path","fileId","bookTitle","author","libraryRoot","libraryId"})
                properties.insert(key,book.value(key).toString());
            if (properties["libraryRoot"].toString().isEmpty() || properties["fileId"].toString().isEmpty()
                || properties["libraryId"].toString().isEmpty() || !QFileInfo(properties["path"].toString()).isAbsolute())
                return 2;
        } else {
            if (args.size() > (explicitReader ? 2 : 1) || (path.isEmpty() && !input.isEmpty())) {
                qWarning("Usage: library-reader [local ebook]");
                return 2;
            }
            if (!path.isEmpty()) properties.insert("path",QFileInfo(path).absoluteFilePath());
        }
        if (properties.contains("path")) {
            const auto start = instance.start(properties.value("path").toString());
            if (start != DesktopInstance::Start::Primary)
                return start == DesktopInstance::Start::Forwarded ? 0 : 1;
        } else {
            properties.insert("instance",QVariant::fromValue(&instance));
        }
        app.setWindowIcon(QIcon(":/resources/icons/library-reader.svg"));
        reliquary::primeSettings();
        QQmlApplicationEngine engine;
        const auto open = [&](const QVariantMap &book) {
            const auto path = book.value("path").toString();
            engine.setInitialProperties(book);
            const auto count = engine.rootObjects().size();
            engine.loadFromModule("Library.App",path.isEmpty() ? QString("ReaderStart") : readerWindowFor(path));
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(count));
            if (window) {
                instance.attach(window);
                if (managed) ReaderSessions::attach(window);
            }
            return window;
        };
        auto *window = open(properties);
        if (!window) return 1;
        if (!properties.contains("path")) {
            QObject::connect(&instance,&DesktopInstance::selectionResolved,window,[&,window](const QString &file) {
                if (!file.isEmpty() && !open({{"path",file}})) app.exit(1);
                window->close();
                window->deleteLater();
            });
        }
        return app.exec();
    }

    const auto directory = path.isEmpty() ? QString{} : QDir(path).absolutePath();
    const auto start = instance.start({},directory);
    if (start != DesktopInstance::Start::Primary)
        return start == DesktopInstance::Start::Forwarded ? 0 : 1;
    app.setQuitOnLastWindowClosed(false);
    Covers::DrainOnExit drainCovers;
    auto *covers = new Covers;
    Shelf shelf(covers);
    // A startup with an explicit folder can overlap the preference read.
    // A delayed preference snapshot must never replace a deliberate open.
    if (!directory.isEmpty()) shelf.open(QUrl::fromLocalFile(directory));
    reliquary::primeSettings();
    if (directory.isEmpty()) {
        reliquary::settingsReady(&shelf,[&shelf] {
            const auto root = reliquary::Settings().value("lastLibrary").toString();
            if (!root.isEmpty() && !shelf.busy() && shelf.root().isEmpty())
                shelf.open(QUrl::fromLocalFile(root));
        });
    }
    ReaderSessions sessions(&shelf);
    QQmlApplicationEngine engine;
    installShelfImages(engine, covers);
    engine.setInitialProperties({{"shelf",QVariant::fromValue(&shelf)},
                                 {"sessions",QVariant::fromValue(&sessions)}});
    engine.loadFromModule("Library.App", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    instance.attach(qobject_cast<QQuickWindow *>(engine.rootObjects().first()),&shelf);
    return app.exec();
}
