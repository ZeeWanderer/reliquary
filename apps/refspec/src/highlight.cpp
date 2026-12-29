module;
#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/State>
#include <KSyntaxHighlighting/Theme>
#include <QCache>
#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLoggingCategory>
#include <QSet>
#include <QStandardPaths>
#include <QVariant>
#include <algorithm>
#include <stdexcept>
#include <stop_token>

module refspec.git;
import :command_p;

namespace refspec {
namespace {
namespace K = KSyntaxHighlighting;
Q_LOGGING_CATEGORY(lexerLog,"refspec.syntax",QtWarningMsg)

struct Span {
    int start;
    K::Format format;
};

struct Line {
    QString text;
    QList<Span> spans;
};
using Lines = QHash<int,Line>;

struct Checkpoint {
    int end;
    K::State state;
};

struct Document {
    QByteArray source;
    QList<Checkpoint> checkpoints;
    Lines shown;

    QByteArrayView line(int i) const
    {
        const auto begin = i ? checkpoints.at(i-1).end+1 : 0;
        return QByteArrayView(source).sliced(begin,checkpoints.at(i).end-begin);
    }
};

class Lexer final : public K::AbstractHighlighter {
public:
    K::State parse(const QString &text,const K::State &state,Line *output)
    {
        line = output;
        if (line) line->text = text;
        return highlightLine(text,state);
    }

private:
    Line *line = nullptr;
    void applyFormat(int offset,int length,const K::Format &format) override
    {
        if (line && length>0) line->spans.append({offset,format});
    }
};

// Check only add-on directories, on demand. A replacement can preserve both
// file size and modification time, so also compare inode and change time.
QMap<QString,QByteArray> extensions()
{
    QMap<QString,QByteArray> files;
    for (const auto &sub : {"syntax","themes"}) {
        const auto dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation,
            QString("org.kde.syntax-highlighting/")+sub,QStandardPaths::LocateDirectory);
        for (const auto &dir : dirs) {
            for (const auto &name : QDir(dir).entryList({"*.xml","*.theme"},QDir::Files)) {
                try {
                    files.insert(dir+"/"+name,stamp(dir,QFile::encodeName(name)));
                } catch (const std::exception &) {
                    // An unreadable optional definition must not block a diff.
                }
            }
        }
    }
    return files;
}

struct Syntax {
    QMap<QString,QByteArray> installed = extensions();
    K::Repository repository;
    QCache<QString,Document> cache{8*1024*1024};

