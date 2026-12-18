#pragma once
#include <cstdio>
#include <ctime>
#include <mutex>
#include <string>
#include <string_view>

namespace nx::plat {
// Performance counters only. Batch until the 60-frame summary, then close
// the file so a later process can export it even after Android kills this one.
class MaliMetrics {
    std::mutex mutex;
    std::string path, pending;
    static constexpr size_t limit = 512 * 1024;
public:
    void start(const std::string& root, bool adaptive) {
        std::lock_guard<std::mutex> guard(mutex);
        if (root.empty()) return;
        path = root + "/mali11.log";
        pending = "\n--- session " + std::to_string(std::time(nullptr))
                + " adaptive=" + (adaptive ? "1" : "0") + " ---\n";
    }

    void record(std::string_view line) {
        const bool present = line.find("nvn/vk: present intervals ") != line.npos;
        const bool identity = line.find("nvn: mali10: active GPU=") != line.npos;
        const bool diagnostics = identity || line.find("nvn: mali11:") != line.npos ||
            line.find("nvn: occlusion") != line.npos || line.find("nvn: mali10:") != line.npos ||
            line.find("nvn/vk: pipeline cache ") != line.npos || line.find("nvn/vk: prewarm:") != line.npos ||
            line.find("pipelines sent to workers") != line.npos || line.find("gpu driver:") != line.npos;
        if (!present && !diagnostics && line.find("nvn: mali9: ") == line.npos && line.find("nvn/vk: per frame over ") == line.npos &&
            line.find("gpu busy: ") == line.npos && line.find("nvn: buffer cache: ") == line.npos &&
            line.find("nvn: uploads copied ") == line.npos && line.find("nvn/vk: created over ") == line.npos)
            return;
        std::lock_guard<std::mutex> guard(mutex);
        if (path.empty()) return;
        pending += std::to_string(std::time(nullptr)) + " ";
        pending.append(line.data(), line.size() > 512 ? 512 : line.size());
        pending += '\n';
        if (!identity && !present && pending.size() < 8192) return;
        FILE* file = std::fopen(path.c_str(), "ab");
        if (file) {
            if (std::fseek(file, 0, SEEK_END) == 0 && std::ftell(file) >= long(limit)) {
                std::fclose(file);
                file = nullptr;
                if (std::rename(path.c_str(), (path + ".prev").c_str()) == 0)
                    file = std::fopen(path.c_str(), "wb");
            }
            if (file) {
                std::fwrite(pending.data(), 1, pending.size(), file);
                std::fclose(file);
            }
        }
        pending.clear();
    }
};
}  // namespace nx::plat
