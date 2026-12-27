#include "browser.h"
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QtEndian>
#include <stop_token>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

import reliquary.jobs;
import reliquary.settings;

namespace jobs = reliquary::jobs;
namespace {
struct PublicKeys {
    QVariantList rows;
    QString warning;
};

// Only public, single-line OpenSSH files. Never follow a renamed link or
// block on a special file. Keep the source bytes out of diagnostics.
QVariantMap publicKey(const QFileInfo &entry)
{
    const int fd = ::open(QFile::encodeName(entry.filePath()).constData(),
                          O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return {};
    QFile file;
    if (!file.open(fd, QFile::ReadOnly, QFile::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    struct stat st{};
    constexpr int limit = 16384;
    if (::fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > limit) return {};
    const auto line = file.read(limit+1).trimmed();
    if (line.size() > limit || line.contains('\n') || line.contains('\r') || line.contains('\0')) return {};
    const auto fields = line.simplified().split(' ');
    if (fields.size() < 2) return {};
    const auto &type = fields.front();
    if (!type.startsWith("ssh-") && !type.startsWith("ecdsa-") && !type.startsWith("sk-")) return {};
    const auto blob = QByteArray::fromBase64(fields[1], QByteArray::AbortOnBase64DecodingErrors);
    // OpenSSH fingerprints cover the binary key blob, including the type.
    if (blob.size() <= 8+type.size() || qFromBigEndian<quint32>(blob.constData()) != type.size()
        || QByteArrayView(blob).sliced(4,type.size()) != type) return {};
    const auto digest = QCryptographicHash::hash(blob, QCryptographicHash::Sha256);
    return {{"name",entry.fileName()}, {"type",QString::fromLatin1(type)}, {"text",QString::fromUtf8(line)},
            {"fingerprint","SHA256:"+QString::fromLatin1(digest.toBase64(QByteArray::OmitTrailingEquals))}};
}

PublicKeys readKeys()
{
    const QDir dir(QDir::home().filePath(".ssh"));
    PublicKeys result;
    if (!dir.exists()) return result;
    if (!dir.isReadable()) return {{}, "Cannot read ~/.ssh."};
    const auto files = dir.entryInfoList({"*.pub"}, QDir::Files | QDir::NoSymLinks | QDir::CaseSensitive, QDir::Name);
    for (const auto &entry : files) {
        auto key = publicKey(entry);
        if (key.isEmpty()) result.warning = "Some .pub files are unreadable or in an unsupported format.";
        else result.rows.append(key);
    }
    return result;
}
}

void Browser::loadPublicKeys()
{
    if (loadingKeys) return;
    loadingKeys = true;
    if (!jobs::submit(this,"refspec.ssh",jobs::Lane::Io,jobs::Priority::Visible,[this](std::stop_token) {
            auto result = readKeys();
            return [this,result=std::move(result)] {
                loadingKeys = false;
                emit publicKeysReady(result.rows, result.warning);
            };
        })) {
        loadingKeys = false;
        emit publicKeysReady({}, "Busy. Reopen SSH identities to retry.");
    }
}

void Browser::openAppFolder(bool cache)
{
    const auto file=reliquary::Settings().fileName();
    if (!jobs::submit(this,"refspec.folder",jobs::Lane::Io,jobs::Priority::Foreground,
        [this,cache,file](std::stop_token) {
            const auto path=cache ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                  : QFileInfo(file).absolutePath();
            const bool ready=!path.isEmpty() && QDir().mkpath(path);
            return [this,cache,path,ready] {
                if (!ready || !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) emit folderFailed(cache);
            };
        })) emit folderFailed(cache);
}
