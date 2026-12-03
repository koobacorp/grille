#pragma once
// GRILLE: the 8 mic flavors. Names are original; "inspiredBy" is only a description of the character.
#include <cstdint>

namespace grl {

enum class Sat { Tube, Transformer, Solid, LoFi };

struct FlavorInfo {
    const char* name;        // UI name
    const char* genre;       // what it is for
    const char* inspiredBy;  // the kind of mic the curve is modelled on
    const char* blurb;       // one line for the UI
    uint32_t colour;         // ARGB, high contrast on black
    Sat sat;                 // preamp drive colour
    float baseDrive;         // built-in preamp colour at Drive 0 (0..1); 0 = clean (bit-transparent shaper)
    float proximity;         // how strongly Distance changes the low end (pressure-gradient amount)
};

inline constexpr int kNumFlavors = 8;
inline constexpr FlavorInfo kFlavors[kNumFlavors] = {
    { "GLOSS", "Pop",     "large-diaphragm FET studio condenser", "clean, bright, polished",       0xFFFFD400, Sat::Transformer, 0.00f, 0.80f },
    { "SATIN", "R&B",     "airy tube-style vocal condenser",    "silky, airy top end",           0xFFFF5FD2, Sat::Transformer, 0.00f, 0.80f },
    { "BOOTH", "Rap",     "broadcast dynamic",                    "thick, upfront, tight",         0xFFFF3B3B, Sat::Solid,       0.00f, 1.00f },
    { "EMBER", "Indie",   "vintage tube condenser",                "warm, round, a little vintage", 0xFFFF9A2E, Sat::Tube,        0.08f, 0.90f },
    { "PORCH", "Folk",    "active ribbon",                       "soft, natural, never harsh",    0xFF9BE15D, Sat::Transformer, 0.00f, 1.30f },
    { "HALO",  "Ambient", "vintage tube condenser",                "dreamy, open, smooth",          0xFF4FD8FF, Sat::Tube,        0.06f, 0.85f },
    { "STAGE", "Rock",    "large dynamic",                       "punchy mids that cut through",  0xFFB48CFF, Sat::Solid,       0.00f, 1.00f },
    { "RADIO", "Lo-fi",   "old radio / telephone mic",                        "thin, gritty, vintage",         0xFFE8E2C8, Sat::LoFi,        0.35f, 0.70f },
};

inline constexpr int kNumLowCuts = 6;
inline constexpr const char* kLowCutNames[kNumLowCuts] = { "Off", "60 Hz", "80 Hz", "100 Hz", "120 Hz", "150 Hz" };
inline constexpr float kLowCutHz[kNumLowCuts] = { 0.f, 60.f, 80.f, 100.f, 120.f, 150.f };

} // namespace grl
