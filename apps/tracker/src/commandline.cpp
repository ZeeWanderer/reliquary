module;
#include <QCommandLineParser>
#include <QTemporaryDir>
#include <memory>
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QSettings>
module tracker.commandline;
import tracker.store;

namespace {
void samples(const QString &path)
{
    tracker::Store store(path);
    const QList<QStringList> rows{
        {"anime","The Glass Airship","Studio Aster","S2E4","active","S2E9"},
        {"novel","A Cartographer’s Winter","Mina Hart","128","active","132"},
        {"series","Night Ferry","2025","S1E7","active","S1E7"},
        {"manga","Postcards from Saturn","Yui Mori","36","active","41"},
        {"movie","The Amber Room","1997","","planned",""},
        {"novel","Somewhere Beyond the Orchard","Rowan Ames","52","on-hold",""},
        {"anime","Clockwork Coast","Studio Kite","S1E12","completed","S1E12"},
        {"series","The Weather House","2024","S3E2","active","S3E3"},
        {"manga","Lantern Street","Kei Arai","17","active",""},
        {"novel","The Indigo Map","Helena North","3.27","active",""},
        {"movie","Meridian","1989","","completed",""}
    };
    int n = 12;
    for (const auto &r : rows) {
        tracker::Card c{{"version",1},{"title",r[1]},{"kind",r[0]},{"progress",r[3]},
                        {"status",r[4]},{"latest",r[5]},{"updated",QString::number(100+n--)}};
        c[r[2].toInt() ? "year" : "author"] = r[2];
        if (r == rows.first()) {
            c["links"] = QJsonArray{"https://example.org/watch"};
            c["imdb"] = "tt0000000";
            c["notes"] = "The library episode is next. Watch the winter special after the second season.";
            c["year"] = "2025";
            c["parts"] = QJsonArray{
                tracker::Card{{"id","10001"},{"role","season"},{"name","The Glass Airship"},{"total",12},{"watched",12}},
                tracker::Card{{"id","10002"},{"role","extra"},{"name","Winter Special"},{"total",1},{"watched",0}},
                tracker::Card{{"id","10003"},{"role","season"},{"name","Return to Port"},{"total",12},{"watched",4},{"released",9}}};
            c["trackParts"] = true;
        }
        store.save(c);
    }
}
}

CommandLine::CommandLine(const QCoreApplication &app)
{
    addHelpOption();
    addOption({"root","Use this catalogue directory.","path"});
    addOption({"check","Read and validate an existing catalogue and exit."});
    addOption({"demo","Use disposable sample cards."});
    addOption({"capture","Save the window to a PNG and exit.","file"});
    addOption({"mcp","Serve this catalogue over MCP on standard input and output."});
    addOption({"read-only","Expose only read tools in MCP mode."});
    addPositionalArgument("directory","Existing catalogue for --mcp.","[directory]");
    process(app);
    const auto directories = positionalArguments();
    if (isSet("mcp")) {
        if (isSet("check") || isSet("capture") || isSet("demo") ||
            directories.size() + int(isSet("root")) > 1)
            tracker::fail("Usage: tracker --mcp [--read-only] [directory]");
    } else if (isSet("read-only") || !directories.isEmpty()) {
        tracker::fail("Use --mcp for a positional directory or --read-only.");
    }
}

QString CommandLine::catalogue()
{
    if (isSet("demo")) {
        demo = std::make_unique<QTemporaryDir>();
        if (!demo->isValid()) tracker::fail("Cannot create demo folder.");
        samples(demo->path());
        return demo->path();
    }
    if (isSet("root") && (isSet("mcp") || !value("root").isEmpty())) return value("root");
    if (!positionalArguments().isEmpty()) return positionalArguments().first();
    return QSettings().value("catalogue",QDir::homePath()+"/.tracker").toString();
}
