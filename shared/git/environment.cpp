module;
#include <QProcessEnvironment>
#include <QStandardPaths>
module reliquary.git;

QProcessEnvironment reliquary::git::environment(bool network)
{
    auto env = QProcessEnvironment::systemEnvironment();
    for (auto name : {"GIT_DIR", "GIT_COMMON_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_OBJECT_DIRECTORY",
                      "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_PREFIX", "GIT_NAMESPACE", "GIT_CONFIG",
                      "GIT_GLOB_PATHSPECS", "GIT_NOGLOB_PATHSPECS", "GIT_ICASE_PATHSPECS"})
        env.remove(name);
    env.insert("LC_ALL", "C");
    env.insert("GIT_LITERAL_PATHSPECS", "1");
    env.insert("GIT_OPTIONAL_LOCKS", "0");
    env.insert("GIT_TERMINAL_PROMPT", "0");
    env.insert("GIT_NO_LAZY_FETCH", "1");
    env.insert("GIT_ALLOW_PROTOCOL", network ? "ssh:https:file" : "");
    if (network) {
        if (env.value("SSH_ASKPASS").isEmpty()) {
            const auto helper = QStandardPaths::findExecutable("ksshaskpass");
            if (!helper.isEmpty()) env.insert("SSH_ASKPASS", helper);
        }
        if (!env.value("SSH_ASKPASS").isEmpty() && !env.contains("SSH_ASKPASS_REQUIRE"))
            env.insert("SSH_ASKPASS_REQUIRE", "prefer");
    }
    return env;
}
