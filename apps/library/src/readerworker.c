// One process owns one document. Keep MuPDF's longjmp exception machinery
// entirely in C, away from C++ destructors and the Qt event loop.
#include "readerwire.h"
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char prose[] = "html { line-height: 1.42 } @page { margin: 0.75em 1.2em }";

static void reply(const void *data, size_t length, int width, int height)
{
    if (length > ReaderMaxBytes) exit(1);
    const struct ReaderReply header = {(uint32_t)length, width, height};
    if (fwrite(&header, sizeof header, 1, stdout) != 1 ||
        (length && fwrite(data, 1, length, stdout) != length))
        exit(1);
}

static void paint(fz_context *ctx, fz_document *doc, const struct ReaderRequest *r)
{
    fz_page *page = NULL;
    fz_pixmap *pix = NULL;
    fz_device *device = NULL;
    fz_var(device);
    fz_var(page);
    fz_var(pix);
    fz_try(ctx) {
        page = fz_load_page(ctx, doc, r->page - 1);
        const fz_rect bounds = fz_bound_page(ctx, page);
        if (fz_is_empty_rect(bounds) || fz_is_infinite_rect(bounds))
            fz_throw(ctx, FZ_ERROR_FORMAT, "invalid page bounds");
        float x = r->pixelWidth / (bounds.x1 - bounds.x0);
        float y = r->pixelHeight / (bounds.y1 - bounds.y0);
        if (r->command == ReaderDetail) {
            // A zoomed region gets its own bounded surface. Never allocate
            // a pixmap for the full page at the magnified size.
            float sx = x * ReaderUnit / r->w, sy = y * ReaderUnit / r->h;
            fz_matrix m = fz_make_matrix(sx, 0, 0, sy,
                -bounds.x0*sx - (float)r->x*r->pixelWidth/r->w,
                -bounds.y0*sy - (float)r->y*r->pixelHeight/r->h);
            pix = fz_new_pixmap(ctx, fz_device_rgb(ctx), r->pixelWidth, r->pixelHeight, NULL, 1);
            fz_clear_pixmap_with_value(ctx, pix, 255);
            device = fz_new_draw_device(ctx, fz_identity, pix);
            fz_run_page(ctx, page, device, m, NULL);
            fz_close_device(ctx, device);
        } else {
            // Fit the full page only. Detail dimensions already describe
            // the selected rectangle, which may have another aspect ratio.
            if (r->fixed) x = y = fminf(x,y);
            pix = fz_new_pixmap_from_page(ctx, page, fz_scale(x,y), fz_device_rgb(ctx), 1);
        }
        if (pix->n != 4 || pix->stride != pix->w * 4 ||
            pix->w > ReaderMaxSide || pix->h > ReaderMaxSide ||
            (size_t)pix->w * pix->h > ReaderMaxPixels)
            fz_throw(ctx, FZ_ERROR_LIMIT, "oversized raster");
        reply(pix->samples, (size_t)pix->stride * pix->h, pix->w, pix->h);
    }
    fz_always(ctx) {
        fz_drop_device(ctx, device);
        fz_drop_pixmap(ctx, pix);
        fz_drop_page(ctx, page);
    }
    fz_catch(ctx) {
        // An early preview may ask for the second leaf of a one-page book.
        fz_report_error(ctx);
        reply(NULL, 0, 0, 0);
    }
}

static int resolve(fz_context *ctx, fz_document *doc, const char *uri)
{
    int page;
    if (!uri || !*uri) return 0;
    fz_try(ctx) {
        fz_location loc = fz_resolve_link(ctx, doc, uri, NULL, NULL);
        page = fz_page_number_from_location(ctx, doc, loc) + 1;
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        return 0;
    }
    return page;
}

static void append_text(fz_context *ctx, fz_buffer *out, const void *str, size_t len)
{
    if (len > ReaderMaxBytes || fz_buffer_storage(ctx, out, NULL) + len + 4 > ReaderMaxBytes)
        fz_throw(ctx, FZ_ERROR_LIMIT, "reader index too large");
    fz_append_int32_be(ctx, out, (int)len);
    if (len) fz_append_data(ctx, out, str, len);
}

