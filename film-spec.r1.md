# Night photography in a virtual darkroom

**Product and engineering specification · Revision 1**

Build a browser-based darkroom that turns a RAW photograph into a developed negative and then a photographic print. The photographer chooses a stock, exposes, develops and prints. The research engine is the reference. A faster model offers an explicitly labelled approximation. Desktop is a fallback if browser limits compromise the work.

## First photograph

A friend outside a Bengaluru tea stall after rain. A warm bulb hangs just above their head. A cool fluorescent tube lights the shop. Across the road a red tail lamp reflects in the asphalt. Half their face falls into shadow.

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

**Proposed defaults.** Start with Pixel 8 DNGs and a 35mm still gate. Use an original tungsten-balanced negative called Night 500T, guided by published cinema-film measurements. The name indicates a design target, without a certified speed or a claim of matching Kodak stock. Pair it with an original colour photographic paper viewed under D50. A projected cinema print is a separate later option. Keep processing local, with no accounts or photo uploads.

The first milestone is a complete small print from one RAW file. The research release requires validated comparisons, uncertainty reports and reproducible experiments. A slow renderer by itself does not qualify.

## Photographer experience

Open to a large photograph on a neutral charcoal surround. Keep four steps visible in a narrow rail. Use a contact sheet beneath the image for comparisons. Preserve pan and zoom between stages. Support keyboard adjustment, undo, redo, reset and side-by-side inspection. No artificial waiting for development.

1. **Choose a stock.** Open a RAW file and see dimensions, processing warnings and a neutral reference. Select Night 500T. Explain its intended lighting and show a sample under tungsten and mixed light. Start with a fixed tungsten interpretation, keeping the original light colours where the capture permits. Offer as-shot and manual alternatives. A second daylight-balanced stock comes after the baseline works.
2. **Expose.** Drag from −5 to +5 EV in thirds. Compare −2, −1, 0, +1 and +2 EV as virtual brackets with the same print settings. Mark unrecoverable capture clipping separately from print clipping. Allow metering off a selected neutral patch. Never auto-normalise every thumbnail.
3. **Develop.** Choose normal, push one or pull one. Mark synthetic processes as experimental. View the orange negative on a light table, then lock it. Changing upstream settings creates a new negative version. Keep the original accessible.
4. **Print.** Choose paper, make a five-band test strip in half-stop increments and click a band to set enlarger exposure. Adjust cyan, magenta and yellow filtration with a neutral reset. More exposure darkens the paper. Pin two prints from one negative and switch between them instantly once cached. Use a fixed surround for judgements.
5. **Finish.** Inspect a 1:1 crop in Reference quality. Export an sRGB JPEG or a 16-bit TIFF with its colour profile and an optional recipe. Strip GPS by default. Confirm before overwriting. A print is a simulation of viewed paper, not a printer-specific proof.

### The decisive comparison

Hold framing and illumination fixed. Underexpose by one stop and push one. Compare with normal exposure and development, then compare with an underexposed normal negative compensated at the enlarger. Match the face brightness manually. Inspect the dark cheek, bulb and road. The differences should be explainable from the intermediate exposures, density curves and grain statistics. If all three controls produce the same brightness shift, the demo fails.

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

### Exposure contract

Anchor a synthetic 18% grey patch at zero relative stops. A change of one stop doubles linear exposure before the film response. A metered scene may need a manual offset to place grey. Camera ISO describes the source, while the chosen virtual stock describes the target. Do not multiply exposure by the source ISO a second time. An exposure index change affects metering only if the user enables that link.


## From light to a negative

### 1. Define the film gate

Start with a 36 × 24 mm still frame. Fit the source inside it without stretching or silently cropping. A 4:3 landscape image uses 32 × 24 mm by default. Show the exposed dimensions. Apply user crops after exposure unless the user explicitly reframes the source on the gate. This distinction matters because cropping a negative enlarges the grain.

