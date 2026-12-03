#!/usr/bin/env python3
"""GRILLE: fit small biquad cascades to the mic response tables below.

The tables are hand-read approximations of published, manufacturer-style frequency
response charts (relative to 1 kHz, far field, on axis). They are character targets,
not measurements of any specific unit. Output: src/engine/FlavorTables.h
"""
import numpy as np
from scipy.interpolate import PchipInterpolator
from scipy.optimize import least_squares

F = [30, 50, 70, 100, 150, 200, 300, 500, 700, 1000, 1500, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 10000, 12000, 15000, 18000]

SM58 = [-14, -9, -6, -4, -2, -1, -0.5, 0, 0, 0, 0.5, 1, 2.5, 4, 5, 4.5, 3, 2.5, 2.5, -1, -7, -14]
# limited inverse: low boost capped and tapered (no rumble boost), HF boost capped at +4 dB
DECOLOR = [1.0, 1.5, 2.0, 2.0, 1.2, 0.6, 0.3, 0, 0, 0, -0.5, -1, -2.5, -4, -5, -4.5, -3, -2.5, -2.0, 1.0, 4.0, 3.0]

MICS = {
 # Character targets per flavor, relative to 1 kHz. Shapes follow the published charts of the mic each
 # flavor is inspired by, with the signature feature pushed a little so the 8 flavors are clearly apart.
 #           30   50   70   100  150  200  300  500  700  1k  1.5k  2k   3k   4k   5k   6k   7k   8k  10k  12k  15k  18k
 "GLOSS":  [-5, -2.5, -1.5, -1, -1, -1.2, -1.8, -1.2, -0.4, 0, 0.5, 1.2, 2.5, 3.2, 3.5, 3.5, 3.6, 3.8, 4.5, 4.5, 2.5, -1],      # U87-style pop
 "SATIN":  [-4, -2.5, -1.5, -0.5, 0.8, 1.5, 1, 0.3, 0, 0, -0.3, -0.3, 0, 0.3, 0.6, 1.3, 2.5, 4, 6.5, 9, 9, 6],             # C800G-style R&B air
 "BOOTH":  [-4, 0, 2, 3, 3, 3, 2, 0.7, 0, 0, 0.7, 2, 4.5, 5, 4, 2.5, 1, 0, -2.5, -4.5, -8, -13],   # SM7B-style rap
 "EMBER":  [0, 1.5, 2.2, 2.5, 2.5, 2.8, 3, 2.5, 1.2, 0, -0.5, -0.7, -0.5, 0, 0.7, 0.5, 0, -1, -3, -4.5, -7, -11],  # U47-style indie tube
 "PORCH":  [0,   1,  1.5, 1.8, 1.8, 1.3, 0.7, 0.2, 0, 0, -0.5, -1, -2, -3, -4, -5, -6, -7, -8.5, -10, -13, -17],  # R-121-style ribbon
 "HALO":  [-2, -0.5, 0.8, 1.5, 1.5, 1, 0, -1, -0.7, 0, -1, -2, -3.5, -3.5, -2.5, -1, 0.5, 1.8, 3, 3.2, 2, -0.5],  # U67-style ambient
 "STAGE":  [-12, -7.5, -5, -3.5, -2.5, -2.5, -3, -2.5, -0.5, 1, 3, 4, 3.5, 4.5, 5.5, 4.5, 3, 2, 0.5, -2, -6, -11],    # MD421-style rock
 "RADIO":  [-40, -36, -30, -24, -16, -10, -4, -1, 0, 0, 3, 4, 1, -6, -14, -22, -28, -32, -40, -44, -48, -50],     # old radio / telephone mic
}

PK, LS, HS, HP, LP = 0, 1, 2, 3, 4
NAMES = {PK: "Peak", LS: "LowShelf", HS: "HighShelf", HP: "HighPass", LP: "LowPass"}

def resp(sec, f):
    t, f0, g, q = sec
    s = 1j * f / f0
    A = 10 ** (g / 40)
    if t == PK:   h = (s*s + s*A/q + 1) / (s*s + s/(A*q) + 1)
    elif t == LS: h = A * (s*s + np.sqrt(A)/q*s + A) / (A*s*s + np.sqrt(A)/q*s + 1)
    elif t == HS: h = A * (A*s*s + np.sqrt(A)/q*s + 1) / (s*s + np.sqrt(A)/q*s + A)
    elif t == HP: h = s*s / (s*s + s/q + 1)
    else:         h = 1 / (s*s + s/q + 1)
    return 20 * np.log10(np.abs(h))

def resp_digital(sec, f, fs):
    t, f0, g, q = sec
    A = 10 ** (g / 40); w0 = 2*np.pi*f0/fs; c = np.cos(w0); al = np.sin(w0)/(2*q); sA = np.sqrt(A)
    if t == PK:   b = [1+al*A, -2*c, 1-al*A]; a = [1+al/A, -2*c, 1-al/A]
    elif t == LS: b = [A*((A+1)-(A-1)*c+2*sA*al), 2*A*((A-1)-(A+1)*c), A*((A+1)-(A-1)*c-2*sA*al)]; a = [(A+1)+(A-1)*c+2*sA*al, -2*((A-1)+(A+1)*c), (A+1)+(A-1)*c-2*sA*al]
    elif t == HS: b = [A*((A+1)+(A-1)*c+2*sA*al), -2*A*((A-1)+(A+1)*c), A*((A+1)+(A-1)*c-2*sA*al)]; a = [(A+1)-(A-1)*c+2*sA*al, 2*((A-1)-(A+1)*c), (A+1)-(A-1)*c-2*sA*al]
    elif t == HP: b = [(1+c)/2, -(1+c), (1+c)/2]; a = [1+al, -2*c, 1-al]
    else:         b = [(1-c)/2, 1-c, (1-c)/2]; a = [1+al, -2*c, 1-al]
    z = np.exp(-1j*2*np.pi*f/fs)
    h = (b[0] + b[1]*z + b[2]*z*z) / (a[0] + a[1]*z + a[2]*z*z)
    return 20*np.log10(np.abs(h))

