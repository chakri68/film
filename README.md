# Virtual darkroom

Open it at **https://film.chakri.me**. It runs in the browser, and photos never leave your computer.

A browser darkroom that turns a RAW photograph into a simulated negative and print. See `film-spec.md` for the design and `docs/phase-2-report.md` for the current state. It has exposure, push and pull, print and filter controls, undo and redo, five-band test strips, side-by-side comparison, an inspector that follows one spot from light to print, two colour variants of its film, a light-table view of the negative, metering from a grey spot, five exposures side by side, camera noise reduction for RAW files, HDR highlights and wide colours from phone JPEGs, saved recipes, a live preview with grain, drawn at the screen's own pixels, close-ups that draw individual grains, and full-size prints as JPEG, 16-bit TIFF or PNG. All film and paper data is synthetic.

    tools/setup.sh            # toolchain and dependencies, kept in this folder
    tools/fetch_fixtures.sh   # public RAW test files
    tools/test.sh             # build and test everything
    cd web && npm run dev     # open the darkroom

For a full-size print from the command line, which uses every core:

    build-native/core/darkroom reference profiles PHOTO.dng RECIPE.json 16 OUT.ppm

To change a synthetic profile, edit `tools/make_profiles.py`, then:

    python3 tools/make_profiles.py profiles
    build-native/core/darkroom calibrate profiles

| Folder | Contents |
| --- | --- |
| `core/` | C++ engine, RAW decoder, command line, browser bindings, native tests |
| `profiles/` | Synthetic stock, paper, enlarger and developer, with provenance |
| `.github/` | Publishes `main` to the site above |
| `web/` | Interface, worker, browser tests |
