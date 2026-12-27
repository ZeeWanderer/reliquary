module;
#include <taskflow/taskflow.hpp>
#include <algorithm>
#include <thread>
#include <QString>

module reliquary.jobs;
import :compute_p;

namespace reliquary::jobs {
static tf::Executor &cpu()
{
    // Created by a producer, never by static initialization of a CLI or plug-in.
    static tf::Executor executor(std::clamp(std::thread::hardware_concurrency()/2, 1u, 4u));
    return executor;
}

void compute(QString label, std::function<void()> task)
{
    cpu().silent_async(label.toStdString(), std::move(task));
}

void computePlan(std::vector<Kernel> kernels)
{
    tf::Taskflow flow;
    std::vector<tf::Task> nodes;
    for (auto &kernel : kernels) {
        auto task = flow.emplace(std::move(kernel.run)).name(kernel.name);
        for (auto input : kernel.after) nodes[input].precede(task);
        nodes.push_back(task);
    }
    // The executor owns this invocation, including all captures and edges.
    cpu().run(std::move(flow));
}
}
