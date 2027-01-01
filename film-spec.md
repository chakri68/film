# Night photography in a virtual darkroom

**Product and engineering specification · Revision 2**

Build a browser-based darkroom that turns a RAW photograph into a developed negative and then a photographic print. The photographer chooses a stock, exposes, develops and prints. The research engine is the reference. A faster model offers an explicitly labelled approximation. Desktop is a fallback if browser limits compromise the work.

## First photograph

A friend outside a late-night street stall after rain, in any city. A warm bulb hangs just above their head. A cool fluorescent tube lights the shop. Across the road a red tail lamp reflects in the asphalt. Half their face falls into shadow.

The bulb should have a bright core and a restrained warm fringe. Its reflection should pick up a weaker glow according to its exposure. Keep the colour difference between the two light sources and the texture of the darker cheek. The road should feel black until you notice the wet surface. Grain should be easiest to judge in a patch of wall viewed large. A white shirt against a dark wall should not acquire a conspicuous red border.

Reject the look if every light gets an identical ring, shadows turn uniformly teal, faces become orange, black becomes grey haze or the texture swims during exposure changes. Dust, scratches, fake borders and light leaks stay outside the first release.

## Scope and decisions

| User choice | Product consequence |
| --- | --- |
| Cinematic night photography | Test mixed lighting, specular highlights, saturated LEDs and deep shadows first. |
| Research depth even when slow | Build a reproducible spectral and stochastic reference, with experimental development chemistry and convergence tests. |
| Physics-based fallback | Compare the two models on the same crop. Show which stages differ. |
| Browser first | Run locally in a worker. Use a native build of the same core if browser feasibility tests fail. |
| Stock → exposure → development → print | Keep physical parameters in research tools. The main interface uses photographic controls. |

### Three independent parts

Configure, version and report these separately. No part may silently change another.

| Part | Covers | Photography default | Research default |
| --- | --- | --- | --- |
| Reconstruction | Estimating the scene from imperfect capture: clipped highlights, sensor noise, spectra | Estimated | Measured |
| Simulation | Film gate, scatter, development, grain, enlarger and paper | Selected stock and paper | Same |
| Interpretation | Balance choice, exposure, process, filtration, display rendering | Display optimised | Print proof |

**Proposed defaults.** Start with Pixel 8 DNGs and a 35mm still gate. Use an original tungsten-balanced negative called Night 500T, guided by published cinema-film measurements. The name indicates a design target, without a certified speed or a claim of matching Kodak stock. Pair it with an original colour photographic paper viewed under D50. A projected cinema print is a separate later option. Keep processing local, with no accounts or photo uploads.

The first milestone is a complete small print from one RAW file. The research release requires validated comparisons, uncertainty reports and reproducible experiments. A slow renderer by itself does not qualify.

## Photographer experience

Open to a large photograph on a neutral charcoal surround. Keep four steps visible in a narrow rail. Use a contact sheet beneath the image for comparisons. Preserve pan and zoom between stages. Support keyboard adjustment, undo, redo, reset and side-by-side inspection. No artificial waiting for development.

1. **Choose a stock.** Open a RAW file and see dimensions, processing warnings and a neutral reference. Select Night 500T. Explain its intended lighting and show a sample under tungsten and mixed light. Start with a fixed tungsten interpretation, keeping the original light colours where the capture permits. Offer as-shot and manual alternatives. Show the highlight mode and how much of the frame is clipped. A second daylight-balanced stock comes after the baseline works.
2. **Expose.** Drag from −5 to +5 EV in thirds. Compare −2, −1, 0, +1 and +2 EV as virtual brackets with the same print settings. Mark unrecoverable capture clipping separately from print clipping. Allow metering off a selected neutral patch. Never auto-normalise every thumbnail.
3. **Develop.** Choose normal, push one or pull one. Mark synthetic processes as experimental. View the orange negative on a light table, then lock it. Changing upstream settings creates a new negative version. Keep the original accessible.
4. **Print.** Choose paper, make a five-band test strip in half-stop increments and click a band to set enlarger exposure. Zero exposure and zero filtration mean the calibrated print baseline, and the neutral reset returns there. Adjust cyan, magenta and yellow filtration as offsets. More exposure darkens the paper. Pin two prints from one negative and switch between them instantly once cached. Use a fixed surround for judgements. Switch between Display optimised and Print proof without recalculating the print.
5. **Finish.** Inspect a 1:1 crop in Reference quality. Export an sRGB JPEG or a 16-bit TIFF with its colour profile and an optional recipe. Strip GPS by default. Confirm before overwriting. A print is a simulation of viewed paper, not a printer-specific proof.

### The decisive comparison

