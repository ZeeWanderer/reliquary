#include "pagereader.h"
#include <QTextBlock>
#include <QTextDocument>
#include <stdexcept>
import refspec.git;
import refspec.requests;

namespace {
// The document stays plain text for exact selection and cursor positions.
// The worker supplies formatting spans for only the resident lines.
class PagePainter final : public QSyntaxHighlighter {
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;
    QList<QList<refspec::PageInk>> ink;
    bool diff=false;
    void highlightBlock(const QString &line) override
    {
        QTextCharFormat base;
        if (diff) {
            if (line.startsWith("@@")) {
                base.setForeground(QColor("#92c2ea")); base.setBackground(QColor("#203342"));
            } else if (line.startsWith('+')) {
                base.setForeground(QColor("#c9efda")); base.setBackground(QColor("#18382e"));
            } else if (line.startsWith('-')) {
                base.setForeground(QColor("#ffcdc6")); base.setBackground(QColor("#402629"));
            }
            if (!base.isEmpty()) setFormat(0,line.size(),base);
        }
        const int block=currentBlock().blockNumber();
        if (block<0 || block>=ink.size()) return;
        for (const auto &span : ink.at(block)) {
            auto format=base;
            format.setForeground(QColor::fromRgb(span.color));
            setFormat(span.start,span.length,format);
        }
    }
};
}

void PageReader::attach(QQuickTextDocument *document,bool marks)
{
    auto *doc=document->textDocument();
    if (!painter) painter=new PagePainter(this);
    painter->setDocument(doc);
    auto opt=doc->defaultTextOption();
    opt.setFlags(opt.flags().setFlag(QTextOption::ShowTabsAndSpaces,marks));
    doc->setDefaultTextOption(opt);
    painter->rehighlight();
}

void PageReader::setMedia(const QVariantMap &value)
{
    if (current==value) return;
    pending.request_stop();
    current=value;
    emit mediaChanged();
}

int PageReader::byteOffset(int block,int position) const
{
    if (block<0 || block>=byteOffsets.size()) return 0;
    return byteOffsets.at(block).value(position,position);
}

void PageReader::load(int side,qint64 offset,int radius,bool preserve,qint64 line,bool old,
                      const QString &path,const QVariantMap &options)
{
    pending.request_stop();
    if (!painter) painter=new PagePainter(this);
    pending=std::stop_source{};
    const auto token=pending.get_token();
    if (!refspec::request(this,"refspec.page",refspec::jobs::Priority::Visible,
        [input=current,side,offset,radius,line,old,path,prefs=refspec::Preferences(options),token]() -> refspec::PageWindow {
            try { return refspec::readPage(input,side,offset,radius,line,old,path,prefs,token); }
            catch (const std::exception &e) { return {.view={{"error",QString::fromUtf8(e.what())}}}; }
        },[this,token,preserve](const refspec::PageWindow &result) {
            if (token.stop_requested()) return;
            if (result.view.contains("error")) emit failed(result.view["error"].toString());
            else {
                auto *style=static_cast<PagePainter *>(painter.data());
                style->ink=result.ink;
                style->diff=current.value("diff").toBool();
                byteOffsets=result.byteOffsets;
                emit loaded(result.view,preserve);
            }
        },{},pending)) emit failed("Reader unavailable. Try again.");
}
