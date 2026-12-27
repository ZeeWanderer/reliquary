module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <QVariant>

module refspec.tools;

namespace refspec {
namespace {
struct Editor {
    QString command, title, icon;
    QString project, create, reuse;

    QStringList modes() const
    {
        QStringList result{"Default"};
        if (!create.isEmpty()) result<<"New window";
        if (!reuse.isEmpty()) result<<"Reuse window";
        return result;
    }
};

// Discovery, menu targets and the launch flags share the same capabilities.
const Editor known[] = {
    {"kate","Kate","org.kde.kate","","--new"},
    {"code","Visual Studio Code","visual-studio-code",".code-workspace","--new-window","--reuse-window"},
    {"codium","VSCodium","vscodium",".code-workspace","--new-window","--reuse-window"},
    {"zed","Zed","dev.zed.Zed","","--new","--reuse"},
    {"subl","Sublime Text","sublime-text",".sublime-project"},
    {"idea","IntelliJ IDEA","idea"},
    {"kdevelop","KDevelop","org.kde.kdevelop",".kdev4"},
    {"emacs","Emacs","emacs"},
    {"gedit","Gedit","org.gnome.gedit"},
    {"code-insiders","Visual Studio Code - Insiders","code-insiders",".code-workspace","--new-window","--reuse-window"},
    {"cursor","Cursor","cursor",".code-workspace","--new-window","--reuse-window"}
};

struct Preset {
    QString name, program, arguments;
};
const Preset terminals[] = {
    {"Konsole","konsole","--workdir {repo}"},
    {"Kitty","kitty","--directory {repo}"},
    {"Alacritty","alacritty","--working-directory {repo}"},
    {"WezTerm","wezterm","start --cwd {repo}"},
    {"XTerm","xterm",""}
};

QString selectedEditor(const QString &preferred)
{
    return preferred.isEmpty() ? editors().value(0) : preferred;
}

Editor editor(const QString &program)
{
    const auto name=QFileInfo(program).fileName();
    for (const auto &item : known)
        if (name==item.command) return item;
    return {name,name,name};
}

#ifdef Q_OS_LINUX
void desktopEntry(Editor &item)
{
    for (const auto &id : {item.icon,item.command}) {
        const auto file=QStandardPaths::locate(QStandardPaths::ApplicationsLocation,id+".desktop");
        if (file.isEmpty()) continue;
        QFile entry(file);
        if (!entry.open(QIODevice::ReadOnly)) continue;
        bool main=false;
        for (const auto &line : QString::fromUtf8(entry.read(65536)).split('\n')) {
            if (line.startsWith('[')) main=line.trimmed()=="[Desktop Entry]";
            if (!main) continue;
            if (line.startsWith("Name=")) item.title=line.mid(5).trimmed();
            if (line.startsWith("Icon=")) item.icon=line.mid(5).trimmed();
        }
        break;
    }
}
#endif
}

QStringList editors()
{
    QStringList result;
    for (const auto &item : known)
        if (!QStandardPaths::findExecutable(item.command).isEmpty()) result<<item.command;
#ifdef Q_OS_MACOS
    // Finder does not load shell aliases or the optional command links.
    // Prefer PATH, then use the editor's own launcher inside the bundle.
    for (const auto *relative : {"Visual Studio Code.app/Contents/Resources/app/bin/code",
                                 "Visual Studio Code - Insiders.app/Contents/Resources/app/bin/code-insiders",
                                 "VSCodium.app/Contents/Resources/app/bin/codium",
                                 "Cursor.app/Contents/Resources/app/bin/cursor",
                                 "Sublime Text.app/Contents/SharedSupport/bin/subl"}) {
        const auto command=QStandardPaths::locate(QStandardPaths::ApplicationsLocation,relative);
        const QFileInfo file(command);
        if (!command.isEmpty() && file.isExecutable() && !result.contains(file.fileName())) result<<command;
    }
#endif
    return result;
}

QVariantList editorMenu(const QString &preferred,const QString &root)
{
    auto tools=editors();
    if (!preferred.isEmpty()) tools.prepend(preferred);
    QStringList patterns;
    for (const auto &item : known)
        if (!item.project.isEmpty()) patterns<<("*"+item.project);
    patterns.removeDuplicates();
    const auto projects=QDir(root).entryList(patterns,QDir::Files|QDir::NoSymLinks,QDir::Name);
    QVariantList result;
    QSet<QString> seen;
    for (const auto &tool : tools) {
        const auto path=QStandardPaths::findExecutable(tool);
        const auto unique=path.isEmpty()?tool:QFileInfo(path).canonicalFilePath();
        if (seen.contains(unique)) continue;
        seen.insert(unique);
        auto item=editor(tool);
#ifdef Q_OS_LINUX
        desktopEntry(item);
#endif
        QStringList targets;
        if (!item.project.isEmpty()) {
            for (const auto &project : projects) {
                if (!project.endsWith(item.project)) continue;
                targets<<project;
                if (targets.size()==12) break;
            }
        }
        result<<QVariantMap{{"name",item.title},{"icon",item.icon},{"program",tool},{"missing",path.isEmpty()},
                            {"modes",item.modes()},{"projects",targets}};
    }
    return result;
}

QString editorProgram(const QString &preferred)
{
    return QStandardPaths::findExecutable(selectedEditor(preferred));
}

QStringList editorModes(const QString &program)
{
    return editor(selectedEditor(program)).modes();
}

QStringList editorArguments(const QString &program,const QString &mode,const QString &path)
{
    const auto item=editor(program);
    if (mode=="New window" && !item.create.isEmpty()) return {item.create,path};
    if (mode=="Reuse window" && !item.reuse.isEmpty()) return {item.reuse,path};
    return {path};
}

QVariantList terminalPresets()
{
    QVariantList result;
    for (const auto &preset : terminals)
        result<<QVariantMap{{"name",preset.name},{"program",preset.program},{"arguments",preset.arguments}};
    return result;
}

Terminal terminal(const QString &program,const QString &arguments)
{
    if (!program.isEmpty()) return {QStandardPaths::findExecutable(program),arguments};
    // An automatic choice owns its arguments, even if an older preference
    // or a repository override left arguments from another program.
    for (const auto &preset : terminals) {
        const auto found=QStandardPaths::findExecutable(preset.program);
        if (!found.isEmpty()) return {found,preset.arguments};
    }
#ifdef Q_OS_MACOS
    return {"/usr/bin/open","-a Terminal {repo}"};
#else
    return {};
#endif
}
}
