// rekordbox-Stick lesen: export.pdb (Tracks, Ordner, Playlists) und ANLZ-Dateien (Beatgrid, Cues, Waveforms).
#pragma once
#include <functional>
#include <map>
#include "../util.h"

struct TrackInfo {
    uint32_t id = 0;
    std::string title, artist, key, path, anlz, art;    // Pfade relativ zum Stick, UTF-8
    std::string root, stick;                            // Ordner und Kennung des Sticks, von dem er stammt; steckt inzwischen ein anderer, bleibt das hier
    double bpm = 0;
    int dur = 0;                                        // Sekunden
    std::string added;                                  // Tag, an dem er in die Sammlung kam, 2026-02-13, leer = unbekannt
};
struct Node { uint32_t id = 0, parent = 0, sort = 0; bool folder = false; std::string name; std::vector<uint32_t> tracks; };

struct Beat { uint16_t n, bpm100; uint32_t ms; };
struct Cue { int hot = 0, type = 1; uint32_t ms = 0, loop_ms = 0; bool memory = false, colored = false; uint8_t code = 0, r = 0, g = 0, b = 0; };
struct Anlz { std::vector<Beat> beats; Bytes pwv4, pwv5, pwv6, pwv7; std::vector<Cue> cues; bool whole = false; };     // whole: .DAT und .EXT waren da

class Library {
public:
    bool open(const std::string& root);
    const std::string& root() const { return root_; }
    const TrackInfo* track(uint32_t id) const { auto i = tracks_.find(id); return i == tracks_.end() ? nullptr : &i->second; }
    const std::map<uint32_t, TrackInfo>& tracks() const { return tracks_; }
    std::vector<const Node*> children(uint32_t parent) const;      // in der Reihenfolge von rekordbox
    const Node* node(uint32_t id) const { auto i = nodes_.find(id); return i == nodes_.end() ? nullptr : &i->second; }
    uint64_t stamp() const { return stamp_; }                      // Prüfsumme der export.pdb: ändert sich mit jedem Export
    void renumber(const std::function<uint32_t(TrackInfo&)>& f);
    static fs::path file(const TrackInfo& t) { return upath(t.root + t.path); }
    static Bytes cover(const TrackInfo& t, bool big);
    static Anlz anlz(const TrackInfo& t);
private:
    std::string root_;
    uint64_t stamp_ = 0;
    std::map<uint32_t, TrackInfo> tracks_;
    std::map<uint32_t, Node> nodes_;
};
Anlz read_anlz(const std::string& dat_path);      // Pfad der .DAT; .EXT und .2EX daneben