Hold framing and illumination fixed. Underexpose by one stop and push one. Compare with normal exposure and development, then compare with an underexposed normal negative compensated at the enlarger. Match the face brightness manually. Inspect the dark cheek, bulb and road. The differences should be explainable from the intermediate exposures, density curves and grain statistics. If all three controls produce the same brightness shift, the demo fails. With synthetic process curves this demonstrates internal consistency only. It is not evidence that a real stock behaves this way.

### Quality controls

Use Fast for live changes and Reference for a selected crop or full frame. Default final export to Reference with time and memory estimates from a sample tile. Let the user explicitly choose Fast. Never change final quality silently. A cancelled render leaves the last complete image available. A small inspector identifies the active approximations, seed, capture limitations and current stage. Hide model editing behind a separate developer tool.


## What the engine can know

A RAW file records sensor responses. Many spectra can give the same response. Treat the reconstructed scene as an estimate and preserve the original capture alongside it. Clipped highlights, previous denoising, lens flare and burst merging all limit what the simulation can infer. Never put a percentage on realism without a defined experiment.

### Input contract

1. Inspect the actual image payload, active area, orientation, CFA pattern or linear planes, bit depth, black and white levels, camera profile, as-shot neutral, crop, gain information and decoder capabilities. Ignore embedded JPEG previews for rendering.
2. Assign every correction to exactly one owner. If the decoder already applied linearisation, black subtraction, gain maps, demosaicing or white balance, record it and skip that step downstream. Reject unsupported required operations with a useful explanation.
3. For mosaic input, correct raw samples before demosaicing. For linear DNGs, skip mosaicing operations. Preserve channel clipping masks. Expose a warning if prior computational processing is possible or unknown. Never assume a phone DNG contains one untouched sensor exposure.
4. Convert camera colour through a verified profile to floating-point scene-linear XYZ with a declared white point. Preserve values above one and signed intermediate values. Disable automatic brightness, display curves, creative profiles and sharpening. Keep capture neutralisation separate from artistic warming and cooling. Without a trustworthy illuminant estimate, label the result relative to the selected white balance.
5. Cache the scene and metadata. Make a neutral reference rendering through a documented display transform for comparison. For fixed tungsten balance, use the selected reference illuminant instead of neutralising the scene twice. A missing profile may use an explicitly selected approximate transform, with that choice saved. Never silently treat camera RGB as sRGB.

### Highlight contract

Halo energy scales with source exposure, and a clipped bulb supplies only a lower bound. Clipping some channels before others also gives false colour after white balance. Resolve clipping before neutralisation is applied to the pixels, and keep the clipping mask through every mode.

| Mode | Behaviour |
| --- | --- |
| Measured | Preserve recorded values and flag clipping. Report halos from clipped sources as lower bounds. Never invent colour from partly clipped channels. |
| Estimated | Extend highlights conservatively from surviving channels and neighbouring pixels. When all channels clip, use a declared extension cap in stops. Store the added exposure as a separate map and offer an off switch. |
| Bracketed | Merge aligned RAW exposures into a wider scene-linear range. Report motion, misalignment and any remaining clipping. Planned after the single-file path works. |

Default to Estimated for photography and Measured for experiments. An estimated bulb is a plausible value, never a measurement. Test Estimated on synthetic scenes with known values clipped at several levels, and report error in recovered energy and halo profile. A companion capture app for brackets is a possible later project and outside this release.

### Capture noise and optics

- **Noise.** The RAW already contains shot noise, read noise and possibly computational denoising. Adding grain on top combines two imaging systems. Estimate signal and per-pixel uncertainty from the DNG noise profile or a fitted camera model. Estimated mode may apply conservative noise reduction before film exposure. Measured mode applies none. Save the residual and check that the darker cheek keeps its texture. If the noise model is missing or the file is already denoised, warn and skip the step.
- **Lens.** Flare, diffraction, aberrations, scatter and vignetting are already in the capture. Correct only what has a trusted profile, with one owner per correction. Do not claim to remove flare. Film scatter is an added emulsion effect and must not be fitted to include the camera lens. Warn that a visible lens glow and a virtual halo can stack.

### Exposure contract

Anchor a synthetic 18% grey patch at zero relative stops. A change of one stop doubles linear exposure before the film response. A metered scene may need a manual offset to place grey. Camera ISO describes the source, while the chosen virtual stock describes the target. Do not multiply exposure by the source ISO a second time. An exposure index change affects metering only if the user enables that link.

### Print baseline contract

Every combination of stock, normal process, enlarger, paper and paper process needs a versioned print calibration. It stores the enlarger spectrum, baseline CMY filtration, baseline exposure, grey target, paper white and maximum density. Zero filtration on the enlarger would leave the orange mask uncorrected, so user values are offsets from this baseline.

