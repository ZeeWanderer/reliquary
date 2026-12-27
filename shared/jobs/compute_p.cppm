module;
#include <functional>
#include <string>
#include <vector>

module reliquary.jobs:compute_p;

namespace reliquary::jobs {
struct Kernel {
    std::string name;
    std::vector<unsigned> after;
    std::function<void()> run;
};
void computePlan(std::vector<Kernel> kernels);
}
