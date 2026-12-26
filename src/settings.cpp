#include "settings.h"
#include "exe_path.h"
#include <cmath>
#include <cstdlib>
#include <fstream>

namespace {

struct Field {
    const char*      key;
    bool Settings::* flag;
    float Settings::* number;
    float            lo, hi;
};

constexpr Field kFields[] = {
    {"kamera_der_simulation", &Settings::simCamera, nullptr, 0, 0},
    {"berechnete_boxen", &Settings::boxes, nullptr, 0, 0},
    {"echte_boxen", &Settings::truthBoxes, nullptr, 0, 0},
    {"skelett", &Settings::skeleton, nullptr, 0, 0},
    {"namen", &Settings::names, nullptr, 0, 0},
    {"schwelle_cm", nullptr, &Settings::thresholdCm, 0.1f, 20.0f},
    {"kamera_drehung", nullptr, &Settings::yaw, -3.2f, 3.2f},
    {"kamera_neigung", nullptr, &Settings::pitch, -0.2f, 1.5f},
    {"kamera_abstand", nullptr, &Settings::distance, 2.0f, 40.0f},
};

std::wstring filePath() { return besideExe(L"inspector_einstellungen.ini"); }

void apply(Settings& s, const Field& f, const std::string& value) {
    if (f.flag) {
        if (value == "0" || value == "1") s.*f.flag = value == "1";
        return;
    }
    char*       end = nullptr;
    const float v   = std::strtof(value.c_str(), &end);
    if (end != value.c_str() && *end == '\0' && std::isfinite(v) && v >= f.lo && v <= f.hi) s.*f.number = v;
}

} // namespace

void loadSettings(Settings& s) {
    std::ifstream in(filePath());
    std::string   line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        for (const Field& f : kFields)
            if (line.compare(0, eq, f.key) == 0) apply(s, f, line.substr(eq + 1));
    }
}

// Erst vollständig daneben schreiben, dann ersetzen: Ein Abbruch lässt die alte Datei heil.
bool saveSettings(const Settings& s) {
    const std::wstring path = filePath(), temp = path + L".tmp";
    std::ofstream out(temp, std::ios::trunc);
    out << "# Einstellungen des Inspectors\n";
    for (const Field& f : kFields) {
        out << f.key << '=';
        if (f.flag) out << (s.*f.flag ? 1 : 0);
        else        out << s.*f.number;
        out << '\n';
    }
    out.close();
    if (out.good() && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(temp.c_str());
    return false;
}
