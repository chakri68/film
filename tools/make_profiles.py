#!/usr/bin/env python3
"""Generate the original synthetic profiles. Standard library only.

Every curve here is an authored shape, not a copy of a manufacturer's data.
print-calibration.json is written by `darkroom calibrate`, not by this script.
Usage: make_profiles.py OUTPUT_DIR
"""
import json, math, pathlib, sys

WL = list(range(380, 781, 5))

# The curves, dyes and sensitivities below were tuned together by tools/colour-retune ("natural") so that
# greys stay neutral and surface colours, skin included, keep their hue. Change one and greys will tint.
BALANCE = (0.951, 1.162, 0.737, 0.364)  # film red, film blue gamma; paper cyan, yellow shoulder

def r(x): return float(f"{x:.6g}")
def bump(peak, left, right, amp=1.0):
    return [amp * math.exp(-0.5 * ((w - peak) / (left if w < peak else right)) ** 2) for w in WL]
def add(*xs): return [r(sum(v)) for v in zip(*xs)]
def flat(v): return [v] * len(WL)
def planck(t):
    f = lambda nm: (nm * 1e-9) ** -5 / (math.exp(1.4387769e-2 / (nm * 1e-9 * t)) - 1)
    return [r(f(w) / f(560)) for w in WL]
def softplus(x): return x + math.log1p(math.exp(-x)) if x > 0 else math.log1p(math.exp(x))
def s_curve(x, gamma, x0, x1, w):
    return gamma * w * (softplus((x - x0) / w) - softplus((x - x1) / w))
def knots(lo, hi, step, fn):
    n = round((hi - lo) / step)
    xs = [round(lo + i * step, 6) for i in range(n + 1)]
    base = fn(xs[0])
    return {"logH": xs, "dye": [r(fn(x) - base) for x in xs]}

def curves(gamma, shift, balance=BALANCE):
    # Development moves the toe but not the shoulder: exposure is over before it starts.
    # order: red-, green-, blue-sensitive layer
    per = [(balance[0], 0.0), (1.0, 0.0), (balance[1], 0.0)]
    return [knots(-3.4, 3.6, 0.1, lambda x, g=g, s=s: s_curve(x, gamma * g, -1.45 + shift + s, 2.5, 0.17))
            for g, s in per]

stock = {
    "schema": "stock@1", "id": "night-500t@1", "wavelengths": {"start": 380, "step": 5, "count": 81},
    "balance": {"illuminant": "blackbody", "kelvin": 3200},
    "sensitivity": [add(bump(650, 30, 20)), add(bump(550.9, 26, 18)), add(bump(450, 30, 18))],
    "curves": {"normal": curves(0.55, 0.0), "push-one": curves(0.66, -0.12), "pull-one": curves(0.46, 0.08)},
    "usableLogH": [-1.5, 2.4],
    # Net absorption. Orange masking couplers are used up as cyan and magenta dye forms, so the
    # negative lobes cancel (slightly overcorrect) those dyes' unwanted blue and green absorption.
    "dye": [add(bump(690, 56.5, 60), bump(545, 30, 30, -0.16), bump(450, 45, 35, 0)),
            add(bump(545, 37.1, 30), bump(460, 40, 24, -0.286)),
            add(bump(445, 40, 34))],
    "base": add(flat(0.07), bump(440, 60, 45, 1.1), bump(540, 30, 35, 0.336)),
    "scatter": {"coreSigmaUm": [4.0, 3.0, 2.5], "haloSigmaUm": [90.0, 60.0, 40.0], "haloShare": [0.035, 0.010, 0.002]},
    "vivid": {"coupling": 0.2},
    # Fast grains are larger and give more dye, but draw on a short supply, so grain is strongest in the
    # shadows, as published curves for colour negative film show. Pairs run from the fastest to the slowest grains.
    "grain": {"hits": 4, "radiusUm": [[1.5, 0.9], [1.4, 0.85], [1.7, 1.05]],
              "dyePerGrain": [[2.923, 0.04871], [2.679, 0.04464], [4.932, 0.08219]], "logSigma": 0.3, "maxRadiusRatio": 2.0,
              "starvation": [20, 10]},
}
# For sunlight and flash. The same dyes, mask and paper as Night 500T, so both print alike, with its own light balance,
# a little more contrast, finer grain and less glow. The name is a design target, not a certified speed.
DAY_BALANCE = (0.943, 1.162)  # red and blue gamma
daylight = {**stock, "id": "day-160d@1",
    "balance": {"illuminant": "blackbody", "kelvin": 5500},
    # Tuned under daylight by tools/colour-retune/daylight.cpp.
    "sensitivity": [add(bump(651, 36, 20)), add(bump(551.5, 20, 15)), add(bump(447.1, 30, 15))],
    "curves": {"normal": curves(0.60, 0.0, DAY_BALANCE), "push-one": curves(0.72, -0.12, DAY_BALANCE), "pull-one": curves(0.50, 0.08, DAY_BALANCE)},
    "scatter": {"coreSigmaUm": [3.2, 2.4, 2.0], "haloSigmaUm": [80.0, 55.0, 35.0], "haloShare": [0.015, 0.005, 0.001]},
    "grain": {**stock["grain"], "radiusUm": [[r(0.85 * v) for v in pair] for pair in stock["grain"]["radiusUm"]],
              "dyePerGrain": [[r(0.45 * v) for v in pair] for pair in stock["grain"]["dyePerGrain"]]},
}
paper = {
    "schema": "paper@1", "id": "colour-paper@1", "wavelengths": stock["wavelengths"],
    # Green and blue layers are faster to offset the orange mask and tungsten lamp.
    "sensitivity": [add(bump(695, 28, 18)), add(bump(548, 22, 16, 9.886)), add(bump(475, 35, 14, 31.48))],
    "curves": [knots(-1.8, 1.8, 0.05, lambda x, e=e: s_curve(x, 2.75, -0.42, e, 0.09)) for e in (BALANCE[2], 0.46, BALANCE[3])],
    "dye": [add(bump(654.9, 47.7, 55), bump(440, 40, 50, 0.059)),
            add(bump(547.2, 37.4, 29.9), bump(420, 40, 40, 0.091)),
            add(bump(445, 45, 35.2))],
    "base": [r(0.05 + 0.03 * math.exp(-(w - 380) / 25)) for w in WL],
}
enlarger = {
    "schema": "enlarger@1", "id": "enlarger@1", "wavelengths": stock["wavelengths"],
    "lamp": planck(3200),
    "lens": {"sigmaUm": 2.5},
    "filters": {"cyan": add(bump(680, 55, 80)), "magenta": add(bump(545, 32, 32)), "yellow": add(bump(440, 55, 32))},
}
developer = {
    "schema": "developer@1", "id": "developer@1",
    "presets": {
        "normal": {"curve": "normal", "experimental": False, "developFraction": 0.75, "cloudScale": 1.0, "fogDye": [0.0, 0.0, 0.0]},
        "push-one": {"curve": "push-one", "experimental": True, "developFraction": 0.90, "cloudScale": 1.08, "fogDye": [0.02, 0.02, 0.03]},
        "pull-one": {"curve": "pull-one", "experimental": True, "developFraction": 0.62, "cloudScale": 0.95, "fogDye": [0.0, 0.0, 0.0]},
    },
}
A = lambda path, units, note, cls="assumed", unc="not quantified": {
    "path": path, "class": cls, "units": units, "uncertainty": unc, "source": note, "rights": "original to this project"}