Use micrometres on film for grain and optical radii. At 6,000 pixels across 36 mm, a pixel spans 6 µm. On a 1,500-pixel preview the same pixel footprint spans 24 µm. Integrate over the output footprint. Never enlarge the physical grains just to keep them visible in thumbnails.

### 2. Estimate layer exposure

The Fast path maps XYZ through a fitted three-row matrix to effective red-, green- and blue-sensitive layer exposures. Fit against a declared illuminant and training spectra where available. Document out-of-domain colours and count negative predictions before flooring at the log boundary. Treat this as a three-layer approximation to a more complex emulsion.

The spectral path estimates a nonnegative spectrum consistent with the input tristimulus values, using a smooth basis and an assumed illuminant. Integrate the product of scene spectrum and layer sensitivity over wavelength. Use a 380–780 nm grid at 5 nm spacing initially. Convert log sensitivities to linear values, match energy or photon units and record unknown tails. Verify the integral against a finer grid. Flag narrow-band LEDs and saturated signs as weak cases. Retain multiple plausible spectra in experiments to estimate ambiguity.

### 3. Scatter light before development

Model a narrow optical spread and a wider reflected halo in linear exposure. Start with a per-layer mixture of the direct signal and a normalised broad convolution. The mixing fraction represents the effective scattered share. A less effective backing can increase it. Fit per-channel radii and weights from point sources. A warmer halo must follow these weights. Do not paint a red outline onto finished edges.

Use mirrored boundaries for the initial implementation and document the off-frame approximation. Include convolution support around each tile. Fit the combined edge response once to avoid counting the same blur twice.

### 4. Develop

For each layer compute log10 of relative exposure with a small positive floor. Start with monotone cubic interpolation through exposure–density knots. Clamp at explicit lower and upper asymptotes. Expose toe, straight-line slope and shoulder through constrained edits to the knots. Save the resulting curves.

Red-sensitive layers principally produce cyan dye, green produces magenta and blue produces yellow. Fit effective dye amounts jointly with the readout model. Published densitometer channel readings include dye overlap and measurement filters. Do not insert them directly as pure dye concentrations and then add the overlap again.

A process preset specifies the curves and any fitted interlayer effects. A push or pull changes the response at fixed exposure. Supply synthetic variants as such. Only offer calibrated minutes and degrees for a measured process series. Keep interlayer coupling off until there is test data or a deliberately named experimental model.

### 5. Form texture

For the fast path, generate seeded, spatially correlated fields in film coordinates. Use a fitted density-dependent amplitude and channel covariance. Normalise variance after filtering, constrain dye amounts to be nonnegative and correct for mean bias near the bounds. Preserve the same latent pattern across slider movements. Re-rolling the film changes only the seed.

For the slow reference, distribute grain centres in continuous film space with a seeded spatial point process. Draw radii from a bounded calibrated distribution. For a toy activation model use p = 1 − exp(−kH) at local exposure H, with heterogeneous sensitivities k. Compare a fixed random threshold for each grain against p. Integrate developed footprints over pixel areas. For colour, distinguish activations from visible dye clouds. Fit the ensemble mean to the response curve. Never apply two full tone responses by passing already developed grain density through that curve again.

### 6. Store the negative and read it back

Store a lossless float representation of three dye amounts, film coordinates, stock fingerprint and base model. An optional diagnostic scanner uses effective channel densities from a nonnegative dye mixing matrix plus base density. The spectral reader uses D(λ) = Dbase(λ) + Σ aᵢ dᵢ(λ), where dᵢ are dye spectra and aᵢ their amounts. In either case transmission is 10 raised to −D. Include base fog and orange mask exactly once.

For a diagnostic scan, integrate transmitted scanner light against sensor responses or use the effective channel approximation. Measure clear base with the same reader, normalise, convert to relative density and apply a fixed positive rendering curve and colour transform. Keep automatic per-frame contrast off during comparisons. Provide a light-table view of transmitted colour before inversion.

