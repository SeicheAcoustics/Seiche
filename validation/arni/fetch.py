"""Fetch metadata and selected measured RIR WAVs from the Aalto Arni Zenodo dataset via HTTP Range.

    python3 validation/arni/fetch.py [--configs C00_all_open ...]

Only the standard library is used. Instead of downloading 40+ GB of ZIP archives, this reads each
ZIP's central directory over HTTP 206 Partial Content and fetches only the 5 microphone WAVs for
each selected configuration (~25 MB total for all 6 canonical configurations).

Dataset: Prawda, Schlecht & Välimäki (2022), Zenodo DOI 10.5281/zenodo.6985104, CC BY 4.0.
"""

from __future__ import annotations

import argparse
import struct
import sys
import urllib.request
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from arni.scenes import CONFIGS, DATA_DIR, ZENODO_RECORD_ID

ZENODO_FILE_URL = f"https://zenodo.org/api/records/{ZENODO_RECORD_ID}/files/{{filename}}/content"
METADATA_FILES = ("combinations_setup.csv", "Arni_panels_numbers.pdf", "Arni_layout.jpg")


def http_range(url: str, start: int, end: int) -> tuple[bytes, int]:
    req = urllib.request.Request(url, headers={"Range": f"bytes={start}-{end}"})
    with urllib.request.urlopen(req, timeout=120) as resp:
        if resp.status != 206:
            raise SystemExit(f"expected HTTP 206 Partial Content from {url}, got {resp.status}")
        total = int(resp.headers["Content-Range"].split("/")[-1])
        return resp.read(), total


def read_zip_central_directory(url: str) -> dict[str, tuple[int, int, int]]:
    """Return {member_name: (local_header_offset, compressed_size, compression_method)} via Range requests."""
    _, total = http_range(url, 0, 0)
    tail_len = min(65557, total)
    tail, _ = http_range(url, total - tail_len, total - 1)
    eocd_pos = tail.rfind(b"PK\x05\x06")
    if eocd_pos < 0:
        raise SystemExit(f"ZIP EOCD not found at tail of {url}")
    _, _, _, entries_total, cd_size, cd_offset, _ = struct.unpack_from("<HHHHIIH", tail, eocd_pos + 4)

    if cd_size == 0xFFFFFFFF or cd_offset == 0xFFFFFFFF or entries_total == 0xFFFF:
        loc_pos = tail.rfind(b"PK\x06\x07")
        if loc_pos < 0:
            raise SystemExit(f"ZIP64 EOCD locator not found in {url}")
        _, z64_off, _ = struct.unpack_from("<IQI", tail, loc_pos + 4)
        z64, _ = http_range(url, z64_off, z64_off + 55)
        _, _, _, _, _, _, entries_total, cd_size, cd_offset = struct.unpack_from("<QHHIIQQQQ", z64, 4)

    cd_bytes, _ = http_range(url, cd_offset, cd_offset + cd_size - 1)
    entries: dict[str, tuple[int, int, int]] = {}
    pos = 0
    while pos + 46 <= len(cd_bytes) and cd_bytes[pos : pos + 4] == b"PK\x01\x02":
        method = struct.unpack_from("<H", cd_bytes, pos + 10)[0]
        comp_size, uncomp_size = struct.unpack_from("<II", cd_bytes, pos + 20)
        fn_len, ex_len, cm_len = struct.unpack_from("<HHH", cd_bytes, pos + 28)
        local_off = struct.unpack_from("<I", cd_bytes, pos + 42)[0]
        name = cd_bytes[pos + 46 : pos + 46 + fn_len].decode("utf-8", errors="replace")

        if comp_size == 0xFFFFFFFF or uncomp_size == 0xFFFFFFFF or local_off == 0xFFFFFFFF:
            extra = cd_bytes[pos + 46 + fn_len : pos + 46 + fn_len + ex_len]
            ep = 0
            while ep + 4 <= len(extra):
                hid, hsz = struct.unpack_from("<HH", extra, ep)
                ep += 4
                if hid == 0x0001:
                    fp = ep
                    if uncomp_size == 0xFFFFFFFF:
                        uncomp_size = struct.unpack_from("<Q", extra, fp)[0]
                        fp += 8
                    if comp_size == 0xFFFFFFFF:
                        comp_size = struct.unpack_from("<Q", extra, fp)[0]
                        fp += 8
                    if local_off == 0xFFFFFFFF:
                        local_off = struct.unpack_from("<Q", extra, fp)[0]
                    break
                ep += hsz

        entries[name] = (local_off, comp_size, method)
        pos += 46 + fn_len + ex_len + cm_len
    return entries


def extract_remote_member(url: str, entry: tuple[int, int, int], dest: Path) -> None:
    local_off, comp_size, method = entry
    hdr, _ = http_range(url, local_off, local_off + 29)
    if hdr[:4] != b"PK\x03\x04":
        raise SystemExit(f"bad local ZIP header at offset {local_off} in {url}")
    fn_len, ex_len = struct.unpack_from("<HH", hdr, 26)
    data_start = local_off + 30 + fn_len + ex_len
    raw, _ = http_range(url, data_start, data_start + comp_size - 1)
    if method == 0:
        data = raw
    elif method == 8:
        data = zlib.decompress(raw, -zlib.MAX_WBITS)
    else:
        raise SystemExit(f"unsupported ZIP compression method {method}")
    tmp = dest.with_suffix(dest.suffix + ".part")
    tmp.write_bytes(data)
    tmp.rename(dest)


def fetch(config_ids: list[str]) -> None:
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    wav_dir = DATA_DIR / "rirs"
    wav_dir.mkdir(parents=True, exist_ok=True)

    for fname in METADATA_FILES:
        dest = DATA_DIR / fname
        if dest.exists():
            continue
        url = ZENODO_FILE_URL.format(filename=fname)
        print(f"{fname}: downloading", flush=True)
        urllib.request.urlretrieve(url, dest)

    by_archive: dict[str, list[str]] = {}
    for cid in config_ids:
        cfg = CONFIGS[cid]
        needed = [
            m for m in range(1, 6)
            if not list(wav_dir.glob(f"IR_numClosed_{cfg.num_closed}_numComb_{cfg.num_comb}_mic_{m}_sweep_*.wav"))
        ]
        if needed:
            by_archive.setdefault(cfg.archive, []).append(cid)

    for archive, cids in by_archive.items():
        url = ZENODO_FILE_URL.format(filename=archive)
        print(f"{archive}: reading central directory...", flush=True)
        cd = read_zip_central_directory(url)
        for cid in cids:
            cfg = CONFIGS[cid]
            for mic in range(1, 6):
                prefix = f"IR_numClosed_{cfg.num_closed}_numComb_{cfg.num_comb}_mic_{mic}_sweep_"
                existing = sorted(wav_dir.glob(f"{prefix}*.wav"))
                if existing:
                    continue
                matches = sorted(name for name in cd if Path(name).name.startswith(prefix) and name.endswith(".wav"))
                if not matches:
                    raise SystemExit(f"{archive}: no WAV found for {cid} mic {mic} (prefix {prefix!r})")
                chosen = matches[0]
                dest = wav_dir / Path(chosen).name
                print(f"  fetching {dest.name} ({cd[chosen][1] / 1e6:.2f} MB)", flush=True)
                extract_remote_member(url, cd[chosen], dest)

    print("Aalto Arni fetch complete.")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--configs", nargs="+", default=list(CONFIGS), choices=list(CONFIGS))
    args = parser.parse_args()
    fetch(args.configs)


if __name__ == "__main__":
    main()