Derive the baseline by printing a normally exposed, normally developed 18% grey patch. The proposed aim is a neutral patch reflecting 18% relative to paper white under D50. Solve filtration and exposure together, then freeze them.

Keep the baseline fixed when film is underexposed, overexposed, pushed or pulled. Process variants use the calibration of their stock's normal process. Recalibrating per frame or per process would hide the effects being compared. A missing calibration is an error, not a reason to substitute another one.


## From light to a negative

### 1. Define the film gate

Start with a 36 × 24 mm still frame. Fit the source inside it without stretching or silently cropping. A 4:3 landscape image uses 32 × 24 mm by default. Show the exposed dimensions. Apply user crops after exposure unless the user explicitly reframes the source on the gate. This distinction matters because cropping a negative enlarges the grain.

Use micrometres on film for grain and optical radii. At 6,000 pixels across 36 mm, a pixel spans 6 µm. On a 1,500-pixel preview the same pixel footprint spans 24 µm. Integrate over the output footprint. Never enlarge the physical grains just to keep them visible in thumbnails.

Declare four quantities independently: source image resolution, physical film dimensions, simulation resolution and final print size with its output resolution. Never derive one silently from another. Finer simulation resolves grain, not scene detail the sensor missed. Mark output sampling beyond the source resolution as interpolated.

### 2. Estimate layer exposure

The Fast path maps XYZ through a fitted three-row matrix to effective red-, green- and blue-sensitive layer exposures. Fit against a declared illuminant and training spectra where available. Document out-of-domain colours and count negative predictions before flooring at the log boundary. Treat this as a three-layer approximation to a more complex emulsion.

The spectral path estimates a nonnegative spectrum consistent with the input tristimulus values, using a smooth basis and an assumed illuminant. Integrate the product of scene spectrum and layer sensitivity over wavelength. Use a 380–780 nm grid at 5 nm spacing initially. Convert log sensitivities to linear values, match energy or photon units and record unknown tails. Verify the integral against a finer grid. Flag narrow-band LEDs and saturated signs as weak cases. Retain multiple plausible spectra in experiments to estimate ambiguity.

### 3. Scatter light before development

Model a narrow optical spread and a wider reflected halo in linear exposure. Start with a per-layer mixture of the direct signal and a normalised broad convolution. The mixing fraction represents the effective scattered share. A less effective backing can increase it. Fit per-channel radii and weights from point sources. A warmer halo must follow these weights. Do not paint a red outline onto finished edges.

Scatter is linear in exposure. Compute it once at 0 EV and multiply by the exposure factor, so exposure edits do not repeat the convolution. Apply the log floor after this multiplication.

Use mirrored boundaries for the initial implementation and document the off-frame approximation. Include convolution support around each tile. Fit the combined edge response once to avoid counting the same blur twice.

### 4. Develop

For each layer compute log10 of relative exposure with a small positive floor. Start with monotone cubic interpolation through exposure–density knots. Clamp at explicit lower and upper asymptotes. Expose toe, straight-line slope and shoulder through constrained edits to the knots. Save the resulting curves.

Red-sensitive layers principally produce cyan dye, green produces magenta and blue produces yellow. Fit effective dye amounts jointly with the readout model. Published densitometer channel readings include dye overlap and measurement filters. Do not insert them directly as pure dye concentrations and then add the overlap again.

A process preset specifies the curves and any fitted interlayer effects. A push or pull changes the response at fixed exposure. Supply synthetic variants as such. Each preset also specifies the grain development terms below and its own fog, so tone and texture change together. Only offer calibrated minutes and degrees for a measured process series. Keep interlayer coupling off until there is test data or a deliberately named experimental model.

### 5. Form texture

For the fast path, generate seeded, spatially correlated fields in film coordinates. Use an amplitude and channel covariance fitted per process as well as density, so a push changes texture even at matched density. Normalise variance after filtering, constrain dye amounts to be nonnegative and correct for mean bias near the bounds. Preserve the same latent pattern across slider movements. Re-rolling the film changes only the seed.

For the slow reference, distribute grain centres in continuous film space with a seeded spatial point process. Draw radii from a bounded calibrated distribution. For a toy activation model use p = 1 − exp(−kH) at local exposure H, with heterogeneous sensitivities k. Compare a fixed random threshold for each grain against p. This describes exposure only. Development is a second stage. Integrate developed footprints over pixel areas. For colour, distinguish activations from visible dye clouds. Fit the ensemble mean to the response curve. Never apply two full tone responses by passing already developed grain density through that curve again.

