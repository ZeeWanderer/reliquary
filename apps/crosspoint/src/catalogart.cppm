module;
#include <QImage>
#include <QStringList>
#include <stop_token>

export module crosspoint.catalogart;

export namespace crosspoint::art
{
// Worker-only. Search roots are derived from this session's XDG environment.
// Never derive a file name from a display title or a profile ID.
QStringList iconFolders(const QString &theme);
QImage read(const QString &steam, const QString &appId, const QString &icon,
            const QStringList &folders, int width, bool backdrop, std::stop_token stop = {});
}
