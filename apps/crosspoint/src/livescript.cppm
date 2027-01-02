module;
#include <QString>
#include <functional>
#include <memory>

export module crosspoint.livescript;
import crosspoint.scripts;
import crosspoint.dispatch;

export namespace crosspoint::scripts
{
// One event stream per reviewed profile and unit. The caller revokes the
// owner before replacing the source, assignment map or foreground profile.
class Run {
public:
    using Report = std::function<void(const QString &error, const QString &log, bool outputLost)>;
    Run(actions::Dispatcher &sink, Program program, std::function<bool()> current, Report report,
        std::shared_ptr<QString> macroSlot = {});
    ~Run();
    void start();
    void recheck(bool pending);
    void edge(int number, bool down);
    bool stop();
    bool running() const;
    bool checking() const;
    QString playingName() const;
    bool stopMacros();
private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