Model development as a conditional probability with its own fixed threshold for each grain:

    P(developed) = P(activated | H) · P(develops | activated, process)
    r_cloud = f(process, emulsion)

Keep activation parameters k unchanged across processes, because exposure happens before development. Set the normal process below full development so a push has headroom. With both thresholds fixed, a stronger push only adds developed grains to the same pattern. Let the conditional probability depend on grain size or activation level if one constant cannot fit the curve family. Keep process fog in the base term and count it once.

The first implementation found two limits. The toy activation law cannot follow a sharp toe, because it rises only in proportion to exposure. Requiring several absorbed quanta per grain, four by default, fixes that. Process curves must also share the shoulder position of the normal curve. A push that saturates at a lower exposure would need normally developed grains to disappear.

Fit k across all processes jointly, with development terms and dye yield per process, so each ensemble mean matches its characteristic curve. Do not assume larger dye clouds explain all added graininess. Test contrast, dye density, cloud size and spatial correlation separately. In time the process may become time, temperature and developer concentration, but only with measurements. These equations are hypotheses awaiting calibration.

### 6. Store the negative and read it back

Store a lossless float representation of three dye amounts, film coordinates, stock fingerprint and base model. An optional diagnostic scanner uses effective channel densities from a nonnegative dye mixing matrix plus base density. The spectral reader uses D(λ) = Dbase(λ) + Σ aᵢ dᵢ(λ), where dᵢ are dye spectra and aᵢ their amounts. In either case transmission is 10 raised to −D. Include base fog and orange mask exactly once. The mask is used up as cyan and magenta dye forms, so give those dyes net spectra with small negative lobes in blue and green. A fixed mask with unmasked dyes turns yellow and orange light pink. Check that total density never falls below zero.

For a diagnostic scan, integrate transmitted scanner light against sensor responses or use the effective channel approximation. Measure clear base with the same reader, normalise, convert to relative density and apply a fixed positive rendering curve and colour transform. Keep automatic per-frame contrast off during comparisons. Provide a light-table view of transmitted colour before inversion.

For a print, pass enlarger light through the negative, apply filtration and print exposure, then integrate against paper sensitivities. Model paper density and reflected light under a chosen viewing illuminant. More enlarger exposure should darken the developed positive print. This branch starts at the negative, never at the finished scan.

### 7. Show the print on a screen

A reflective density of 2.0 returns 1% of the light, about 25 of 255 when encoded directly in sRGB. Whether that looks grey depends on the display, surround and adaptation. Offer two renderings of the same stored print.

| Mode | Behaviour |
| --- | --- |
| Print proof | Preserve the paper's white and black under the declared viewing illuminant and level. |
| Display optimised | Scale paper white to display white and map paper black to zero luminance in linear light. Remove black as light of the paper-white colour, so a neutral print grey stays neutral and the paper black keeps its slight tint. Add no other contrast or colour change. |

Default to Display optimised for photography and Print proof for research. Record the mode in every export. For both, compute XYZ under D50, apply the mode, adapt from D50 to the sRGB D65 white with a declared transform such as Bradford, then map gamut. Adapt exactly once. Changing mode must not change the print hash.

Apply display gamut mapping and the output transfer function once at the end. Embed the correct colour profile. Dither only on quantisation.

## Research programme

Keep three claims separate. A model may be numerically converged, visually preferred or predictive of film measurements. Report each independently. The first research question is which extra physical detail materially changes a night print at normal viewing size.

| Stage | Reference | Fast |
| --- | --- | --- |
| Light | Constrained spectral reconstruction and uncertainty samples | Fitted transform per illuminant and stock |
| Optics | Layer-dependent direct and reflected spread, measured kernels where available | Small mixture of normalised separable kernels |
| Emulsion | Discrete marked grains with correlated dye clouds | Density-conditioned correlated texture |
| Development | Calibrated sensitometry, with a separate experimental kinetics solver | Interpolated characteristic curves per process |
| Print | Spectral enlarger, paper response and reflected light | Sampled colour transform built from the selected print model |

### Experiments in order