def R(sec, f, fs):
    return resp(sec, f) if fs is None else resp_digital(sec, f, fs)

grid = 40 * 2 ** (np.arange(0, 12*np.log2(16000/40) + 1) / 12)

def target(tab, floor=None):
    p = PchipInterpolator(np.log10(F), tab)
    y = p(np.log10(grid))
    return np.maximum(y, floor) if floor is not None else y

def fit(tab, types, init, floor=None, weight=None, fs=None):
    y = target(tab, floor)
    w = np.ones_like(grid) if weight is None else weight(grid, y)
    def unpack(v):
        return [(types[i], v[3*i], v[3*i+1], v[3*i+2]) for i in range(len(types))]
    def res(v):
        r = sum(R(s, grid, fs) for s in unpack(v))
        if floor is not None: r = np.maximum(r, floor)
        return (r - y) * w
    lo, hi = [], []
    for t in types:
        qlo, qhi = (0.5, 1.4) if t in (HP, LP) else (0.3, 4.0)
        lo += [25, -18, qlo]; hi += [16000 if fs is None else min(16000, 0.42*fs), 18, qhi]
    v0 = []
    for t, (f0, g0, q0) in zip(types, init): v0 += [f0, g0, q0]
    r = least_squares(res, v0, bounds=(lo, hi), x_scale='jac', max_nfev=20000)
    secs = unpack(r.x)
    err = sum(R(s, grid, fs) for s in secs)
    if floor is not None: err = np.maximum(err, floor)
    return secs, err - y, y

STD = [LS, PK, PK, PK, PK, HS]
STD_INIT = [(150, 0, .7), (300, 0, 1), (1500, 0, 1), (4000, 0, 1.5), (8000, 0, 1.5), (11000, 0, .7)]

RATES = [44100, 48000, 88200, 96000, None]
out = {fs: {} for fs in RATES}
dsec = {}
for fs in RATES:
    d, derr, _ = fit(DECOLOR, [LS, PK, PK, HS], [(120, 2, .7), (5000, -5, 1.2), (9000, -2, 2), (13000, 3, .7)], fs=fs)
    dsec[fs] = d
    flat = target(SM58) + sum(R(x, grid, fs) for x in d)
    band = (grid >= 150) & (grid <= 10000)
    print("fs %s DECOLOR max err %.2f dB, SM58+decolor 150-10k max dev %.2f dB" % (fs, np.max(np.abs(derr)), np.max(np.abs(flat[band]))))
    for name, tab in MICS.items():
        if name == "RADIO":
            secs, err, y = fit(tab, [HP, HP, LP, LP, PK, PK], [(300, 0, .7), (300, 0, .7), (3500, 0, .7), (3500, 0, .7), (1800, 3, 1), (900, 0, 1)],
                               floor=-30, weight=lambda g, y: np.where(y > -20, 1.0, 0.3), fs=fs)
        else:
            secs, err, y = fit(tab, STD, STD_INIT, fs=fs)
        out[fs][name] = secs
        print("   %-6s max err 60-14k %.2f dB" % (name, np.max(np.abs(err[(grid >= 60) & (grid <= 14000)]))))

def fl(v):
    t = "%g" % v
    return t + ("" if ("." in t or "e" in t) else ".0") + "f"

def cpp_secs(secs):
    return ", ".join("{%s, %.3ff, %.3ff, %.4ff}" % ("St::" + NAMES[t], f, g, q) for t, f, g, q in secs)

with open("src/engine/FlavorTables.h", "w") as fh:
    fh.write("#pragma once\n// GENERATED by scripts/fit_curves.py from the tables in scripts/fit_curves.py. Do not edit by hand.\n")
    fh.write("#include \"Biquad.h\"\nnamespace grl {\n")
    fh.write("inline constexpr float kCurveHz[%d] = {%s};\n" % (len(F), ", ".join(fl(f) for f in F)))
    fh.write("inline constexpr float kSm58Db[%d] = {%s};\n" % (len(F), ", ".join(fl(v) for v in SM58)))
    fh.write("inline constexpr float kDecolorDb[%d] = {%s};\n" % (len(F), ", ".join(fl(v) for v in DECOLOR)))
    fh.write("inline constexpr float kMicDb[8][%d] = {\n" % len(F))
    for name, tab in MICS.items(): fh.write("  {%s}, // %s\n" % (", ".join(fl(v) for v in tab), name))
    fh.write("};\n")
    fh.write("// rate index: 0 = 44.1k, 1 = 48k, 2 = 88.2k, 3 = 96k (fitted on the digital RBJ filters at that rate), 4 = analog fit (other rates)\n")
    fh.write("inline constexpr Section kDecolor[5][4] = {\n")
    for fs in RATES: fh.write("  {%s},\n" % cpp_secs(dsec[fs]))
    fh.write("};\n")
    fh.write("inline constexpr Section kFlavorEq[5][8][6] = {\n")
    for fs in RATES:
        fh.write(" { // %s\n" % fs)
        for name, secs in out[fs].items(): fh.write("  {%s}, // %s\n" % (cpp_secs(secs), name))
        fh.write(" },\n")
    fh.write("};\n}\n")
print("wrote src/engine/FlavorTables.h")