    Lines highlight(const QByteArray &bytes,const QString &path,bool left,const QVariantList &rows,
                    const K::Definition &definition,const K::Theme &theme,std::stop_token stop)
    {
        if (bytes.isEmpty() || bytes.size()>1024*1024 ||
            !bytes.isValidUtf8() || !definition.isValid() || !theme.isValid()) return {};
        QSet<int> wanted;
        int last = 0;
        for (const auto &row : rows) {
            const int n = row.toMap().value(left ? "left" : "right").toInt();
            if (n>0 && n<=80000) {
                wanted.insert(n-1);
                last = qMax(last,n);
            }
        }
        if (!last) return {};
        const auto key = (left ? "L" : "R")+definition.name()+QChar(0)+path;
        const auto *prior = cache.object(key);
        if (prior && prior->source==bytes && std::ranges::all_of(wanted,[&](int i){return prior->shown.contains(i);})) {
            qCDebug(lexerLog) << "parsed" << 0 << "reused" << last;
            return prior->shown;
        }
        Lexer lexer;
        lexer.setDefinition(definition);
        lexer.setTheme(theme);
        Document doc{bytes};
        doc.checkpoints.reserve(last);
        int cost = bytes.size()+last*(sizeof(Checkpoint)+8), parsed = 0;
        QElapsedTimer timer;
        timer.start();
        K::State state;
        for (int offset=0;offset<bytes.size() && doc.checkpoints.size()<last;) {
            if (stop.stop_requested()) return {};
            if (timer.hasExpired(1500)) break;
            auto end = bytes.indexOf('\n',offset);
            if (end<0) end = bytes.size();
            if (end-offset>65536) break;
            const auto text = QByteArrayView(bytes).sliced(offset,end-offset);
            offset = end+1;
            const int i = doc.checkpoints.size();
            const bool visible = wanted.contains(i);
            // The same text can be inside a comment on one side and code on
            // the other. Reuse requires both text and incoming lexer state.
            if (prior && i<prior->checkpoints.size() && (!i || prior->checkpoints.at(i-1).state==state) &&
                prior->line(i)==text && (!visible || prior->shown.contains(i))) {
                state = prior->checkpoints.at(i).state;
                if (visible) doc.shown.insert(i,prior->shown.value(i));
            } else {
                state = lexer.parse(QString::fromUtf8(text),state,visible ? &doc.shown[i] : nullptr);
                ++parsed;
            }
            doc.checkpoints.append({int(end),state});
            if (!visible) continue;
            const auto &line = doc.shown.constFind(i).value();
            cost += sizeof(Line)+64+line.text.size()*2+line.spans.capacity()*sizeof(Span);
            if (cost>cache.maxCost()) break;
        }
        qCDebug(lexerLog) << "parsed" << parsed << "reused" << doc.checkpoints.size()-parsed;
        const auto result = doc.shown;
        if (parsed && cost<=cache.maxCost()) cache.insert(key,new Document(std::move(doc)),cost);
        return result;
    }
};

// The history and workspace readers each use one expiring worker. Do not pass
// the QObject or KDE's lazily loaded definitions between threads.
Syntax &syntax()
{
    thread_local Syntax syntax;
    const auto current = extensions();
    if (syntax.installed!=current) {
        syntax.cache.clear();
        syntax.repository.reload();
        syntax.installed = current;
    }
    return syntax;
}

QString render(const QString &source, const Line &line, const K::Theme &theme, int first, int last, bool left, bool marks)
{
    const bool colored = line.text==source ||
        (line.text.endsWith('\r') && source.endsWith(QChar(0x240d)) && QStringView(line.text).chopped(1)==QStringView(source).chopped(1));
    QString result;
    int position=0, run=0;
    QString color;
    while (position<source.size()) {
        int end = source.size();
        if (colored) {
            while (run<line.spans.size() && line.spans.at(run).start<=position) {
                const auto &format = line.spans.at(run++).format;
                color = format.isValid() && format.hasTextColor(theme) ? format.textColor(theme).name() : QString{};
                if (color=="#5c6370") color="#97a1b0";
            }
            if (run<line.spans.size()) end = line.spans.at(run).start;
        }
        if (position<first) end=qMin(first,end);
        else if (position<last) end=qMin(last,end);
        auto segment = source.mid(position,end-position).toHtmlEscaped();
        if (marks) segment.replace(' ',QChar(0xb7)).replace('\t',"→   ");
        else segment.replace('\t',"    ");
        segment.replace(' ',QChar(0xa0));
        if (position>=first && position<last)
            result+=QString("<span style=\"color:#ffffff;background-color:%1\">").arg(left ? "#813e43" : "#286149")+segment+"</span>";
        else if (!color.isEmpty()) result+="<font color=\""+color+"\">"+segment+"</font>";
        else result+=segment;
        position=end;
    }
    return result;
}
}

QVariantMap syntaxOptions()
{
    auto &repository = syntax().repository;
    QStringList themes, languages;
    for (const auto &theme : repository.themes()) themes << theme.name();
    for (const auto &definition : repository.definitions())
        if (!definition.isHidden()) languages << definition.name();
    themes.sort(Qt::CaseInsensitive);
    languages.sort(Qt::CaseInsensitive);
    return {{"themes",themes},{"languages",languages}};
}

// Build the navigation indexes and change-map runs on the reader thread.
// The view can switch columns and wrapping without walking every line.
namespace {
struct Layout {
    QVariantList hunks, blocks, removed, added;
    bool changing=false;
    int start[2]={-1,-1};

    void append(int i,const QString &left,const QString &right) {
        if (left=="@") hunks.append(i);
        const bool delta=left=="-" || right=="+";
        if (delta && !changing) blocks.append(i);
        changing=delta;
        for (int side=0;side<2;++side) {
            if (side ? right=="+" : left=="-") {
                if (start[side]<0) start[side]=i;
            } else if (start[side]>=0) {
                auto &runs=side ? added : removed;
                runs<<start[side]<<i;
                start[side]=-1;
            }
        }
    }

    QVariantMap finish(int size,int columns) {
        append(size,{},{});
        return {{"hunks",hunks},{"blocks",blocks},{"columns",columns},{"removed",removed},{"added",added}};
    }
};
}

