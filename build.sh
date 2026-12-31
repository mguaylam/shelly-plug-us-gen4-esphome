#!/usr/bin/env bash
# Builds dist/shelly-plug-us-gen4-esphome.zip from source.
# Needs: ESPHome 2026.12.1 (or ESPHOME=/path/to/esphome), Python 3, podman or docker.
set -euo pipefail
cd "$(dirname "$0")"
ESPHOME=${ESPHOME:-esphome}
IDF_IMAGE=docker.io/espressif/idf:v6.1.1
ENGINE=$(command -v podman || command -v docker)

"$ESPHOME" version | grep -q '2026\.12\.1$' || { echo "ESPHome 2026.12.1 is required" >&2; exit 1; }
"$ESPHOME" compile esphome/shelly-plug-us-gen4.yaml
python3 intermediate/tools/make_payload.py \
  esphome/.esphome/build/shelly-plug-us-gen4/build/firmware.factory.bin
"$ENGINE" run --rm --security-opt label=disable -v "$PWD/intermediate:/p" -w /p "$IDF_IMAGE" idf.py build
mkdir -p dist
python3 intermediate/tools/make_zip.py dist/shelly-plug-us-gen4-esphome.zip
(cd dist && sha256sum shelly-plug-us-gen4-esphome.zip | tee SHA256SUMS)