1. **Known light.** Feed the core synthetic spectra directly. Compare a smooth source and a narrow-band source engineered to produce similar camera responses. Render both through the virtual stock. Then reconstruct from the same three-channel observation and record lost distinctions. Use a measured camera response when available, otherwise label the camera synthetic. Do not claim exact LED colour recovery from RAW.
2. **Halo separation.** Shoot isolated point lights with bracketed unsaturated short exposures and a dark frame. Measure the digital lens contribution separately. Fit radius and energy against matched film reference profiles by channel. Compare a weak backing, a strong backing and zero added scattering. Test the same model on reflections. Run fits in Measured mode with unclipped data only. Then clip the same captures artificially and measure how well Estimated mode recovers the halo.
3. **Grain convergence.** Begin with a 512 × 512 crop including a uniform wall and sharp edge. Draw marked particles with position, depth, radius and sensitivity from a fixed seed. Bin in film space and query intersecting neighbours. Compare 4, 16 and 64 footprint samples with identical underlying grains. Repeat across eight seeds. Track mean density, variance, spatial spectra and runtime. Increase samples until two successive refinements change mean density by less than 0.005 and variance by less than 3% on test patches. Report failures. These are proposed numerical tolerances. Repeat for normal and push at equal exposure and at matched mean density, to show whether the push changes texture beyond its tone curve.
4. **Development chemistry.** First isolate a single emulsion on a uniform step wedge. Model developer availability c, remaining activated sites a, inhibitor b and formed dye y on a grid with depth. Start with the following deliberately simplified kinetics.

       r = k(T) c a / (1 + β b)
       ∂a/∂t = −r
       ∂c/∂t = Dc ∇²c − ν r
       ∂b/∂t = Db ∇²b + η r − μ b
       ∂y/∂t = q r

   Use dimensionless concentrations, seconds and micrometres. The diffusion coefficients are in µm²/s. Define initial a from exposed sites, initial c and b from the selected bath model and y = 0. Hold bath concentration at the top, let inhibitor escape at the bath, impose zero flux at the base and use periodic sides for uniform tests. Couple layers by continuity of flux. Use bounded reaction updates and implicit diffusion. Log mass balance including boundary exchange. Test zero exposure, no developer, exhausted sites and timestep and grid halving. For nonuniform crops, expand boundaries until the interior converges. Never process each tile as an isolated bath.

   Fit against multiple development times, then predict a withheld time and edge profile. Compare with ordinary curves. Unknown proprietary chemistry makes these effective parameters. Do not expose time or temperature as predictive controls without measurements. Keep kinetics separate from the default reference until it beats the simpler baseline on held-out evidence.
5. **Print response.** Calibrate a neutral wedge and colour patches under one enlarger and viewing condition. Store separate paper response and paper white. Evaluate the same negative with changed filtration. If paper measurements are unavailable, use a clearly synthetic paper and publish its parameters. Published paper spectra may guide its shape, but a missing exposure–density curve must be measured or labelled assumed.
6. **Ablation.** Swap one reference stage at a time for its Fast equivalent on identical inputs. Freeze exposure, print settings and stochastic realisation wherever comparable. Compare mean colour after spatial averaging, halo profiles, shadow variance, spatial spectra, runtime and peak memory. Never rank independent grain realisations by pixel error alone.

### What stays uncertain

A stock datasheet constrains responses under specified processes. It cannot uniquely identify crystal populations, dye-cloud geometry, internal optical paths or reaction rates. Keep a parameter ledger with measured, digitised, fitted, assumed and artistic values. Record confidence intervals or plausible ranges and test sensitivity. If several parameter sets fit equally well, retain the ambiguity.

### Profile deliverables

Phase 0 produces these versioned files. The engine cannot start without them.

| File | Contents |
| --- | --- |
| `night-500t.json` | Layer sensitivities, characteristic curves, dye spectra, base and mask, scatter, grain |
| `colour-paper.json` | Paper sensitivities, exposure–density curves, dye spectra, paper white, maximum density |
| `enlarger.json` | Lamp spectrum and unit CMY filter spectra |
| `developer.json` | Normal, push and pull presets: curve references, development terms, fog, cloud size |
| `print-calibration.json` | Print baseline for the stock, enlarger and paper above |
| `profile-provenance.json` | Source, units, uncertainty, rights and class for every parameter |

Class each parameter as measured, digitised, fitted, assumed or artistic. First versions may be largely assumed, provided they say so. Derive the print calibration with the engine instead of typing it in.


## Browser architecture

Use TypeScript, React and a dedicated Web Worker. Build a portable C++ core with Emscripten for WebAssembly and a native command-line target for tests. Prototype RAW decoding with LibRaw. Test the actual DNG payload before committing to that decoder. Keep decoder, renderer, UI and file export behind separate interfaces. Python notebooks can fit profiles and analyse test runs offline.

