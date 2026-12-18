#include "mali_metrics.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdlib>

int main() {
    namespace fs = std::filesystem;
    char temp[] = "./mali-metrics-XXXXXX";
    assert(mkdtemp(temp));
    auto path = fs::path(temp) / "mali11.log";
    nx::plat::MaliMetrics metrics;
    metrics.start(temp, true);
    metrics.record("irrelevant input");
    metrics.record("nvn: mali11: 128 vertex appends");
    metrics.record("nvn: occlusion: 22 queries");
    metrics.record("nvn: mali10: active GPU=G615 driverInfo=v1.r44p1-malisx2.0.7.2");
    assert(fs::file_size(path)>0);
    metrics.record("nvn/vk: prewarm: 150 pipelines from earlier sessions");
    metrics.record("nvn: mali9: VK_EXT_external_memory_host=0");
    metrics.record("nvn/vk: per frame over 60: 15 fps");
    metrics.record("nvn: buffer cache: dynamic bypass 4 hashes");
    metrics.record("gpu busy: 22 ms");
    metrics.record("nvn/vk: present intervals 60: median 60 ms");
    std::ifstream in(path);
    std::string data((std::istreambuf_iterator<char>(in)), {});
    assert(data.find("irrelevant") == data.npos && data.find("adaptive=1") != data.npos);
    assert(data.find("malisx2.0.7.2") != data.npos && data.find("150 pipelines") != data.npos);
    assert(data.find("15 fps") != data.npos && data.find("22 ms") != data.npos);
    assert(data.find("VK_EXT_external_memory_host=0") != data.npos);
    assert(data.find("128 vertex appends")!=data.npos && data.find("22 queries")!=data.npos);
    assert(data.find("4 hashes") != data.npos);
    fs::resize_file(path, 524288);
    metrics.start(temp, false);
    metrics.record("nvn/vk: present intervals 60: median 40 ms");
    assert(fs::file_size(path.string()+".prev")==524288 && fs::file_size(path)<1024);
    fs::remove_all(temp);
}