// Keep all hit regions in original page coordinates through crop, rotation
// and scaling. A line break has no geometry.
static void record(fz_context *ctx, fz_buffer *out, int value, fz_rect r, fz_rect bounds)
{
    if (fz_buffer_storage(ctx,out,NULL) >= 4*1024*1024)
        fz_throw(ctx, FZ_ERROR_LIMIT, "page data too large");
    if (fz_is_empty_rect(r)) r = fz_make_rect(bounds.x0,bounds.y0,bounds.x0,bounds.y0);
    float sx = ReaderUnit / (bounds.x1-bounds.x0);
    float sy = ReaderUnit / (bounds.y1-bounds.y0);
    fz_append_int32_be(ctx,out,value);
    fz_append_int32_be(ctx,out,(int)fminf(ReaderUnit,fmaxf(0,(r.x0-bounds.x0)*sx)));
    fz_append_int32_be(ctx,out,(int)fminf(ReaderUnit,fmaxf(0,(r.y0-bounds.y0)*sy)));
    fz_append_int32_be(ctx,out,(int)fminf(ReaderUnit,fmaxf(0,(r.x1-bounds.x0)*sx)));
    fz_append_int32_be(ctx,out,(int)fminf(ReaderUnit,fmaxf(0,(r.y1-bounds.y0)*sy)));
}

static void inspect_page(fz_context *ctx, fz_document *doc, const struct ReaderRequest *r, fz_buffer *out)
{
    fz_page *page = NULL;
    fz_stext_page *text = NULL;
    fz_link *links = NULL;
    fz_var(page);
    fz_var(text);
    fz_var(links);
    fz_clear_buffer(ctx,out);
    fz_try(ctx) {
        page = fz_load_page(ctx,doc,r->page-1);
        fz_rect bounds = fz_bound_page(ctx,page);
        if (fz_is_empty_rect(bounds) || fz_is_infinite_rect(bounds))
            fz_throw(ctx,FZ_ERROR_FORMAT,"invalid page");
        if (r->command == ReaderLinks) {
            links = fz_load_links(ctx,page);
            int budget = 4096;
            for (fz_link *link = links; link && budget--; link = link->next) {
                if (!link->uri || fz_is_external_link(ctx,link->uri)) continue;
                int target = resolve(ctx,doc,link->uri);
                if (target > 0) record(ctx,out,target,link->rect,bounds);
            }
        } else {
            fz_append_int32_be(ctx,out,fz_has_permission(ctx,doc,FZ_PERMISSION_COPY));
            text = fz_new_stext_page_from_page(ctx,page,NULL);
            for (fz_stext_block *block = text->first_block; block; block = block->next) {
                if (block->type != FZ_STEXT_BLOCK_TEXT) continue;
                for (fz_stext_line *line = block->u.t.first_line; line; line = line->next) {
                    for (fz_stext_char *ch = line->first_char; ch; ch = ch->next)
                        record(ctx,out,ch->c,fz_rect_from_quad(ch->quad),bounds);
                    record(ctx,out,'\n',fz_empty_rect,bounds);
                }
            }
        }
        unsigned char *data;
        size_t n = fz_buffer_storage(ctx,out,&data);
        reply(data,n,0,0);
    }
    fz_always(ctx) {
        fz_drop_link(ctx,links);
        fz_drop_stext_page(ctx,text);
        fz_drop_page(ctx,page);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        reply(NULL,0,0,0);
    }
}

