#include "poller.h"
#include <timeapi.h>
#include <cmath>

using namespace std::chrono_literals;

namespace {
constexpr auto kInterval = 5ms;

std::wstring logPath() {
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    std::wstring path(buf, n);
    path.erase(path.find_last_of(L'\\') + 1);
    return path + L"inspector_fehler.log";
}
} // namespace

void Poller::start() {
    started_ = nextAttach_ = Clock::now();
    nextReport_ = started_ + 1s;
    thread_ = std::thread([this] { run(); });
}

void Poller::stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    if (logFile_) { fclose(logFile_); logFile_ = nullptr; }
}

Snapshot Poller::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return shared_;
}

void Poller::resetStats() { reset_ = true; }

void Poller::run() {
    timeBeginPeriod(1);
    auto next = Clock::now();
    while (!stop_) {
        const auto now = Clock::now();
        step(now);
        if (now >= nextReport_) report(now);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            shared_ = work_;
        }
        next += kInterval;
        if (next < Clock::now()) next = Clock::now();
        std::this_thread::sleep_until(next);
    }
    timeEndPeriod(1);
    reader_.detach();
}

void Poller::step(Clock::time_point now) {
    if (reset_.exchange(false)) {
        work_.maxTotal = 0;
        work_.retries = work_.torn = work_.failedPolls = 0;
    }
    if (!reader_.attached()) {
        if (now < nextAttach_) return;
        nextAttach_ = now + 500ms;
        if (!reader_.attach(work_.status)) return;
        work_.connected = true;
        work_.pid       = reader_.pid();
        printf("Verbunden mit sim.exe (PID %lu)\n", work_.pid);
    }

    uint32_t retries = 0;
    switch (reader_.read(work_.raw, retries)) {
    case ReadResult::Lost:
        reader_.detach();
        work_ = Snapshot{};
        work_.status = "Verbindung zu sim.exe verloren";
        printf("%s\n", work_.status.c_str());
        return;
    case ReadResult::Torn:
        // Der Stand ist möglicherweise gemischt: verwerfen, nicht auswerten.
        work_.torn++;
        work_.retries += retries;
        work_.raw.entities.clear();
        work_.raw.nodes.clear();
        work_.raw.truth.clear();
        work_.world.clear();
        work_.deviation.clear();
        return;
    case ReadResult::Ok:
        work_.retries += retries;
        compare(now);
    }
}

void Poller::compare(Clock::time_point now) {
    const auto& nodes = work_.raw.nodes;
    work_.world.clear();
    work_.deviation.clear();
    work_.maxNow  = 0;
    work_.maxNode = -1;

    bool        bad = false;
    std::string text;
    if (!solveWorld(nodes, matrices_)) {
        bad  = true;
        text = "Hierarchie ungültig: Knoten verweist auf falschen Elternknoten";
    } else {
        for (size_t i = 0; i < nodes.size(); ++i) {
            const sim::Vec3 w = column(matrices_[i], 3), t = work_.raw.truth[i];
            const float dx = w.x - t.x, dy = w.y - t.y, dz = w.z - t.z;
            float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!std::isfinite(d)) d = INFINITY;      // NaN darf nicht als "keine Abweichung" durchgehen
            work_.world.push_back(w);
            work_.deviation.push_back(d);
            if (work_.maxNode < 0 || d > work_.maxNow) { work_.maxNow = d; work_.maxNode = static_cast<int>(i); }
        }
        if (work_.maxNow > work_.maxTotal) work_.maxTotal = work_.maxNow;
        if (work_.maxNow > threshold_) {
            bad = true;
            const char* entity = "?";
            for (const auto& e : work_.raw.entities)
                if (work_.maxNode >= static_cast<int>(e.firstNode) &&
                    work_.maxNode < static_cast<int>(e.firstNode + e.nodeCount)) entity = e.name;
            const sim::Vec3 w = work_.world[work_.maxNode], t = work_.raw.truth[work_.maxNode];
            char buf[320];
            snprintf(buf, sizeof(buf),
                     "Abweichung %.1f cm über Schwelle %.1f cm bei %.24s/%.20s, Bild %u: "
                     "Inspector (%.3f %.3f %.3f), sim.exe (%.3f %.3f %.3f)",
                     work_.maxNow * 100, threshold_ * 100, entity, nodes[work_.maxNode].name,
                     work_.raw.block.frame, w.x, w.y, w.z, t.x, t.y, t.z);
            text = buf;
        }
    }
    work_.polls++;
    if (bad) {
        work_.failedPolls++;
        // Sofort beim Auftreten melden, bei anhaltendem Fehler höchstens einmal pro Sekunde.
        if (!inError_ || now >= nextErrorLog_) { logError(text); nextErrorLog_ = now + 1s; }
    } else if (inError_) {
        printf("Abweichung wieder unter der Schwelle\n");
    }
    inError_ = bad;
}

void Poller::report(Clock::time_point now) {
    const float seconds = std::chrono::duration<float>(now - nextReport_).count() + 1.0f;
    const uint64_t done = work_.polls >= pollsAtReport_ ? work_.polls - pollsAtReport_ : work_.polls;
    work_.pollsPerSecond = static_cast<float>(done) / seconds;
    pollsAtReport_ = work_.polls;
    nextReport_    = now + 1s;
    const float t  = std::chrono::duration<float>(now - started_).count();
    if (!work_.connected) {
        printf("[%6.1f s] %s\n", t, work_.status.c_str());
    } else {
        printf("[%6.1f s] %3.0f Polls/s | %zu Knoten | max. Abweichung jetzt %.4f mm, gesamt %.4f mm | "
               "Wiederholungen %llu, verworfen %llu\n",
               t, work_.pollsPerSecond, work_.raw.nodes.size(), work_.maxNow * 1000, work_.maxTotal * 1000,
               work_.retries, work_.torn);
    }
    fflush(stdout);
}

void Poller::logError(const std::string& text) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    char stamp[32];
    snprintf(stamp, sizeof(stamp), "%04u-%02u-%02u %02u:%02u:%02u.%03u", st.wYear, st.wMonth, st.wDay,
             st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    fprintf(stderr, "\x1b[91mFEHLER %s\x1b[0m\n", text.c_str());
    if (!logFile_) _wfopen_s(&logFile_, logPath().c_str(), L"ab");
    if (logFile_) { fprintf(logFile_, "%s FEHLER %s\n", stamp, text.c_str()); fflush(logFile_); }
}
