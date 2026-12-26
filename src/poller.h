// Poll-Thread: liest alle 5 ms, rechnet Weltpositionen und vergleicht sie mit der Quelle.
#pragma once
#ifdef TARGET_GAME
#include "game_reader.h"
using SourceReader = GameReader;
#else
#include "sim_reader.h"
using SourceReader = SimReader;
#endif
#include "transform.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct Snapshot {
    bool                   connected = false;
    std::string            status    = "Quelle laeuft nicht";
    DWORD                  pid       = 0;
    RawFrame               raw;
    std::vector<sim::Vec3> world;          // vom Inspector berechnet
    std::vector<float>     deviation;      // Meter, je Knoten
    float                  maxNow   = 0;
    int                    maxNode  = -1;
    float                  maxTotal = 0;
    uint64_t               polls = 0, retries = 0, torn = 0, failedPolls = 0;
    float                  pollsPerSecond = 0;
};

class Poller {
public:
    static constexpr float kDefaultThreshold = 0.03f;   // 3 cm

    void     start();
    void     stop();
    Snapshot snapshot() const;
    void     resetStats();
    void     setThreshold(float metres) { threshold_ = metres; }
    float    threshold() const { return threshold_; }

private:
    using Clock = std::chrono::steady_clock;
    void run();
    void step(Clock::time_point now);
    void compare(Clock::time_point now);
    void report(Clock::time_point now);
    void logError(const std::string& text);

    SourceReader       reader_;
    Snapshot           work_;              // nur im Poll-Thread
    std::vector<Mat4>  matrices_;
    Clock::time_point  started_, nextAttach_, nextReport_, nextErrorLog_;
    uint64_t           pollsAtReport_ = 0;
    bool               inError_ = false;
    FILE*              logFile_ = nullptr;

    mutable std::mutex mutex_;
    Snapshot           shared_;            // unter mutex_
    std::atomic<bool>  stop_{false};
    std::atomic<bool>  reset_{false};
    std::atomic<float> threshold_{kDefaultThreshold};
    std::thread        thread_;
};
