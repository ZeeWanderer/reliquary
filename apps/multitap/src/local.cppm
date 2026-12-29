export module multitap.local;
import reliquary.steamgames;

export namespace multitap::local
{
using reliquary::steamgames::games;
using reliquary::steamgames::installed;
using reliquary::steamgames::steamRoot;
using reliquary::steamgames::title;
// Only a registered client has a positive PID. Zero means confirmed absent.
constexpr int Unknown = -1, Starting = -2;
int clientPid();
int registeredPid();
}
