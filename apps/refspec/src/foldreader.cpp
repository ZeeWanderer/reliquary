#include "foldreader.h"
#include <stdexcept>
#include <stop_token>
import refspec.git;
import refspec.requests;

struct FoldReader::State {
    refspec::Patch patch;
    refspec::FoldState shown;
    std::stop_source pending;
    bool loading=false;
};

FoldReader::FoldReader(QObject *parent) : QObject(parent),d(std::make_unique<State>()) {}
FoldReader::~FoldReader() { d->pending.request_stop(); }

QVariant FoldReader::input() const { return QVariant::fromValue(d->patch); }
void FoldReader::setInput(const QVariant &value)
{
    d->pending.request_stop();
    auto patch=value.value<refspec::Patch>();
    // Only a restyle shares this immutable index. A fresh comparison may
    // have identical hunk coordinates and entirely different contents.
    const bool restyle=expanded() && d->patch.gaps.isSharedWith(patch.gaps);
    d->patch=std::move(patch);
    if (!restyle) d->shown={};
    if (d->loading) { d->loading=false; emit busyChanged(); }
    emit inputChanged();
    if (restyle) emit restyleRequested();
    else emit changed();
}
QVariantList FoldReader::lines() const { return d->shown.lines.isEmpty() ? d->patch.rows : d->shown.lines; }
QVariantList FoldReader::split() const { return d->shown.split.isEmpty() ? d->patch.split : d->shown.split; }
QVariantMap FoldReader::unifiedLayout() const { return d->shown.lines.isEmpty() ? d->patch.unifiedLayout : d->shown.unifiedLayout; }
QVariantMap FoldReader::splitLayout() const { return d->shown.lines.isEmpty() ? d->patch.splitLayout : d->shown.splitLayout; }
bool FoldReader::expanded() const { return !d->shown.open.isEmpty(); }
bool FoldReader::busy() const { return d->loading; }

int FoldReader::position(int ordinal,int pair,bool paired) const
{
    const auto &state=d->shown;
    if (ordinal<0) return (paired ? state.extraPairs : state.extraOrdinals).value(ordinal,-1);
    const int index=paired ? pair : ordinal;
    if (state.lines.isEmpty()) return index;
    return (paired ? state.pairs : state.ordinals).value(index,-1);
}

void FoldReader::reveal(int id,const QString &direction,const QVariantMap &options)
{
    if (busy() || d->patch.gaps.isEmpty()) return;
    d->pending=std::stop_source{};
    const auto token=d->pending.get_token();
    d->loading=true;
    emit busyChanged();
    struct Result { refspec::FoldState state; QString error; };
    if (!refspec::request(this,"refspec.context",refspec::jobs::Priority::Visible,
        [patch=d->patch,state=refspec::FoldState{d->shown.open,d->shown.base},
         id,direction,prefs=refspec::Preferences(options),token]() mutable -> Result {
            try { return {refspec::revealContext(patch,std::move(state),id,direction,prefs,token)}; }
            catch (const std::exception &e) { return {{},QString::fromUtf8(e.what())}; }
        },[this,token,id](Result result) {
            if (token.stop_requested()) return;
            if (!result.error.isEmpty()) emit failed(id,result.error);
            else {
                emit replacing(id);
                d->shown=std::move(result.state);
                emit changed();
                emit replaced();
            }
            d->loading=false;
            emit busyChanged();
        },{},d->pending)) {
        d->loading=false;
        emit busyChanged();
        emit failed(id,"Reader unavailable. Try again.");
    }
}
