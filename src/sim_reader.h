// Liest den Block aus sim.exe, ausschließlich lesend. Akzeptiert nur die sim.exe aus dem
// eigenen Programmordner, damit beide Seiten sicher aus demselben Build stammen.
#pragma once
#include "sim_layout.h"
#include <windows.h>
#include <memory>
#include <string>
#include <vector>

struct HandleCloser {
    using pointer = HANDLE;
    void operator()(HANDLE h) const { CloseHandle(h); }
};
using UniqueHandle = std::unique_ptr<void, HandleCloser>;

struct RawFrame {
    sim::Block               block{};
    std::vector<sim::Entity> entities;
    std::vector<sim::Node>   nodes;
    std::vector<sim::Vec3>   truth;
};

enum class ReadResult { Ok, Torn, Lost };

class SimReader {
public:
    bool       attach(std::string& why);
    void       detach();
    bool       attached() const { return static_cast<bool>(process_); }
    DWORD      pid() const { return pid_; }
    ReadResult read(RawFrame& out, uint32_t& retries);

private:
    bool readBytes(uint64_t address, void* dst, size_t size) const;
    template <class T> bool readArray(uint64_t address, std::vector<T>& dst, uint32_t count) const {
        dst.resize(count);
        return count == 0 || readBytes(address, dst.data(), count * sizeof(T));
    }
    uint64_t findBlock(uint64_t moduleBase) const;

    UniqueHandle process_;
    DWORD        pid_   = 0;
    uint64_t     block_ = 0;
};