bool Patch::restyle(const Preferences &prefs,std::stop_token stop)
{
    if (rows.isEmpty() || source.before.isEmpty() || source.options!=prefs.diff ||
        (prefs.colors && !source.context)) return false;
    const auto cached=source;
    decorate(*this,cached.left,cached.right,cached.before,cached.after,prefs,stop);
    source.context=cached.context;
    return true;
}

void decorate(Patch &patch, const QByteArray &left, const QByteArray &right,
              const QString &before, const QString &after, const Preferences &prefs, std::stop_token stop)
{
    if (patch.rows.isEmpty()) return;
    patch.source={left,right,before,after,prefs.diff,prefs.colors};
    patch.split.clear();
    patch.split.reserve(patch.rows.size());
    Layout unified,split;
    int columns=0;
    Lines old, now;
    K::Theme theme;
    if (prefs.colors && (!left.isEmpty() || !right.isEmpty())) {
        auto &engine = syntax();
        auto &repo = engine.repository;
        theme = repo.theme(prefs.theme);
        if (!theme.isValid()) theme = repo.defaultTheme(K::Repository::DarkTheme);
        auto side = [&](const QByteArray &data,const QString &path,bool previous) {
            if (data.isEmpty()) return Lines{};
            const auto def = prefs.syntax.isEmpty() ? repo.definitionForFileName(path) : repo.definitionForName(prefs.syntax);
            return engine.highlight(data,path,previous,patch.rows,def,theme,stop);
        };
        old = side(left,before,true);
        now = side(right,after,false);
    }
    auto &rows = patch.rows;
    int hunk = -1;
    auto sign = [&](int i){ return rows.value(i).toMap().value("sign").toString(); };
    auto pair = [&](int a,int b) {
        split.append(int(patch.split.size()),sign(a),sign(b));
        const auto previous = rows.value(a).toMap().value("line").toString();
        const auto current = rows.value(b).toMap().value("line").toString();
        int prefix=0, suffix=0;
        if (a>=0 && b>=0 && a!=b) {
            const int count = qMin(previous.size(),current.size());
            while (prefix<count && previous[prefix]==current[prefix]) ++prefix;
            while (suffix<count-prefix && previous[previous.size()-1-suffix]==current[current.size()-1-suffix]) ++suffix;
            if (prefix>0 && previous[prefix-1].isHighSurrogate()) --prefix;
            if (suffix>0 && previous[previous.size()-suffix].isLowSurrogate()) --suffix;
        }
        QVariantMap halves;
        for (bool leftSide : {true,false}) {
            const int index = leftSide ? a : b;
            if (index<0) continue;
            auto row = rows[index].toMap();
            const auto &lines = leftSide ? old : now;
            const int number = row.value(leftSide ? "left" : "right").toInt();
            const auto text = row.value("line").toString();
            if (a!=b || leftSide)
                columns=qMax(columns,int(text.size()+text.count('\t')*(prefs.tabWidth-1)));
            const auto rich = render(text,lines.value(number-1),theme,prefix,(prefix || suffix) ? text.size()-suffix : 0,leftSide,prefs.marks);
            row.insert("rich",rich);
            // Display-only context already carries its source identity.
            if (!row.contains("contextId")) {
                row.insert("ordinal",index);
                row.insert("hunk",qMax(0,hunk));
            }
            row.insert("pair",int(patch.split.size()));
            rows[index] = row;
            halves.insert(leftSide ? "before" : "after",row);
        }
        patch.split << halves;
    };
    for (int i=0;i<rows.size();++i) {
        const auto mark=sign(i);
        unified.append(i,mark,mark);
    }
    for (int i=0;i<rows.size();) {
        if (stop.stop_requested()) throw std::runtime_error("Read cancelled.");
        if (sign(i)=="-" || sign(i)=="+") {
            const int first = i;
            while (sign(i)=="-") ++i;
            const int second = i;
            while (sign(i)=="+") ++i;
            for (int j=0;j<qMax(second-first,i-second);++j)
                pair(first+j<second ? first+j : -1,second+j<i ? second+j : -1);
        } else {
            if (sign(i)=="@") ++hunk;
            pair(i,i);
            ++i;
        }
    }
    // A restyle can change the column count, but never the original hunks.
    // Keep their gap index and markers shared with the displayed comparison.
    patch.unifiedLayout.insert(unified.finish(int(rows.size()),columns));
    patch.splitLayout.insert(split.finish(int(patch.split.size()),columns));
    if (patch.gaps.isEmpty()) indexContext(patch);
}
}