For a print, pass enlarger light through the negative, apply filtration and print exposure, then integrate against paper sensitivities. Model paper density and reflected light under a chosen viewing illuminant. More enlarger exposure should darken the developed positive print. This branch starts at the negative, never at the finished scan.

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
2. **Halo separation.** Shoot isolated point lights with bracketed unsaturated short exposures and a dark frame. Measure the digital lens contribution separately. Fit radius and energy against matched film reference profiles by channel. Compare a weak backing, a strong backing and zero added scattering. Test the same model on reflections. For clipped lights show a lower-bound warning. Any guessed highlight extension is an opt-in experiment.
3. **Grain convergence.** Begin with a 512 × 512 crop including a uniform wall and sharp edge. Draw marked particles with position, depth, radius and sensitivity from a fixed seed. Bin in film space and query intersecting neighbours. Compare 4, 16 and 64 footprint samples with identical underlying grains. Repeat across eight seeds. Track mean density, variance, spatial spectra and runtime. Increase samples until two successive refinements change mean density by less than 0.005 and variance by less than 3% on test patches. Report failures. These are proposed numerical tolerances.
4. **Development chemistry.** First isolate a single emulsion on a uniform step wedge. Model developer availability c, remaining activated sites a, inhibitor b and formed dye y on a grid with depth. Start with the following deliberately simplified kinetics.

       r = k(T) c a / (1 + β b)
       ∂a/∂t = −r
       ∂c/∂t = Dc ∇²c − ν r
       ∂b/∂t = Db ∇²b + η r − μ b
       ∂y/∂t = q r

   Use dimensionless concentrations, seconds and micrometres. The diffusion coefficients are in µm²/s. Define initial a from exposed sites, initial c and b from the selected bath model and y = 0. Hold bath concentration at the top, let inhibitor escape at the bath, impose zero flux at the base and use periodic sides for uniform tests. Couple layers by continuity of flux. Use bounded reaction updates and implicit diffusion. Log mass balance including boundary exchange. Test zero exposure, no developer, exhausted sites and timestep and grid halving. For nonuniform crops, expand boundaries until the interior converges. Never process each tile as an isolated bath.

   Fit against multiple development times, then predict a withheld time and edge profile. Compare with ordinary curves. Unknown proprietary chemistry makes these effective parameters. Do not expose time or temperature as predictive controls without measurements. Keep kinetics separate from the default reference until it beats the simpler baseline on held-out evidence.
5. **Print response.** Calibrate a neutral wedge and colour patches under one enlarger and viewing condition. Store separate paper response and paper white. Evaluate the same negative with changed filtration. If paper measurements are unavailable, use a clearly synthetic paper and publish its parameters.
6. **Ablation.** Swap one reference stage at a time for its Fast equivalent on identical inputs. Freeze exposure, print settings and stochastic realisation wherever comparable. Compare mean colour after spatial averaging, halo profiles, shadow variance, spatial spectra, runtime and peak memory. Never rank independent grain realisations by pixel error alone.

### What stays uncertain

A stock datasheet constrains responses under specified processes. It cannot uniquely identify crystal populations, dye-cloud geometry, internal optical paths or reaction rates. Keep a parameter ledger with measured, digitised, fitted, assumed and artistic values. Record confidence intervals or plausible ranges and test sensitivity. If several parameter sets fit equally well, retain the ambiguity.


## Browser architecture

Use TypeScript, React and a dedicated Web Worker. Build a portable C++ core with Emscripten for WebAssembly and a native command-line target for tests. Prototype RAW decoding with LibRaw. Test the actual DNG payload before committing to that decoder. Keep decoder, renderer, UI and file export behind separate interfaces. Python notebooks can fit profiles and analyse test runs offline.

