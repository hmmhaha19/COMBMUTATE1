# Comb Mutate (Arbeitstitel)

Eigener Software-Nachbau des Konzepts "Kammfilter-Matrix x Mutationen", orientiert an der
oeffentlichen Beschreibung im Serratus-Handbuch. Es wurde kein Originalcode verwendet; der Klang
ist daher aehnlich gedacht, nicht identisch.

## Bauen (Windows)
1. Visual Studio 2022 ("Desktopentwicklung mit C++") und CMake installieren
2. `build_windows.bat` starten (baut Plugin und fuehrt den DSP-Test aus)
3. Ordner `build\CombMutate_artefacts\Release\VST3\Comb Mutate.vst3` nach
   `C:\Program Files\Common Files\VST3` kopieren

Alternativ: Projekt in ein GitHub-Repository hochladen, `.github/workflows/build-windows.yml`
baut das Plugin automatisch und stellt es als Download bereit.

## Stand

| Bereich | Stand |
|---|---|
| Signalweg: Mutation, Reverb, Etch je PRE / MID / POST | umgesetzt |
| Kaemme I-IX (Fractured Prism, Filamentum, Perpetuum, Empyrean Cascade, Oiler, Pneuma, Stochastic Automaton, Cataract, Gravity Warp) | umgesetzt (eigene Interpretation nach Handbuch) |
| Feed (bipolar), Matter, Ebb, Flow, Orbit | umgesetzt |
| Pitch ueber 10 Oktaven, C-verankert, Quantize Free/Semitone/Octave | umgesetzt |
| Etch: DJ-Filter inkl. Q und 16-Band-Filterbank (Bandabstand waechst ueber den Regelweg: Ganzton links, Quinte knapp hinter der Mitte, kleine Septime rechts; Stereo-Spreizung) | umgesetzt; die Zuordnung des Abstands zum Regelweg ist meine Lesart des Handbuchs |
| Reverb Ore / Aer (Melt, Seep) | umgesetzt (vereinfachtes FDN, Aer mit Oktav-Shimmer) |
| Mutationen I-IX (Transformer Sat, Starved Tube, Heterodyne, Plasma Arc, Strata Fold, Octave Fuzz, JPEG Codec, Waveset, Glossa) mit Rend und Bind | umgesetzt (eigene Interpretation nach Handbuch) |
| Freeze (Jog, Varispeed, Detune, Wander/Mosaic, Rot/Sustain; Kammwerte rasten im Edit-Modus ein) | umgesetzt |
| Leech (chaotisch links, organismisch rechts, elf Ziele) | umgesetzt |
| Aeolian Self-Exciter (spielt sich nach 0,5 s Stille selbst, abschaltbar) | umgesetzt |
| Clock-Modus (Host-Tempo, Verhaeltnisse x32 ... /2, Divisions/Octave/Free, Obergrenze 21,8 s; Schalter "Host Sync" koppelt vom Host-Tempo ab, dann gilt "Clock BPM") | umgesetzt |
| Mod-Bus (Huellkurvenfolger Regular/Slewed/Ping/Gate/Sidechain, Abschwaecher mit Vorzeichen auf 13 Ziele) | umgesetzt |
| Clipper am Ausgang der Etch-Filterbank (Bank Clip) | umgesetzt (Zusatz, nicht im Original) |
| Reverb: Matter faerbt die Helligkeit des Tails, Seep haengt vom Feed des Kamms ab, Melt durch die Mitte leert den Tank (sauberer Stimmwechsel Ore/Aer) | umgesetzt (eigene Lesart des Handbuchs) |

## Getestet (Tests/dsp_test.cpp, ohne JUCE)
Stabilitaet (540 Konfigurationen, Ausklingen bei Loop-Gain unter 1), Stimmung aller Kaemme,
Orbit-Crossfeed, Reverb-Tail und Aer-Oktave, Etch-Daempfung, Morph-Stetigkeit, Rechenlast sowie
je Mutation und je Kamm IV-IX eine Messung (z. B. Zuendrate des Plasma Arc, Seitenbaender des
Heterodyne, Balken-Obertoene des Empyrean, Formant-Tracker von Pneuma, Chirp-Richtung von Cataract).
Die JUCE-Huelle (Plugin-Anbindung, Oberflaeche) wurde noch nicht mit echtem JUCE kompiliert.
Der Prozessor-Code laeuft aber gegen einen Nachbau der benutzten JUCE-Schnittstellen
(`Tests/run_proc_smoke.sh`): Parameter, Freeze, Edit-Latching und Leech sind damit getestet.
Die Oberflaeche (`PluginEditor.*`) ist davon nicht abgedeckt.

## Einsatz in der DAW
- Format: VST3 (Windows, macOS, Linux), dazu AU auf macOS und eine Standalone-Anwendung. Stereo und Mono.
- Alle Regler, Schalter und Menues sind Host-Parameter (automatisierbar, werden im Projekt gespeichert).
- Nach dem Bauen den Ordner `Comb Mutate.vst3` nach `C:\Program Files\Common Files\VST3` kopieren
  und in der DAW nach neuen Plugins suchen lassen.
- Der Ausklang betraegt bis zu 10 s (Tail), ein Latenzausgleich ist nicht noetig (keine Latenz).
- Speicher: wegen der Verzoegerungen bis 22 s belegt eine Instanz etwa 30 MB bei 48 kHz (60 MB bei 96 kHz).
- Clock-Modus: Tempo kommt von der DAW (Host Sync an). Mit Host Sync aus oder ohne Host (Standalone) gilt der Parameter "Clock BPM".
- Hinweis: Das Plugin ist nicht signiert; auf macOS muss es einmalig freigegeben werden.
- Empfehlung vor dem Einsatz in Projekten: mit dem kostenlosen Validator "pluginval" pruefen.
