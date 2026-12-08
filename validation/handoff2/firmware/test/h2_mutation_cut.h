#pragma once

#include <cstddef>
#include <map>
#include <string>

struct SimulatedPowerCut {};

template <typename Files>
class CutFiles final : public Files {
public:
    explicit CutFiles(std::map<std::string, std::string>& disk, size_t stopBefore = 0)
        : Files(disk), stopBefore_(stopBefore) {}

    size_t mutations() const { return mutations_; }
    bool write(const std::string& path, const std::string& data) override {
        beforeMutation();
        return Files::write(path, data);
    }
    bool replace(const std::string& from, const std::string& to) override {
        beforeMutation();
        return Files::replace(from, to);
    }
    bool remove(const std::string& path) override {
        beforeMutation();
        return Files::remove(path);
    }
    // Use the same interruption counter for an independent durable store.
    void beforeMutation() {
        if (++mutations_ == stopBefore_) throw SimulatedPowerCut{};
    }

private:
    size_t stopBefore_;
    size_t mutations_ = 0;
};
