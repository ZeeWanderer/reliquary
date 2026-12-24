module;
#include <QStringList>
#include <QVariant>

export module refspec.tools;

export namespace refspec {
QStringList editors();
QString editorProgram(const QString &preferred);
QVariantList editorMenu(const QString &preferred,const QString &root);
QStringList editorModes(const QString &program);
QStringList editorArguments(const QString &program,const QString &mode,const QString &path);

struct Terminal {
    QString program, arguments;
};
QVariantList terminalPresets();
Terminal terminal(const QString &program,const QString &arguments);
}
