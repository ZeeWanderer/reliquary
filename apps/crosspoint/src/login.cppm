module;
#include <QString>

export module crosspoint.login;

export namespace crosspoint
{
struct Login {
    QString path;
    QString launcher;
    bool enabled() const;
    QString set(bool enable) const;
};
Login loginEntry();
} // namespace crosspoint