provenance = {"schema": "provenance@1", "files": {
    "night-500t.json": [
        A("/wavelengths", "nm", "Grid set by the specification"),
        A("/balance", "K", "Nominal tungsten design balance", "artistic"),
        A("/sensitivity", "relative, energy, linear", "Authored Gaussian lobes, widths and peaks tuned for surface colour"),
        A("/curves", "log10 exposure relative to 18% grey; dye amount", "Authored toe-line-shoulder function", "artistic"),
        A("/usableLogH", "log10 exposure", "Read from the authored curves"),
        A("/dye", "density per unit dye amount", "Authored net lobes including loss of masking coupler, tuned for surface colour"),
        A("/base", "density", "Authored base plus orange mask"),
        A("/scatter", "um; share of exposure", "Placeholder until Experiment 2"),
        A("/vivid", "share of the log exposure difference", "Chosen by eye on 18 photographs for the vivid variant. Not a measured interlayer effect", "artistic"),
        A("/grain", "quanta; um; dye amount x um^2; log-normal sigma", "Authored so grain is visible at full size and changes with exposure in the way, not by the amounts, of the published granularity curves of Kodak 5219 (H-1-5219). Not a measured granularity", "artistic")],
    "colour-paper.json": [
        A("/wavelengths", "nm", "Grid set by the specification"),
        A("/sensitivity", "relative, energy, linear", "Authored lobes; peak positions loosely typical of colour paper"),
        A("/curves", "log10 exposure relative to calibration; dye amount", "Authored. No published exposure-density curve was available", "artistic"),
        A("/dye", "density per unit dye amount", "Authored lobes"),
        A("/base", "density", "Authored paper white")],
    "enlarger.json": [
        A("/wavelengths", "nm", "Grid set by the specification"),
        A("/lamp", "relative energy", "Planck's law at an assumed 3200 K"),
        A("/lens", "um on film", "Assumed blur of the enlarger lens"),
        A("/filters", "density at unit filtration", "Authored unit filters")],
    "developer.json": [A("/presets", "fraction; scale; dye amount", "Synthetic process variants, uncalibrated")],
    "print-calibration.json": [
        A("/aimReflectance", "fraction of paper white", "Aim set by the specification", "artistic"),
        A("/exposureLog10", "log10", "Solved by the engine", "fitted", "solver residual only"),
        A("/filterCMY", "density", "Solved by the engine", "fitted", "solver residual only"),
        A("/paperWhiteXYZ", "XYZ, perfect diffuser Y = 1", "Computed by the engine", "fitted", "follows from inputs"),
        A("/paperBlackXYZ", "XYZ, perfect diffuser Y = 1", "Computed by the engine", "fitted", "follows from inputs"),
        A("/maxDensity", "visual density above paper white", "Computed by the engine", "fitted", "follows from inputs"),
        A("/residual", "XYZ", "Solver residual", "fitted", "exact")],
}}
night = provenance["files"]["night-500t.json"]
provenance["files"]["day-160d.json"] = [{**e, **{
    "/balance": {"source": "Nominal daylight design balance, as a black body"},
    "/scatter": {"source": "Authored smaller than in Night 500T, as for a still film with stronger halation protection. Not measured"},
    "/vivid": {"source": "As chosen for Night 500T"},
    "/grain": {"source": "Night 500T with 0.85 of the radius and 0.45 of the dye per grain, for a slower film. Not a measured granularity"},
}.get(e["path"], {})} for e in night]
provenance["files"]["print-calibration-day-160d.json"] = provenance["files"]["print-calibration.json"]
out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
for name, data in {"night-500t.json": stock, "day-160d.json": daylight, "colour-paper.json": paper, "enlarger.json": enlarger,
                   "developer.json": developer, "profile-provenance.json": provenance}.items():
    (out / name).write_text(json.dumps(data, indent=1) + "\n")
