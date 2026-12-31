# Virtual darkroom

A browser darkroom that turns a RAW photograph into a simulated negative and print. See `film-spec.md` for the design and `docs/phase-1-report.md` for the current state. Phase 1 makes a 1,024 px print from a RAW file, with exposure, print and filter controls and saved recipes. There is no film grain yet, and all film and paper data is synthetic.

    tools/setup.sh            # toolchain and dependencies, kept in this folder
    tools/fetch_fixtures.sh   # public RAW test files
    tools/test.sh             # build and test everything
    cd web && npm run dev     # open the darkroom

To change a synthetic profile, edit `tools/make_profiles.py`, then:

    python3 tools/make_profiles.py profiles
    build-native/core/darkroom calibrate profiles

| Folder | Contents |
| --- | --- |
| `core/` | C++ engine, RAW decoder, command line, browser bindings, native tests |
| `profiles/` | Synthetic stock, paper, enlarger and developer, with provenance |
| `web/` | Interface, worker, browser tests |
