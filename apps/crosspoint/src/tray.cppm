module;
#include <QByteArray>
#include <QMap>
#include <QString>
#include <QVariantList>
#include <functional>
#include <memory>

export module crosspoint.tray;

export namespace crosspoint
{
class TraySummary
{
public:
    using Observations = std::function<void(const QByteArray &, const QMap<QString, QVariantMap> &)>;
    TraySummary(std::function<void(const QString &)> publish, Observations connections);
    ~TraySummary();
    QString model(const QString &id) const;
    void suspend();
    void update(const QVariantList &devices, const QVariantList &batteries, bool checkReceivers = false);

private:
    struct State;
    std::unique_ptr<State> state;
};
}
