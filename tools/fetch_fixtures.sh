#!/usr/bin/env bash
# Download the public RAW test files and check their contents.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p fixtures/raw && cd fixtures/raw
G=https://storage.googleapis.com/hdrplusdata
get() { [ -f "$1" ] || { curl -fSL -o "$1.part" "$2" && mv "$1.part" "$1"; }; }
get hdrplus-0006_20160721_220618_556-merged.dng $G/20171106/results_20171023/0006_20160721_220618_556/merged.dng &
get hdrplus-0006_20160723_203435_899-merged.dng $G/20171106/results_20171023/0006_20160723_203435_899/merged.dng &
get hdrplus-0006_20160722_115157_431-frame0.dng $G/20171106_subset/bursts/0006_20160722_115157_431/payload_N000.dng &
# Night and lamplight: a city, a car park, a bar, a study and a portrait.
for n in 0047_20160609_133132_746 33TJ_20150731_214303_007 33TJ_20150606_224837_294 9bf4_20150824_210544_967 6FHF_20150307_215759_906; do
  get hdrplus-$n-merged.dng $G/20171106/results_20171023/$n/merged.dng &
done
# A Pixel 8 Pro in daylight, CC BY 4.0, https://zenodo.org/records/15933943. The site sometimes refuses for a while.
get pixel8pro-PXL_20250709_150255952.dng 'https://zenodo.org/records/15933943/files/PXL_20250709_150255952.RAW-02.ORIGINAL.dng?download=1' &
get nasa-iss042e297200.NEF https://raw.githubusercontent.com/letmaik/rawpy/main/test/iss042e297200.NEF &
wait
sha256sum -c ../SHA256SUMS
