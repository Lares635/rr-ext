// Liest die Welt aus RobRun.exe, ausschliesslich lesend.
// Gleiche Signatur wie SimReader, damit Poller unveraendert bleibt.
#pragma once
#include "sim_reader.h"
#include "targets/robrun.h"
#include <string>

class GameReader {
public:
    bool       attach(std::string& why);
    void       detach();
    bool       attached() const { return static_cast<bool>(process_); }
    DWORD      pid() const { return pid_; }
    ReadResult read(RawFrame& out, uint32_t& retries);

private:
    UniqueHandle process_;
    DWORD        pid_    = 0;
    uint64_t     base_   = 0;
    uint32_t     frame_  = 0;
    int          misses_ = 0;
};