static void labels(fz_context *ctx, fz_document *doc, int count, fz_buffer *out)
{
    // Read the PDF number tree only when present. Never decode pages to
    // discover labels, especially in an archive of scans.
    fz_try(ctx) {
        pdf_document *pdf = pdf_specifics(ctx,doc);
        if (pdf && pdf_dict_getp(ctx,pdf_trailer(ctx,pdf),"Root/PageLabels")) {
            for (int i=0; i<count; ++i) {
                char label[128] = {0}, number[32];
                pdf_page_label(ctx,pdf,i,label,sizeof label);
                snprintf(number,sizeof number,"%d",i+1);
                if (*label && strcmp(label,number)) {
                    fz_append_int32_be(ctx,out,i+1);
                    append_text(ctx,out,label,strlen(label));
                }
            }
        }
    }
    fz_catch(ctx) fz_report_error(ctx);
    fz_append_int32_be(ctx,out,0);
}

static void headings(fz_context *ctx, fz_document *doc, fz_buffer *out, fz_outline *entry,
                     int depth, int *remaining)
{
    if (depth > 16) return;
    for (; entry && *remaining > 0; entry = entry->next) {
        --*remaining;
        int page = resolve(ctx, doc, entry->uri);
        if (page > 0 && entry->title) {
            fz_append_int32_be(ctx, out, page);
            fz_append_int32_be(ctx, out, depth);
            append_text(ctx, out, entry->title, strlen(entry->title));
        }
        headings(ctx, doc, out, entry->down, depth + 1, remaining);
    }
}

static void outline(fz_context *ctx, fz_document *doc, fz_buffer *out)
{
    fz_outline *root = NULL;
    fz_var(root);
    fz_try(ctx)
        root = fz_load_outline(ctx, doc);
    fz_catch(ctx)
        fz_report_error(ctx); // An invalid contents list must not hide the text.
    int remaining = ReaderMaxHeadings;
    fz_try(ctx)
        headings(ctx, doc, out, root, 0, &remaining);
    fz_always(ctx)
        fz_drop_outline(ctx, root);
    fz_catch(ctx)
        fz_rethrow(ctx);
}

// Preserve the paragraph and line breaks used by saved text cursors and
// fallback headings. A damaged text layer can still have a readable raster.
static void page_text(fz_context *ctx, fz_document *doc, int page, fz_buffer *text)
{
    fz_stext_page *stext = NULL;
    fz_output *output = NULL;
    fz_var(stext);
    fz_var(output);
    fz_clear_buffer(ctx, text);
    fz_try(ctx) {
        stext = fz_new_stext_page_from_page_number(ctx, doc, page, NULL);
        output = fz_new_output_with_buffer(ctx, text);
        fz_print_stext_page_as_text(ctx, output, stext);
        fz_close_output(ctx, output);
    }
    fz_always(ctx) {
        fz_drop_output(ctx, output);
        fz_drop_stext_page(ctx, stext);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        fz_clear_buffer(ctx, text);
    }
}

static void read_index(fz_context *ctx, fz_document *doc, const struct ReaderRequest *r,
                       const char *links, fz_buffer *out, fz_buffer *text)
{
    int first = 0, last, sections = 0;
    const int local = r->command == ReaderSection;
    if (local) {
        // Resolve only the saved section before paginating the whole book.
        first = resolve(ctx, doc, links) - 1;
        const char *next = links + strlen(links) + 1;
        last = next < links + r->links ? resolve(ctx, doc, next) - 1 : fz_count_pages(ctx, doc);
    } else {
        last = fz_count_pages(ctx, doc);
        for (uint32_t i = 0; i < r->links; ++i)
            if (!links[i]) ++sections;
    }
    if (first < 0 || last <= first || last > ReaderMaxPages || sections > ReaderMaxPages) {
        reply(NULL, 0, 0, 0);
        return;
    }
    fz_clear_buffer(ctx, out);
    fz_append_int32_be(ctx, out, last - first);
    fz_append_int32_be(ctx, out, first);
    fz_append_int32_be(ctx, out, sections);
    for (int i = 0; i < sections; ++i) {
        fz_append_int32_be(ctx, out, resolve(ctx, doc, links));
        links += strlen(links) + 1;
    }
    if (!local) outline(ctx, doc, out);
    fz_append_int32_be(ctx, out, 0); // end of outline
    if (r->command == ReaderPages) labels(ctx,doc,last,out);
    unsigned char *data;
    size_t n = fz_buffer_storage(ctx, out, &data);
    reply(data, n, 0, 0);
    // Make the page count usable even if extracting text takes too long.
    if (r->command == ReaderPages) return;
    if (fflush(stdout)) exit(1);
    for (int i = first; i < last; ++i) {
        page_text(ctx, doc, i, text);
        n = fz_buffer_storage(ctx, text, &data);
        reply(data, n, 0, 0);
    }
}

