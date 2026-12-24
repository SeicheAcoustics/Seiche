"""BRAS scene facts and folder layout shared by prepare.py and compare.py.

Scene facts are from the BRAS documentation, appendix "Complex rooms".
"""

from __future__ import annotations

from dataclasses import dataclass
import os
from pathlib import Path
import sys

VALIDATION_DIR = Path(__file__).resolve().parent.parent
REPO_DIR = VALIDATION_DIR.parent
EXTRACTED_DIR = VALIDATION_DIR / "data" / "extracted"
GENERATED_DIR = VALIDATION_DIR / "generated"
REPORTS_DIR = VALIDATION_DIR / "reports"


def _resolve_seiche_cli() -> Path:
    env_override = os.environ.get("SEICHE_CLI")
    if env_override:
        return Path(env_override)
    exe = "SeicheCLI.exe" if sys.platform == "win32" else "SeicheCLI"
    release_cli = REPO_DIR / "build" / "release" / exe
    if release_cli.exists():
        return release_cli
    test_cli = REPO_DIR / "build" / "test" / exe
    if test_cli.exists():
        return test_cli
    return release_cli


SEICHE_CLI = _resolve_seiche_cli()

BRAS_CITATION = (
    "BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, "
    "Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0"
)

#: Seiche's simulation bands (src/core/Material.h FREQ_BANDS).
OCTAVE_BANDS_HZ = (125, 250, 500, 1000, 2000, 4000)


@dataclass(frozen=True)
class Scene:
    name: str
    documented_volume_m3: float
    temperature_c: float
    humidity_percent: float
    #: What the published model contains that the documented volume does not, found by inspection.
    model_note: str = ""


SCENES = {
    "CR1": Scene(
        "CR1 coupled rooms (laboratory & reverberation chamber, RWTH Aachen)",
        226.0, 18.2, 47.6,
        model_note=(
            "Two coupled rooms (122 m³ reverberation chamber + 104 m³ damped laboratory) joined by "
            "a door opened to 30.4° (DoorAngle3). LS1 is in the reverberation chamber and LS2, MP3, "
            "MP4 are in the laboratory (LS1 → MP4 is non-line-of-sight)."
        ),
    ),
    "CR2": Scene("CR2 seminar room (RWTH Aachen)", 145.0, 19.5, 41.7),
    "CR3": Scene(
        "CR3 chamber music hall (Konzerthaus Berlin)", 2350.0, 22.4, 40.9,
        model_note=(
            "The published model includes the attic under the pitched roof: 951 m³ lies above the "
            "7.62 m flat ceiling, leaving 2378 m³ below it (BRAS documents 2350 m³ excluding the "
            "attic). The flat ceiling closes the attic off above the audience, but over the stage and "
            "the rear the attic is open to the hall. Everything is on one SketchUp tag, so the model "
            "is used as published."
        ),
    ),
    "CR4": Scene("CR4 auditorium (Auditorium Maximum, TU Berlin)", 8650.0, 20.9, 37.5),
}


def find_one(pattern: str) -> Path:
    """The single path matching ``pattern`` across the unpacked BRAS archives."""
    matches = sorted(EXTRACTED_DIR.glob(f"*/{pattern}"))
    if len(matches) != 1:
        raise SystemExit(f"expected one match for {pattern!r} in {EXTRACTED_DIR}, found {len(matches)}")
    return matches[0]


def scene_folder(scene_id: str) -> Path:
    return find_one(f"1 Scene descriptions/{scene_id} *")


def geometry_skp(scene_id: str) -> Path:
    if scene_id == "CR1":
        return scene_folder(scene_id) / "Geometry" / "rooms" / "CR1_DoorAngle3.skp"
    return scene_folder(scene_id) / "Geometry" / f"{scene_id}.skp"


def dodecahedron_sofa(scene_id: str) -> Path:
    if scene_id == "CR1":
        return scene_folder(scene_id) / "RIRs" / "CR1_RIRs_DoorAngle3_Dodecahedron.sofa"
    return scene_folder(scene_id) / "RIRs" / f"{scene_id}_RIRs_Dodecahedron.sofa"


def generated_scene_dir(scene_id: str) -> Path:
    return GENERATED_DIR / scene_id


