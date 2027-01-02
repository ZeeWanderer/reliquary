#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <sys/stat.h>
#include <unistd.h>

import crosspoint.ledcheck;

using namespace crosspoint::led;

namespace
{
bool writeFile(const QString &name, const QByteArray &data)
{
    QFile file(name);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray dll(bool x64)
{
    QByteArray data(512, '\0');
    data[0] = 'M';
    data[1] = 'Z';
    data[60] = 64;
    data[64] = 'P';
    data[65] = 'E';
    qToLittleEndian<quint16>(x64 ? 0x8664 : 0x014c, data.data() + 68);
    qToLittleEndian<quint16>(x64 ? 240 : 224, data.data() + 84);
    qToLittleEndian<quint16>(0x2002, data.data() + 86);
    qToLittleEndian<quint16>(x64 ? 0x20b : 0x10b, data.data() + 88);
    return data;
}

QByteArray registration(const QByteArray &path, bool wow = false)
{
    return QByteArray("[Software\\\\Classes\\\\") + (wow ? "Wow6432Node\\\\" : "") +
           R"(CLSID\\{A6519E67-7632-4375-AFDF-CAA889744403}\\ServerBinary])"
           " 12345\n#time=1234\n@=\"" + path + "\"\n";
}

const QByteArray win64 = "WINE REGISTRY Version 2\n\n#arch=win64\n";
const QByteArray win32 = "WINE REGISTRY Version 2\n\n#arch=win32\n";

bool setup(const QString &folder)
{
    return QDir().mkpath(folder + "/drive_c/Program Files") && QDir().mkpath(folder + "/dosdevices") &&
           !::symlink("../drive_c", QFile::encodeName(folder + "/dosdevices/c:"));
}
}

class LedCheckTest final : public QObject
{
    Q_OBJECT
private slots:
    void views()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid() && setup(dir.path()));
        const auto reg = dir.filePath("system.reg");
        const auto wide = registration(R"(C:\\Program Files\\led64.dll)");
        const auto narrow = registration(R"(C:\\led32.dll)", true);
        const auto file = dir.filePath("drive_c/Program Files/led64.dll");
        QVERIFY(writeFile(dir.filePath("user.reg"), win64 + wide));
        QCOMPARE(inspectPrefix(dir.path())["state"], "noRegistry");
        QVERIFY(writeFile(reg, win64 + narrow.toLower()));
        QCOMPARE(inspectPrefix(dir.path())["x64"], "unregistered");
        QCOMPARE(inspectPrefix(dir.path())["x86"], "notFound");
        QVERIFY(writeFile(reg, win64 + narrow + wide));
        QVERIFY(writeFile(file, dll(false)));
        QCOMPARE(inspectPrefix(dir.path())["x64"], "wrongMachine");
        QVERIFY(writeFile(file, dll(true)));
        QVERIFY(writeFile(dir.filePath("drive_c/led32.dll"), dll(false)));
        const QJsonObject expected{{"state", "checked"}, {"x64", "found"}, {"x86", "found"}};
        QCOMPARE(inspectPrefix(dir.path()), expected);
        QVERIFY(writeFile(reg, win64 + QByteArray(8191, 'x') + wide + narrow));
        QCOMPARE(inspectPrefix(dir.path())["x64"], "unregistered");
        QCOMPARE(inspectPrefix(dir.path())["x86"], "found");
        QVERIFY(writeFile(reg, win64 + wide + QByteArray(9000, 'x')));
        QCOMPARE(inspectPrefix(dir.path())["state"], "unreadable");
        QVERIFY(writeFile(reg, win32 + registration(R"(c:\\led32.dll)")));
        QCOMPARE(inspectPrefix(dir.path())["x86"], "found");
        QCOMPARE(inspectPrefix(dir.path())["x64"], "unsupported");
        QVERIFY(writeFile(reg, win64 + wide + wide));
        QCOMPARE(inspectPrefix(dir.path())["x64"], "invalid");
        QVERIFY(writeFile(reg, win64 + wide));
        for (const auto &bad : {QByteArray("MZ"), dll(true).left(128), dll(true).replace(86, 2, "AA"),
                                dll(true).replace(64, 2, "PP"), dll(true).replace(60, 4, "zzzz")}) {
            QVERIFY(writeFile(file, bad));
            QCOMPARE(inspectPrefix(dir.path())["x64"], "invalid");
        }
    }

    void boundaries()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid() && setup(dir.path()));
        const auto reg = dir.filePath("system.reg");
        QVERIFY(writeFile(reg, "not a registry\n"));
        QCOMPARE(inspectPrefix(dir.path())["state"], "unreadable");
        QVERIFY(QFile::resize(reg, 32 * 1024 * 1024 + 1));
        QCOMPARE(inspectPrefix(dir.path())["state"], "unreadable");
        QVERIFY(QFile::remove(reg));
        QVERIFY(!::mkfifo(QFile::encodeName(reg), 0600));
        QCOMPARE(inspectPrefix(dir.path())["state"], "unreadable");
        QVERIFY(QFile::remove(reg));
        QVERIFY(writeFile(dir.filePath("secret.dll"), dll(true)));
        QVERIFY(QFile::link(dir.path(), dir.filePath("drive_c/linked")));
        QVERIFY(!::mkfifo(QFile::encodeName(dir.filePath("drive_c/device")), 0600));
        for (const auto path : {R"(C:\\linked\\secret.dll)", R"(C:\\..\\secret.dll)", R"(C:\\device)"}) {
            QVERIFY(writeFile(reg, win64 + registration(path)));
            QCOMPARE(inspectPrefix(dir.path())["x64"], "unchecked");
        }
        QVERIFY(writeFile(reg, win64 + registration(R"(Z:\\private\\secret.dll)")));
        QCOMPARE(inspectPrefix(dir.path())["x64"], "external");
        QVERIFY(QFile::remove(dir.filePath("dosdevices/c:")));
        QVERIFY(QFile::link(dir.path(), dir.filePath("dosdevices/c:")));
        QVERIFY(writeFile(reg, win64 + registration(R"(C:\\secret.dll)")));
        QCOMPARE(inspectPrefix(dir.path())["x64"], "unchecked");
    }

    void secondaryLibrary()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto steam = dir.filePath("steamapps");
        const auto library = dir.filePath("Other Library");
        const auto apps = library + "/steamapps";
        QVERIFY(QDir().mkpath(steam));
        QVERIFY(QDir().mkpath(apps + "/common/Example"));
        QVERIFY(writeFile(steam + "/libraryfolders.vdf", "\"path\" \"" + library.toUtf8() + "\""));
        QCOMPARE(inspectSteam(dir.path(), "../123")["state"], "choosePrefix");
        QCOMPARE(inspectSteam(dir.path(), "example.exe")["state"], "choosePrefix");
        QCOMPARE(inspectSteam(dir.path(), "123")["state"], "notInstalled");
        QVERIFY(writeFile(apps + "/appmanifest_123.acf",
            R"("appid" "123" "name" "Example" "StateFlags" "4" "installdir" "Example")"));
        QCOMPARE(inspectSteam(dir.path(), "123")["state"], "noPrefix");
        const auto prefix = apps + "/compatdata/123/pfx";
        QVERIFY(setup(prefix));
        QVERIFY(writeFile(prefix + "/system.reg", win32));
        QCOMPARE(inspectSteam(dir.path(), "123")["x64"], "unsupported");
    }
};

QTEST_GUILESS_MAIN(LedCheckTest)
#include "ledcheck.moc"
