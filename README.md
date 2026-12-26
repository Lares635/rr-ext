# Sim und Inspector

Lernprojekt zu Prozesszugriff und Transform-Hierarchien unter Windows (C++17, Win32, D3D11, ImGui).

- **`sim.exe`** simuliert eine kleine 3D-Szene mit Transform-Hierarchien und stellt sie in einem
  dokumentierten Speicherblock bereit (`src/sim_layout.h`).
- **`inspector.exe`** liest diesen Block per `ReadProcessMemory`, ausschließlich lesend, und berechnet
  die Weltpositionen selbst. Das Ergebnis erscheint in einer eigenen 3D-Ansicht.
- **Kreuzvergleich:** Der Inspector vergleicht seine Positionen laufend mit denen der Simulation.
  Abweichungen über der Schwelle (Standard 3 cm) meldet er im Fenster, in der Konsole und in
  `inspector_fehler.log`.

Der Inspector verbindet sich nur mit der `sim.exe` aus seinem eigenen Ordner.

## Bauen

Benötigt werden Windows x64, Visual Studio mit C++-Workload, CMake ab 3.20 und Git.

ImGui liegt nicht im Repository und muss einmal geholt werden:

```powershell
git clone --depth 1 --branch v1.91.5 https://github.com/ocornut/imgui.git third_party/imgui
```

```powershell
cmake -B build -A x64
cmake --build build --config Release
```

## Starten

```powershell
.\build\Release\sim.exe
.\build\Release\inspector.exe
```

Der Inspector merkt sich Menüwerte per „Einstellungen speichern“ in `inspector_einstellungen.ini` neben
der Exe. Fehlt die Datei, gelten die Standardwerte.

Prüfung ohne Fenster, hier fünf Sekunden lang, während `sim.exe` läuft:

```powershell
.\build\Release\inspector.exe --check 5
```

Exitcode 0 bedeutet in Ordnung, 1 Abweichung über der Schwelle, 2 keine Daten. Mit `sim.exe --fault`
startet die Simulation mit einem absichtlichen Fehler von 10 cm.
