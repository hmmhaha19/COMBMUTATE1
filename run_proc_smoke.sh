#!/bin/sh
# Prozessor-Test ohne JUCE: nutzt einen kleinen Nachbau der benutzten JUCE-Schnittstellen (Tests/mock_juce).
# Er prueft Parameter, Freeze, Edit-Latching und Leech durch den echten Prozessor-Code, ersetzt aber keinen Test mit echtem JUCE.
set -e
cd "$(dirname "$0")"
tmp=$(mktemp -d)
cp ../Source/PluginProcessor.h ../Source/PluginProcessor.cpp ../Source/CombMutateDSP.h proc_stub/PluginEditor.h proc_smoke.cpp "$tmp"/
g++ -O2 -std=c++17 -Imock_juce/juce_audio_processors -Imock_juce -I"$tmp" "$tmp"/proc_smoke.cpp "$tmp"/PluginProcessor.cpp -o "$tmp"/proc_smoke
"$tmp"/proc_smoke
