module;
#include <QString>

export module reliquary.instance;

export namespace reliquary {
enum class Start { Primary, Forwarded, Failed };

struct Activation {
    QString service, path, interface;
    QString token, directory;
    Start claim(int timeoutMs) const;
    void forward() const;
};
}
