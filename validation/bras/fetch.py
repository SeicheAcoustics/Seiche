"""Download the BRAS archives needed for validation from DepositOnce and unpack them.

    python3 validation/bras/fetch.py [--scenes CR2 CR3 CR4]

Only the standard library is used, so this runs before the validation venv exists.
Each archive is MD5-checked against the checksum DepositOnce publishes, then unpacked
into its own folder under validation/data/extracted/<archive name>/.

BRAS: Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer (2020),
DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import urllib.request
import zipfile
from pathlib import Path

BRAS_ITEM_UUID = "38410727-febb-4769-8002-9c710ba393c4"
DSPACE_API = "https://api-depositonce.tu-berlin.de/server/api/core"
DATA_DIR = Path(__file__).resolve().parent.parent / "data"
DOWNLOAD_CHUNK_BYTES = 1 << 20


def get_json(url: str) -> dict:
    with urllib.request.urlopen(url, timeout=60) as response:
        return json.load(response)


def list_original_bitstreams() -> dict[str, dict]:
    """Name → {uuid, size_bytes, md5} for the files of the BRAS item."""
    bundles = get_json(f"{DSPACE_API}/items/{BRAS_ITEM_UUID}/bundles")["_embedded"]["bundles"]
    original = next(b for b in bundles if b["name"] == "ORIGINAL")
    listing = get_json(f"{original['_links']['bitstreams']['href']}?size=100")
    bitstreams = {}
    for b in listing["_embedded"]["bitstreams"]:
        if b["checkSum"]["checkSumAlgorithm"] != "MD5":
            raise SystemExit(f"unexpected checksum algorithm for {b['name']}")
        bitstreams[b["name"]] = {
            "uuid": b["uuid"],
            "size_bytes": b["sizeBytes"],
            "md5": b["checkSum"]["value"],
        }
    return bitstreams


def md5_of_file(path: Path) -> str:
    digest = hashlib.md5()
    with path.open("rb") as f:
        while chunk := f.read(DOWNLOAD_CHUNK_BYTES):
            digest.update(chunk)
    return digest.hexdigest()


def download_verified(name: str, info: dict, archives_dir: Path) -> Path:
    target = archives_dir / name
    if target.exists() and target.stat().st_size == info["size_bytes"] and md5_of_file(target) == info["md5"]:
        print(f"{name}: already downloaded")
        return target
    url = f"{DSPACE_API}/bitstreams/{info['uuid']}/content"
    partial = target.with_suffix(target.suffix + ".part")
    print(f"{name}: downloading {info['size_bytes'] / 1e6:.0f} MB", flush=True)
    with urllib.request.urlopen(url, timeout=120) as response, partial.open("wb") as out:
        shutil.copyfileobj(response, out, DOWNLOAD_CHUNK_BYTES)
    actual_md5 = md5_of_file(partial)
    if actual_md5 != info["md5"]:
        raise SystemExit(f"{name}: MD5 mismatch (expected {info['md5']}, got {actual_md5})")
    partial.rename(target)
    return target


def extract_into_own_folder(archive: Path, extracted_root: Path) -> None:
    destination = extracted_root / archive.stem
    if destination.exists():
        print(f"{archive.name}: already extracted")
        return
    staging = extracted_root / (archive.stem + ".partial")
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True)
    with zipfile.ZipFile(archive) as z:
        for member in z.namelist():
            resolved = (staging / member).resolve()
            if not resolved.is_relative_to(staging.resolve()):
                raise SystemExit(f"{archive.name}: refusing member outside the folder: {member}")
        z.extractall(staging)
    staging.rename(destination)
    print(f"{archive.name}: extracted to {destination}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--scenes", nargs="+", default=["CR1", "CR2", "CR3", "CR4"])
    args = parser.parse_args()

    wanted = ["Documentation.pdf", "3_surface_descriptions.zip", "4_additional_data.zip"]
    wanted += [f"1_scene_descriptions-{scene}.zip" for scene in args.scenes]

    bitstreams = list_original_bitstreams()
    missing = [name for name in wanted if name not in bitstreams]
    if missing:
        raise SystemExit(f"not in the BRAS item: {missing}")

    archives_dir = DATA_DIR / "archives"
    extracted_root = DATA_DIR / "extracted"
    archives_dir.mkdir(parents=True, exist_ok=True)
    extracted_root.mkdir(parents=True, exist_ok=True)
    for name in wanted:
        path = download_verified(name, bitstreams[name], archives_dir)
        if path.suffix == ".zip":
            extract_into_own_folder(path, extracted_root)
    print("done")


if __name__ == "__main__":
    main()