static void serve(fz_context *ctx, fz_document *doc, fz_buffer *out, fz_buffer *text)
{
    struct ReaderRequest r, previous = {0};
    while (fread(&r, sizeof r, 1, stdin) == 1) {
        if (r.version != ReaderProtocol || r.links > ReaderMaxBytes ||
            r.width <= 0 || r.height <= 0 || r.font <= 0) return;
        if (!previous.version && !r.fixed) fz_style_document(ctx, doc, 1, prose);
        if (!previous.version || (!r.fixed && (r.width != previous.width || r.height != previous.height || r.font != previous.font)))
            fz_layout_document(ctx, doc, r.width, r.height, r.font);
        previous = r;
        if (r.command == ReaderText || r.command == ReaderLinks) {
            if (!r.fixed || r.links || r.page < 1 || r.page > ReaderMaxPages) return;
            inspect_page(ctx,doc,&r,out);
        } else if (r.command == ReaderPaint || r.command == ReaderDetail) {
            if (r.command == ReaderDetail && (r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 ||
                r.w > ReaderUnit-r.x || r.h > ReaderUnit-r.y)) return;
            if (r.links || r.page < 1 || r.page > ReaderMaxPages ||
                r.pixelWidth <= 0 || r.pixelWidth > ReaderMaxSide ||
                r.pixelHeight <= 0 || r.pixelHeight > ReaderMaxSide ||
                r.pixelWidth * r.pixelHeight > ReaderMaxPixels) return;
            paint(ctx, doc, &r);
        } else {
            if (r.command != ReaderIndex && r.command != ReaderSection && r.command != ReaderPages) return;
            if (r.command == ReaderPages && (!r.fixed || r.links)) return;
            if (!r.links && r.command == ReaderSection) return;
            char *links = r.links ? fz_malloc(ctx, r.links) : NULL;
            fz_try(ctx) {
                if (r.links && (fread(links, 1, r.links, stdin) != r.links || links[r.links-1]))
                    fz_throw(ctx, FZ_ERROR_FORMAT, "invalid spine data");
                read_index(ctx, doc, &r, links, out, text);
            }
            fz_always(ctx)
                fz_free(ctx, links);
            fz_catch(ctx)
                fz_rethrow(ctx);
        }
        if (fflush(stdout)) return;
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    fz_context *ctx = fz_new_context(NULL, NULL, FZ_STORE_DEFAULT);
    if (!ctx) return 1;
    fz_document *doc = NULL;
    fz_buffer *out = NULL, *text = NULL;
    fz_var(doc);
    fz_var(out);
    fz_var(text);
    int status = 0;
    fz_try(ctx) {
        fz_register_document_handlers(ctx);
        doc = fz_open_document(ctx, argv[1]);
        if (fz_needs_password(ctx, doc))
            fz_throw(ctx, FZ_ERROR_FORMAT, "password required");
        out = fz_new_buffer(ctx, 4096);
        text = fz_new_buffer(ctx, 2048);
        serve(ctx, doc, out, text);
    }
    fz_always(ctx) {
        fz_drop_buffer(ctx, text);
        fz_drop_buffer(ctx, out);
        fz_drop_document(ctx, doc);
    }
    fz_catch(ctx) {
        fz_report_error(ctx);
        status = 1;
    }
    fz_drop_context(ctx);
    return status;
}
