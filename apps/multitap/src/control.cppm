module;
#include <QStringList>

export module multitap.control;

export namespace multitap::control
{
inline constexpr char service[] = "org.reliquary.Multitap";
inline constexpr char path[] = "/org/reliquary/Multitap";

bool isClient(int argc, char **argv);
int run(int &argc, char **argv);
QString validate(const QStringList &words, bool demo);
}
