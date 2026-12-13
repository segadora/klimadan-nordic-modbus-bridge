"""Write the ESP Web Tools manifest.json for the flasher page.

Called by the `pages` CI job (and usefully by hand for local preview):

  python3 manifest.py <dir> [--version NAME] [--built WHEN] [--family ESP32]

<dir> must already hold the four .bin files (the fw-build artifacts). The
addresses are the board's own: bootloader 0x1000, partition table 0x8000,
otadata 0x370000, app 0x10000 = the start of ota_0 (4 MB, DIO, 40 MHz,
firmware/partitions.csv with two OTA slots) — if the partition layout changes,
change them here too, and README.md/history. The otadata image is written
fresh so a USB flash always boots ota_0 even after the bridge updated itself
over the air; erasing the flash also works.
Exits non-zero if a file is missing or implausible, so a stale artifact
cannot silently become a bricking flash.
"""
import argparse
import json
import pathlib

# ESP32 classic: bootloader at 0x1000; other chips use 0x0.
ADDRESS = {"bootloader.bin": 0x1000,
           "partition-table.bin": 0x8000,
           "ota_data_initial.bin": 0x370000,
           "klimadan-nordic-modbus-bridge.bin": 0x10000}
ORDER = list(ADDRESS)
# Sanity band: each OTA slot is 0x1B0000 (1.69 MB), so a larger app would not
# fit the slot and a tiny one is suspect. otadata is one 0x2000 partition.
LIMITS = {"bootloader.bin": (20_000, 400_000),
          "partition-table.bin": (2_000, 100_000),
          "ota_data_initial.bin": (4_000, 16_000),
          "klimadan-nordic-modbus-bridge.bin": (300_000, 1_700_000)}


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--version", default="dev")
    ap.add_argument("--built", default="")
    ap.add_argument("--family", default="ESP32")
    ap.add_argument("--idf", default="")
    args = ap.parse_args()
    out = pathlib.Path(args.dir)

    versions = {}
    for name in ORDER:
        path = out / name
        size = path.stat().st_size if path.is_file() else 0
        low, high = LIMITS[name]
        if not (low <= size <= high):
            raise SystemExit(
                f"{name}: {size} bytes, expected {low}..{high} — refusing to "
                "manifest a suspicious firmware; is the artifact from fw-build?")
        versions[name] = str(size)

    manifest = {
        "name": "Klimadan Nordic Modbus Bridge",
        "version": args.version,
        "new_install_prompt_erase": True,
        "builds": [{
            "chipFamily": args.family,
            "improv": False,
            "parts": [{"path": name, "offset": ADDRESS[name]} for name in ORDER],
        }],
    }
    print(json.dumps(manifest, indent=2))
    version = {"version": args.version,
               "built": args.built,
               "idf": args.idf,
               "sizes": versions}
    (out / "version.json").write_text(json.dumps(version, indent=2) + "\n")


if __name__ == "__main__":
    main()
