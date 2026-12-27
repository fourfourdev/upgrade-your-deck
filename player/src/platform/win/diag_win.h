// Aufnahme eines Controllers unter Windows: hört MIDI und HID nur mit und führt durch die Schritte aus diagnose\steps.txt.
#pragma once
#include <atomic>
#include <string>

// part = Teil des MIDI-Namens, leer = der erste passende. Ergebnis liegt in data\diagnose\DATUM_NAME.
// free: ohne Schritte, in beliebiger Reihenfolge; zu jeder Nachricht erscheint der Name aus der Controller-Datei.
int diagnose_run(const std::string& part, const std::string& root, const std::string& data, std::atomic<bool>& quit, bool free = false);