- **Import** transfers a file buffer to the worker. Return a manifest, warnings and a scene handle. Keep image buffers off the main thread. For unsupported phone files, test another compatible decoder or a local native converter. Finished JPEG, PNG and WebP pictures may be opened for judging the look, always marked approximate and matched to their own white balance. An explicitly tagged scene-linear TIFF fixture can unblock engine work. It does not pass the DNG import gate.
- **Render** accepts scene handle, immutable recipe, film-space region, resolution, quality, seed and job ID. Emit stage progress, completed tiles, timing, peak allocations and warnings. Cancel between bounded chunks. Discard stale job IDs.
- **Cache** decoded scene → reconstructed scene → layer exposures → scattered exposures at 0 EV → developed negative → print → display rendering. Hash only inputs affecting each node. Print filtration must never trigger grain generation. Exposure edits reuse the random field. Keep negative handles independent of preview resolution and identify approximate previews.
- **Memory** starts at 256 × 256 output tiles with expanded optical support. A 12 MP × 81 wavelength float32 buffer alone occupies about 3.9 GB. Stream spectral bands or integrate basis coefficients per tile and discard intermediate spectra. Generate particles on demand from global film coordinates, layer and seed. Never store the whole grain population. Stream large exports where possible.
- **Portability** starts with single-threaded WASM in a worker. Enable shared-memory parallelism only after detecting cross-origin isolation and platform support. Keep a CPU path if WebGPU is absent. Optimise after profiling. Test CPU and accelerated results against the same fixtures.
- **Privacy** bundles all assets locally. No pixel data, filenames, EXIF or derived thumbnails leave the device. No analytics. Verify after app load with network disabled and a network request audit. Let users explicitly save a project or clear local caches.

### Reproducible project

A recipe references immutable profile versions. Export a portable bundle containing permitted profiles and hashes alongside the JSON. Keep the RAW external by default. Relink by content hash on reopen. Warn on missing profiles instead of substituting the newest version.

```json
{
  "schemaVersion": 1,
  "engineVersion": "0.1.0",
  "source": {"sha256": "<computed on import>", "profile": "capture-v1", "balance": "tungsten"},
  "reconstruction": {"highlights": "estimated", "maxExtensionEV": 3, "noise": "estimated"},
  "gateMm": [36, 24],
  "fit": "contain",
  "stock": "night-500t@1",
  "exposureEV": -1,
  "process": "push-one-experimental@1",
  "seed": 84217,
  "print": {"paper": "colour-paper@1", "enlarger": "enlarger@1", "calibration": "print-calibration@1", "exposureEV": 0.5, "filterCMY": [0, 0, 0], "sizeMm": [254, 169], "view": "D50"},
  "render": {"quality": "reference", "development": "curves", "samples": 16, "display": "display-optimised", "output": "sRGB"}
}
```

The example uses a placeholder hash, and its three-stop extension cap is a starting value to tune. Print `exposureEV` and `filterCMY` are offsets from the named calibration. Persist decoder version, resolved white balance, profile hashes, crop, spectral basis, solver settings, sampling algorithm and backend in a resolved render manifest. Reject malformed units, missing wavelength ranges, nonfinite values and unversioned curves. Store filtration as base-10 optical density multipliers on declared unit filter spectra.

### Browser decision gate

Test on a 16 GB laptop in desktop Chromium and Firefox. Log OS, CPU, browser and input dimensions. Targets below are provisional engineering budgets, not measured performance.

| Test | Initial target |
| --- | --- |
| Open real Pixel DNG and one conventional Bayer RAW | Correct orientation, neutral colour and no silent unsupported operations |
| Print-only slider preview, warm cache | 95th percentile under 33 ms over 100 edits |
| Exposure slider preview, warm cache | 95th percentile under 100 ms over 100 edits |
| Settled Fast preview at 1,280 px long edge | 95th percentile under 500 ms over 100 edits |
| Cancel while rendering | UI remains responsive, worker acknowledges within 1 s |
| Reference crop | 512 × 512 in under 30 s, with progress and repeatable output |
| Full Reference export, native multithreaded | Under 5 minutes preferred for 12 MP |
| Full 12 MP render | Three consecutive exports without a crash, peak engine allocation under 1.5 GiB |

Slider previews may use a smaller proxy while dragging, then settle at full preview size. Label the proxy as approximate.

A 12 MP frame holds about 48 Reference crops. At 30 s per crop it would take about 24 minutes, so the five-minute goal needs roughly five times that throughput. Benchmark browser and native on the same frame before choosing a default route. When the browser estimate is long, show it and offer native export. Never switch automatically, and never impose a hard time limit on Reference.

If Fast misses latency, first reduce proxy dimensions and cache print transforms. If full Reference cannot finish reliably after bounded tiling, retain the browser for editing and provide the native renderer for full exports using the same project. If RAW support or local file access still makes that workflow fragile, package the same UI with a native desktop backend. Slow but stable reference rendering is acceptable.


## How to judge the result

### Controlled tests

