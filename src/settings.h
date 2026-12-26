// Menüwerte des Inspectors, gespeichert in inspector_einstellungen.ini neben der Exe.
#pragma once

struct Settings {
    bool  simCamera   = false;
    bool  boxes       = true;
    bool  truthBoxes  = true;
    bool  skeleton    = true;
    bool  names       = true;
    float thresholdCm = 3.0f;
    float yaw         = 0.6f;      // freie Kamera
    float pitch       = 0.35f;
    float distance    = 11.0f;
};

// Fehlt die Datei oder ist ein Wert unbekannt oder ungültig, bleibt der bisherige Wert stehen.
void loadSettings(Settings& s);
bool saveSettings(const Settings& s);
