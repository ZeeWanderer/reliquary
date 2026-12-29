#include "pagereader.h"
#include <stdexcept>
import refspec.git;
import refspec.requests;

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

void PageReader::load(int side,qint64 offset,int radius,bool preserve)
{
    pending.request_stop();
    pending=std::stop_source{};
    const auto token=pending.get_token();
    if (!refspec::request(this,"refspec.page",refspec::jobs::Priority::Visible,
        [input=current,side,offset,radius,token]() -> refspec::PageWindow {
            try { return refspec::readPage(input,side,offset,radius,token); }
            catch (const std::exception &e) { return {.view={{"error",QString::fromUtf8(e.what())}}}; }
        },[this,token,preserve](const refspec::PageWindow &result) {
            if (token.stop_requested()) return;
            if (result.view.contains("error")) emit failed(result.view["error"].toString());
            else {
                byteOffsets=result.byteOffsets;
                emit loaded(result.view,preserve);
            }
        },{},pending)) emit failed("Reader unavailable. Try again.");
}