def verify_scene_physics_parity(
    scene_id: str,
    room_path: Path,
    estimate: str,
    cli_flags: list[str],
) -> dict:
    """Assert 100% parity for air absorption, surface reflection (scattering), and surface absorption.

    Checks:
      1. OBJ `usemtl` triangle counts and areas match `SeicheCLI --list-surfaces` (no SurfaceGrouper leaks).
      2. Every `.room` `surfaceMaterials[i]` matches `SeicheCLI --list-surfaces[i]` name and the BRAS
         manifest's exact 6-band octave absorption and scalar scattering.
      3. CLI flags enable `--air-absorption on`, pass exact BRAS `--temperature` & `--humidity`,
         and do NOT pass `--scattering` (which would override per-surface BRAS scattering).
    """
    import json
    import subprocess
    from collections import defaultdict
    import numpy as np

    scene = SCENES[scene_id]
    scene_dir = generated_scene_dir(scene_id)
    obj_path = scene_dir / f"{scene_id}.obj"
    manifest = json.loads((scene_dir / "manifest.json").read_text(encoding="utf-8"))
    room = json.loads(room_path.read_text(encoding="utf-8"))

    # 1. OBJ triangle & area tally per material
    verts: list[tuple[float, float, float]] = []
    obj_tris: dict[str, int] = defaultdict(int)
    obj_area: dict[str, float] = defaultdict(float)
    cur_mat = ""
    for line in obj_path.read_text(encoding="utf-8").splitlines():
        if line.startswith("v "):
            verts.append(tuple(map(float, line.split()[1:4])))
        elif line.startswith("usemtl "):
            cur_mat = line.split(None, 1)[1].strip()
        elif line.startswith("f "):
            idx = [int(tok.split("/")[0]) - 1 for tok in line.split()[1:4]]
            v0, v1, v2 = np.array(verts[idx[0]]), np.array(verts[idx[1]]), np.array(verts[idx[2]])
            obj_tris[cur_mat] += 1
            obj_area[cur_mat] += 0.5 * float(np.linalg.norm(np.cross(v1 - v0, v2 - v0)))

    surfaces = json.loads(
        subprocess.check_output([str(SEICHE_CLI), "--list-surfaces", str(obj_path)], text=True)
    )
    cli_tris: dict[str, int] = defaultdict(int)
    cli_area: dict[str, float] = defaultdict(float)
    for s in surfaces:
        cli_tris[s["materialName"]] += int(s["triangleCount"])
        cli_area[s["materialName"]] += float(s["area"])

    for mat in sorted(set(obj_tris) | set(cli_tris)):
        if cli_tris[mat] != obj_tris[mat] or abs(cli_area[mat] - obj_area[mat]) > 0.05:
            raise SystemExit(
                f"{scene_id} surface parity failure on {mat!r}: "
                f"OBJ={obj_tris[mat]} tris ({obj_area[mat]:.2f} m²) vs "
                f"SeicheCLI={cli_tris[mat]} tris ({cli_area[mat]:.2f} m²). "
                "Rebuild SeicheCLI and re-run validation/bras/prepare.py."
            )

    # 2. `.room` surfaceMaterials vs SeicheCLI surfaces and BRAS manifest
    room_mats = room.get("surfaceMaterials", [])
    if len(room_mats) != len(surfaces):
        raise SystemExit(
            f"{scene_id} ({room_path.name}): {len(room_mats)} surfaceMaterials vs "
            f"{len(surfaces)} SeicheCLI surfaces; re-run validation/bras/prepare.py --scene {scene_id}."
        )
    expected_mats = manifest["materials"][estimate]
    max_abs_diff = 0.0
    max_scat_diff = 0.0
    for idx, (surf, rmat) in enumerate(zip(surfaces, room_mats, strict=True)):
        sname = surf["materialName"]
        if rmat is None or rmat.get("name") != sname:
            raise SystemExit(
                f"{scene_id} ({room_path.name}): surface[{idx}] expects {sname!r}, got {rmat.get('name') if rmat else None!r}"
            )
        ref = expected_mats[sname]
        for b in OCTAVE_BANDS_HZ:
            diff = abs(float(rmat["absorption"][str(b)]) - float(ref["octave_absorption"][str(b)]))
            max_abs_diff = max(max_abs_diff, diff)
            if diff > 1e-4:
                raise SystemExit(
                    f"{scene_id} ({room_path.name}): absorption mismatch on {sname} @ {b} Hz: "
                    f"{rmat['absorption'][str(b)]} vs {ref['octave_absorption'][str(b)]}"
                )
        sdiff = abs(float(rmat["scattering"]) - float(ref["scalar_scattering"]))
        max_scat_diff = max(max_scat_diff, sdiff)
        if sdiff > 1e-4:
            raise SystemExit(
                f"{scene_id} ({room_path.name}): scattering mismatch on {sname}: "
                f"{rmat['scattering']} vs {ref['scalar_scattering']}"
            )

    # 3. Air absorption & climate flag parity
    flag_pairs: dict[str, str] = {}
    for i in range(len(cli_flags) - 1):
        if cli_flags[i].startswith("--"):
            flag_pairs[cli_flags[i]] = cli_flags[i + 1]
    if flag_pairs.get("--air-absorption") != "on":
        raise SystemExit(f"{scene_id}: expected --air-absorption on, got {flag_pairs.get('--air-absorption')!r}")
    if "--scattering" in flag_pairs:
        raise SystemExit(f"{scene_id}: --scattering CLI flag must not override per-surface BRAS scattering")
    if abs(float(flag_pairs.get("--temperature", "nan")) - scene.temperature_c) > 1e-3:
        raise SystemExit(
            f"{scene_id}: --temperature {flag_pairs.get('--temperature')!r} != documented {scene.temperature_c}"
        )
    if abs(float(flag_pairs.get("--humidity", "nan")) - scene.humidity_percent) > 1e-3:
        raise SystemExit(
            f"{scene_id}: --humidity {flag_pairs.get('--humidity')!r} != documented {scene.humidity_percent}"
        )

    return {
        "passed": True,
        "triangles_verified": sum(obj_tris.values()),
        "surfaces_verified": len(surfaces),
        "materials_verified": len(obj_tris),
        "max_absorption_diff": round(max_abs_diff, 6),
        "max_scattering_diff": round(max_scat_diff, 6),
        "air_absorption": "on",
        "temperature_c": scene.temperature_c,
        "humidity_percent": scene.humidity_percent,
    }