| Fixture | Required observation |
| --- | --- |
| Grey wedge from −8 to +8 stops in half stops | Raw exposure doubles per stop before saturation. Mean negative density never decreases for the baseline stock with grain disabled, and rises strictly inside its declared usable range. The positive keeps the correct order, with ties allowed at paper white and black. |
| Known density slab | A density of 1 transmits 10% and 2 transmits 1%, within 0.00001 absolute error. |
| Print baseline | A normal grey patch at zero offsets meets the calibrated aim. Pushing or underexposing leaves the calibration hash unchanged. |
| Push at fixed exposure and seed | Every grain developed normally stays developed when pushed. Added grains and the change in variance are reported. |
| Known highlights, artificially clipped | Measured mode adds no energy. Estimated mode reports its recovery error and changes only pixels with a clipped channel, before scatter. |
| Display modes | Both come from one print hash. Display optimised sends paper white to display white and paper black to zero luminance. A D50 neutral stays neutral in sRGB. |
| Uniform fields at five exposure levels | Record mean, variance, cross-channel covariance and radial power spectrum across multiple seeds. Grain must not introduce a visible repeating tile or drift in the declared mean domain. |
| Bright pinhole and slanted edge | Measure halo radius, colour and edge response. Disabling scatter removes the added halo. A uniform field stays uniform. |
| Same frame rendered in whole and in tiles | Identical stochastic sample positions. Maximum absolute difference below 0.0001 in normalised display RGB on the reference backend. Test edges and corners. |
| Fixed negative, changed output settings | Negative hash stays identical. A new development setting invalidates the negative. |
| Corrupt file, unsupported layout, absent calibration | Actionable error or explicit approximation. Source bytes stay untouched. |

### Real photographs

Build a small set of consented or self-shot scenes. Include faces across the full range of skin tones, from very light to very dark, in window light and under tungsten and coloured light. Draw scenes from different parts of the world, and never tune the look to one place or skin tone. Also include white cotton in direct sun, wet roads with mixed LED lighting, a face under tungsten, green foliage against sky and a nearly featureless wall. Keep at least one scene per lighting family out of tuning. Inspect fit-to-screen images and matched physical crops separately.

For a real stock comparison, photograph a static chart, grey card and textured subject with digital and film cameras from matched viewpoints. Bracket at −2, −1, 0, +1 and +2 stops. Record lens, light, filtration, stock batch, processing and scan settings. Request fixed scanner settings with automatic corrections disabled when possible. If only finished lab scans exist, describe the target as that stock–lab combination. For the main print branch, compare physical prints under a controlled D50 booth or measure their reflected patch colours. A lab scan alone cannot validate paper rendering.

Fit exposure and neutral balance on the calibration set once. Report held-out median and 95th percentile ΔE00 under a common viewing transform, neutral wedge errors, edge response, grain spectra and representative failures. Compare against an ordinary colour transform with a tone curve. Run blind preference and reference-matching questions separately. If there are no paired measurements, release as an original look and leave reproduction accuracy unclaimed.

## Delivery sequence

| Phase | Deliverable | Exit condition |
| --- | --- | --- |
| 0 · Feasibility | Browser worker, native test runner, synthetic wedge, real RAW fixtures and the six profile files | Verify the decode path and memory budget before building the polished UI. Profiles validate and every parameter has a provenance class. |
| 1 · First print | One stock, one normal process, one paper, print baseline, Measured and Estimated highlights, both display modes. Uses the simple models below | Render a 1,024 px night print, save the recipe and reproduce it. Changing filtration preserves negative identity. |
| 2 · Reference | Spectral exposure, scattering, stochastic grains, spectral paper, inspector | Convergence report on crops and an end-to-end full-resolution export. |
| 3 · Fast | Layer response refitted against Reference, approximate scatter, correlated grain, cached print transforms | Publish side-by-side crops and stage timings. Flag conditions where Fast departs visibly. |
| 4 · Darkroom release | Second stock, process variants, contact sheet, test strips, undo, export and offline checks | Complete the decisive comparison and browser gate. Reopen a project on a clean machine. |
| 5 · Research extension | Depth-resolved kinetics, calibration captures, optional cinema print projection | Publish held-out results, failures and parameter provenance. Promote only validated models. |
| 6 · Interface and motion | The finished experience: a four-step rail, contact sheet, pan and zoom, a visual design of its own, and the animation layer described below | A first-time user makes, compares and saves a print without help. Every action works by keyboard, touch and with reduced motion. Speed budgets from the earlier phases still hold. |

Phase 1 uses deliberately simple versions of each stage: a provisional 3 × 3 layer matrix, one normalised scatter kernel per layer, analytic characteristic curves, no grain, a colour transform sampled from the spectral enlarger and paper model, and a solved print baseline. Phase 2 replaces them with the spectral and stochastic reference. Phase 3 refits the Fast models against it.

