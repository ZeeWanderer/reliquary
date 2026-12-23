#include <QCoreApplication>
#include <exception>

import reliquary.mcp_entry;
import tracker.store;
import tracker.mcp;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("tracker");
    app.setApplicationName("tracker");
    try {
        const auto options = reliquary::mcp::options(app);
        const auto root = options.directory.isNull() ? tracker::Store::defaultRoot() : options.directory;
        return tracker::mcp::serve(root, options.readOnly);
    } catch (const std::exception &e) {
        qCritical("%s", e.what());
        return 1;
    }
}
