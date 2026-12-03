#pragma once
// GRILLE: RBJ-cookbook biquads (double coefficients and state) and their exact magnitude response.
#include <cmath>
#include <complex>

namespace grl {

enum class St { Peak, LowShelf, HighShelf, HighPass, LowPass, Identity };
struct Section { St type; float hz; float db; float q; };

struct Coefs {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    static Coefs identity() { return {}; }
    // Exact digital magnitude response in dB at frequency hz.
    double magDb(double hz, double fs) const {
        const double w = 2.0 * M_PI * hz / fs;
        const std::complex<double> z1 = std::polar(1.0, -w), z2 = z1 * z1;
        const auto h = (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
        return 20.0 * std::log10(std::max(std::abs(h), 1e-12));
    }
    double magSq(double hz, double fs) const { return std::pow(10.0, magDb(hz, fs) / 10.0); }
};

inline Coefs design(const Section& s, double fs) {
    Coefs c;
    if (s.type == St::Identity) return c;
    const double f0 = std::min((double)s.hz, 0.49 * fs);
    const double A = std::pow(10.0, s.db / 40.0), w0 = 2.0 * M_PI * f0 / fs;
    const double cw = std::cos(w0), al = std::sin(w0) / (2.0 * std::max(0.05, (double)s.q)), sA = std::sqrt(A);
    double b0, b1, b2, a0, a1, a2;
    switch (s.type) {
        case St::Peak:      b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A; break;
        case St::LowShelf:  b0 = A * ((A + 1) - (A - 1) * cw + 2 * sA * al); b1 = 2 * A * ((A - 1) - (A + 1) * cw);
                            b2 = A * ((A + 1) - (A - 1) * cw - 2 * sA * al); a0 = (A + 1) + (A - 1) * cw + 2 * sA * al;
                            a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - 2 * sA * al; break;
        case St::HighShelf: b0 = A * ((A + 1) + (A - 1) * cw + 2 * sA * al); b1 = -2 * A * ((A - 1) + (A + 1) * cw);
                            b2 = A * ((A + 1) + (A - 1) * cw - 2 * sA * al); a0 = (A + 1) - (A - 1) * cw + 2 * sA * al;
                            a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - 2 * sA * al; break;
        case St::HighPass:  b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; break;
        case St::LowPass:   b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al; break;
        default: return c;
    }
    c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0; c.a1 = a1 / a0; c.a2 = a2 / a0;
    return c;
}

// Transposed direct form II, one channel.
struct BiquadState {
    double z1 = 0, z2 = 0;
    inline double tick(const Coefs& c, double x) {
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return y;
    }
    void flush() { if (std::abs(z1) < 1e-25) z1 = 0; if (std::abs(z2) < 1e-25) z2 = 0; }
    void reset() { z1 = z2 = 0; }
};

} // namespace grl
