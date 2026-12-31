// The Volume (parameter 0, in its own units) of every program, measured on the finished plugin so that this
// plugin matches the other GreasyCratez instruments. Applied last: it replaces the Volume the bank gives, so after a
// sound change measure again and write this file again; the bank's own level step no longer decides the Volume.
// Saved projects keep their own Volume. Programs that are not listed keep the bank's. MIT, (c) 2026 GreasyCratez.
#pragma once
#include <cstring>
#include <vector>

namespace gclev
{
struct Level { const char* name; float volume; };
static const Level kLevels[] = {
    {"Solid Floor", 6.0f},
    {"Latex Snap", 1.9f},
    {"Deep Quartz", 1.5f},
    {"Saw Pedal", 3.6f},
    {"Rubber Coil", 2.2f},
    {"Thumb Press", 1.3f},
    {"Square Root", 1.8f},
    {"Growl Stone", 2.0f},
    {"Picked Flat", 3.9f},
    {"Sub Marble", 2.4f},
    {"Twin Low", -2.9f},
    {"Fretless Vein", 5.1f},
    {"Acid Shard", 6.0f},
    {"Glass Tines", -4.5f},
    {"Suitcase Glow", -5.3f},
    {"Reed Table", 1.5f},
    {"Night Lounge", -3.3f},
    {"Crystal Stage", -2.5f},
    {"Toy Felt", 1.4f},
    {"Grit Piano", -3.8f},
    {"Wide Electric", -1.5f},
    {"Ice Bell", -2.1f},
    {"Cathedral Chime", -4.1f},
    {"Music Box", 1.4f},
    {"Tubular Ray", -3.8f},
    {"Gamelan Plate", 2.0f},
    {"Frost Vibes", -0.5f},
    {"Drawn Stops", -3.7f},
    {"Perc Console", 1.3f},
    {"Half Pipes", 4.8f},
    {"Rotor Smoke", -2.0f},
    {"Chapel Reeds", 2.8f},
    {"Claw Funk", -1.2f},
    {"Pulse Clav", 6.0f},
    {"Harpsi Cut", 6.0f},
    {"Wah Splinter", 2.5f},
    {"Brass Facet", -6.5f},
    {"Soft Horns", -4.4f},
    {"Stab Section", 0.3f},
    {"Synth Brass Ray", 0.3f},
    {"Muted Cone", 1.1f},
    {"Koto Chip", -3.3f},
    {"Nylon Shard", -0.7f},
    {"Marimba Log", 3.4f},
    {"Kalimba Drop", 0.3f},
    {"Sync String", 3.1f},
    {"Echo Shards", 6.0f},
    {"Smoke Pad", 0.8f},
    {"Aurora Glass", 3.6f},
    {"Slow Crystal", -2.6f},
    {"Choir Vapor", 3.7f},
    {"Winter Bows", -4.8f},
    {"Halo Drift", 3.3f},
    {"Tuned Thump", 1.6f},
    {"Clay Toms", 0.8f},
    {"Tin Snare", 1.0f},
    {"Ice Hats", 3.6f},
    {"Data Rain", 6.0f},
    {"Formant Ghost", 3.3f},
    {"Rising Shaft", 1.5f},
};

inline std::vector<float> level(const char* name, std::vector<float> v)
{
    for (const Level& l : kLevels)
        if (!v.empty() && std::strcmp(l.name, name) == 0) { v[0] = l.volume; break; }
    return v;
}
}