- **Import** transfers a file buffer to the worker. Return a manifest, warnings and a scene handle. Keep image buffers off the main thread. For unsupported phone files, test another compatible decoder or a local native converter. An explicitly tagged scene-linear TIFF fixture can unblock engine work. It does not pass the DNG import gate.
- **Render** accepts scene handle, immutable recipe, film-space region, resolution, quality, seed and job ID. Emit stage progress, completed tiles, timing, peak allocations and warnings. Cancel between bounded chunks. Discard stale job IDs.
- **Cache** decoded scene → layer exposures → developed negative → print. Hash only inputs affecting each node. Print filtration must never trigger grain generation. Exposure edits reuse the random field. Keep negative handles independent of preview resolution and identify approximate previews.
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
  "gateMm": [36, 24],
  "fit": "contain",
  "stock": "night-500t@1",
  "exposureEV": -1,
  "process": "push-one-experimental@1",
  "seed": 84217,
  "print": {"paper": "colour-paper@1", "exposureEV": 0.5, "filterCMY": [0, 0, 0], "view": "D50"},
  "render": {"quality": "reference", "development": "curves", "samples": 16, "output": "sRGB"}
}
```

The example uses a placeholder hash. Persist decoder version, resolved white balance, profile hashes, crop, spectral basis, solver settings, sampling algorithm and backend in a resolved render manifest. Reject malformed units, missing wavelength ranges, nonfinite values and unversioned curves. Store filtration as base-10 optical density multipliers on declared unit filter spectra.

### Browser decision gate

Test on a 16 GB laptop in desktop Chromium and Firefox. Log OS, CPU, browser and input dimensions. Targets below are provisional engineering budgets, not measured performance.

| Test | Initial target |
| --- | --- |
| Open real Pixel DNG and one conventional Bayer RAW | Correct orientation, neutral colour and no silent unsupported operations |
| Warm Fast edits at 1,280 px long edge | 95th percentile under 500 ms over 30 edits |
| Cancel while rendering | UI remains responsive, worker acknowledges within 1 s |
| Reference crop | 512 × 512 finishes with progress and repeatable output |
| Full 12 MP render | Three consecutive exports without a crash, peak engine allocation under 1.5 GiB |

If Fast misses latency, first reduce proxy dimensions and cache print transforms. If full Reference cannot finish reliably after bounded tiling, retain the browser for editing and provide the native renderer for full exports using the same project. If RAW support or local file access still makes that workflow fragile, package the same UI with a native desktop backend. Slow but stable reference rendering is acceptable.


## How to judge the result

### Controlled tests

| Fixture | Required observation |
| --- | --- |
| Grey wedge from −8 to +8 stops in half stops | Raw exposure doubles per stop before saturation. Mean negative density rises monotonically for the baseline stock with grain disabled. The positive recovers the correct order. |
| Known density slab | A density of 1 transmits 10% and 2 transmits 1%, within 0.00001 absolute error. |
| Uniform fields at five exposure levels | Record mean, variance, cross-channel covariance and radial power spectrum across multiple seeds. Grain must not introduce a visible repeating tile or drift in the declared mean domain. |
| Bright pinhole and slanted edge | Measure halo radius, colour and edge response. Disabling scatter removes the added halo. A uniform field stays uniform. |
| Same frame rendered in whole and in tiles | Identical stochastic sample positions. Maximum absolute difference below 0.0001 in normalised display RGB on the reference backend. Test edges and corners. |
| Fixed negative, changed output settings | Negative hash stays identical. A new development setting invalidates the negative. |
| Corrupt file, unsupported layout, absent calibration | Actionable error or explicit approximation. Source bytes stay untouched. |

### Real photographs

Build a small set of consented or self-shot scenes. Include brown skin in window light, white cotton in direct sun, wet roads with mixed LED lighting, a face under tungsten, green foliage against sky and a nearly featureless wall. Keep at least one scene per lighting family out of tuning. Inspect fit-to-screen images and matched physical crops separately.

For a real stock comparison, photograph a static chart, grey card and textured subject with digital and film cameras from matched viewpoints. Bracket at −2, −1, 0, +1 and +2 stops. Record lens, light, filtration, stock batch, processing and scan settings. Request fixed scanner settings with automatic corrections disabled when possible. If only finished lab scans exist, describe the target as that stock–lab combination. For the main print branch, compare physical prints under a controlled D50 booth or measure their reflected patch colours. A lab scan alone cannot validate paper rendering.

Fit exposure and neutral balance on the calibration set once. Report held-out median and 95th percentile ΔE00 under a common viewing transform, neutral wedge errors, edge response, grain spectra and representative failures. Compare against an ordinary colour transform with a tone curve. Run blind preference and reference-matching questions separately. If there are no paired measurements, release as an original look and leave reproduction accuracy unclaimed.

## Delivery sequence

| Phase | Deliverable | Exit condition |
| --- | --- | --- |
| 0 · Feasibility | Browser worker, native test runner, synthetic wedge and real RAW fixtures | Verify the decode path and memory budget before building the polished UI. |
| 1 · First print | One stock, one normal process, one paper, deterministic exposure and print controls | Render a 1,024 px night print, save the recipe and reproduce it. Changing filtration preserves negative identity. |
| 2 · Reference | Spectral exposure, scattering, stochastic grains, spectral paper, inspector | Convergence report on crops and an end-to-end full-resolution export. |
| 3 · Fast | Fitted layer response, approximate scatter, correlated grain, cached print transforms | Publish side-by-side crops and stage timings. Flag conditions where Fast departs visibly. |
| 4 · Darkroom release | Second stock, process variants, contact sheet, test strips, undo, export and offline checks | Complete the decisive comparison and browser gate. Reopen a project on a clean machine. |
| 5 · Research extension | Depth-resolved kinetics, calibration captures, optional cinema print projection | Publish held-out results, failures and parameter provenance. Promote only validated models. |

Start implementation with a synthetic wedge and one real night DNG through the same browser renderer. Keep all profiles versioned from the first commit. Do not wait for physical film scans to build the pipeline. Reserve claims of fidelity to a named film for paired tests.

## Reference material for implementation

- [MDN on cross-origin isolation](https://developer.mozilla.org/en-US/docs/Web/API/Window/crossOriginIsolated) for browser threading capabilities.
- [Kodak 2383 technical data](https://www.kodak.com/content/products-brochures/motion-picture/KODAK-VISION-Color-Print-Film-2383-3383-technical-information.pdf) for a future transmissive motion-picture print. Do not substitute these curves for reflective photographic paper.

- [Adobe DNG documentation](https://helpx.adobe.com/in/camera-raw/desktop/dng-and-file-formats/digital-negative.html) for the container and colour processing rules. Use the version corresponding to each fixture.
- [Google Research on HDR+ bracketing](https://research.google/blog/hdr-with-bracketing-on-pixel-phones/) for the distinction between sensor frames and computational captures. Inspect the supplied file before drawing conclusions about its processing.
- [Kodak Professional Portra 400, E-4050](https://kodakprofessional.com/sites/default/files/2025-07/e4050.pdf) and [Kodak Vision3 500T, H-1-5219](https://www.kodak.com/content/products-brochures/motion-picture/KODAK-VISION3-5219-7219-technical-information.pdf) for examples of sensitometry, spectral data and test conditions. Keep still and cinema processing conditions separate.
- [Newson et al., Realistic Film Grain Rendering](https://www.ipol.im/pub/art/2017/192/) for a stochastic rendering reference. A convincing grain pattern alone does not validate a chemical model.
- [Spektrafilm](https://github.com/andreavolpato/spektrafilm) for comparison with an existing spectral pipeline. Review code and data licences separately before reusing anything. A comparison renderer is not ground truth.

For each imported curve retain the source, revision, page, units, observer or measurement filters, illuminant, process, digitisation method and estimated uncertainty. Record redistribution status. Use original synthetic curves in distributed fixtures until reuse rights are clear.