### Phase 6: interface and motion

This is the last phase, so that it dresses working tools and not promises. It changes how the darkroom looks and feels and never what it prints.

**Interface**

- Replace the long settings column with the rail of four steps from the photographer experience: stock, expose, develop, print. Show one step at a time and keep the others one click away.
- Show locked negatives and kept prints as pictures on a contact sheet beneath the print.
- Pan and zoom smoothly from the whole print to single grains, and keep the position between steps.
- Give the first visit a sample photograph and a short guided print. Write empty, loading and error states with the same care as the rest.
- Work on phones and tablets as well as desktops. Meet WCAG 2.2 AA.

**Motion**

- Every animation explains a change: the print sinks into the developer as a new negative appears, the negative is laid on the light table, a test strip is uncovered band by band, a locked negative slides into its sleeve, a picked print comes forward.
- Motion never delays a result. It starts at once, lasts at most 300 ms, can be interrupted, and shows the finished picture as soon as it exists. Longer motion only accompanies real work, such as a full-size print developing tile by tile.
- Slider movements are never animated. The print follows the hand directly.
- The print's own colours and brightness are never animated while it is being judged, and the surround stays neutral.
- Follow the system's reduced-motion setting with plain cuts that carry the same information.
- Animate position and opacity only, on the compositor, and hold 60 frames per second on the reference laptop while the engine works.

Start implementation with a synthetic wedge and one real night DNG through the same browser renderer. Keep all profiles versioned from the first commit. Do not wait for physical film scans to build the pipeline. Reserve claims of fidelity to a named film for paired tests.

## Reference material for implementation

- [MDN on cross-origin isolation](https://developer.mozilla.org/en-US/docs/Web/API/Window/crossOriginIsolated) for browser threading capabilities.
- [Kodak 2383 technical data](https://www.kodak.com/content/products-brochures/motion-picture/KODAK-VISION-Color-Print-Film-2383-3383-technical-information.pdf) for a future transmissive motion-picture print. Do not substitute these curves for reflective photographic paper.
- [Fujicolor Crystal Archive Digital Pearl data sheet](https://asset.fujifilm.com/www/us/files/2020-02/04d1bef46c15a1881cb15f3e3a9f46d1/Fujicolor_Crystal_Archive_Paper_Pearl.pdf), page 4, for the shape of reflective paper spectra. In this copy the two plots are swapped relative to their headings: the graph under "Spectral sensitivity curves" shows dye density, and the reverse. It gives no exposure–density curve and describes a paper for digital printers. Its listed target densities of 2.35 / 2.35 / 2.25 depend on equipment and chemistry.
- [Kodak Essential Reference Guide for Filmmakers](https://www.kodak.com/content/products-brochures/Film/kodak-essential-reference-guide-for-filmmakers.pdf), page 147, for the qualitative effects of a push: higher contrast, more grain, non-parallel colour curves and smoky or blue shadows. It supplies no numbers to fit.
- [darktable on highlight reconstruction](https://docs.darktable.org/usermanual/5.8/en/module-reference/processing-modules/highlight-reconstruction/) for clipped-channel colour errors and existing methods.
- [ICC registry entry for sRGB](https://registry.color.org/rgb-registry/srgb) for the D65 white point and reference viewing conditions.

- [Adobe DNG documentation](https://helpx.adobe.com/in/camera-raw/desktop/dng-and-file-formats/digital-negative.html) for the container and colour processing rules. Use the version corresponding to each fixture.
- [Google Research on HDR+ bracketing](https://research.google/blog/hdr-with-bracketing-on-pixel-phones/) for the distinction between sensor frames and computational captures. Inspect the supplied file before drawing conclusions about its processing.
- [Kodak Professional Portra 400, E-4050](https://kodakprofessional.com/sites/default/files/2025-07/e4050.pdf) and [Kodak Vision3 500T, H-1-5219](https://www.kodak.com/content/products-brochures/motion-picture/KODAK-VISION3-5219-7219-technical-information.pdf) for examples of sensitometry, spectral data and test conditions. Keep still and cinema processing conditions separate.
- [Newson et al., Realistic Film Grain Rendering](https://www.ipol.im/pub/art/2017/192/) for a stochastic rendering reference. A convincing grain pattern alone does not validate a chemical model.
- [Spektrafilm](https://github.com/andreavolpato/spektrafilm) for comparison with an existing spectral pipeline. Review code and data licences separately before reusing anything. A comparison renderer is not ground truth.

For each imported curve retain the source, revision, page, units, observer or measurement filters, illuminant, process, digitisation method and estimated uncertainty. Record redistribution status. Use original synthetic curves in distributed fixtures until reuse rights are clear.

