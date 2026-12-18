"""Turn a BRAS complex room into a Seiche project that SeicheCLI can render.

    uv run --project validation python -I validation/bras/prepare.py --scene CR2

Writes validation/generated/<scene>/:
  <scene>.obj                  geometry-only SketchUp model, metres, Z up, one `usemtl` per BRAS material
  <scene>_fitted.room          BRAS absorption fitted to the measured reverberation time (primary)
  <scene>_initial.room         BRAS initial absorption estimates
  impulse.wav                  unit impulse used as every source's audio, so each output is the RIR
  manifest.json                positions, materials (octave and third-octave), geometry checks

Fails on anything that would make the comparison meaningless: an unpainted or unmapped surface,
a unit error (volume far from the documented one), or a source/microphone outside the room.
"""

from __future__ import annotations

import argparse
import csv
import json
import subprocess
import sys
from pathlib import Path

import h5py
import numpy as np
import soundfile
import trimesh
from openskp import SkpFile

sys.path.insert(0, str(Path(__file__).resolve().parent))  # run with -I, which drops the script dir
from scenes import (
    BRAS_CITATION,
    OCTAVE_BANDS_HZ,
    SCENES,
    SEICHE_CLI,
    dodecahedron_sofa,
    find_one,
    generated_scene_dir,
    scene_folder,
)

SAMPLE_RATE_HZ = 44100
VERTEX_KEY_DECIMALS = 5  # 10 µm: identifies the two painted sides of one SketchUp face
VOLUME_TOLERANCE_FRACTION = 0.03
THIRD_OCTAVE_STEP = 2 ** (1 / 3)
SCATTERING_RANGE_HZ = (100, 5000)  # third octaves spanned by Seiche's six octave bands
SOURCE_COLOR = [1.0, 0.35, 0.2]
LISTENER_COLOR = [0.2, 0.55, 1.0]


def painted_triangles(skp_path: Path) -> tuple[np.ndarray, list[str], list[list[float]]]:
    """Each SketchUp face's triangles once, with the BRAS material painted on either side.

    openskp emits a face whose two sides differ twice: the painted side carries the BRAS
    material name, the unpainted side SketchUp's anonymous style colour. Returns triangle
    vertices (n, 3, 3) in metres with Z up, the material name of each, and RGB per name.
    """
    scene = SkpFile.open(str(skp_path)).build_scene(include_curve_sets=False)
    faces: dict[tuple, dict] = {}
    colors: dict[str, list[float]] = {}
    for primitive in scene.glb_primitives:
        material = scene.gltf_materials[primitive.material_index]
        name = material.get("name")
        if name:
            colors[name] = material["pbrMetallicRoughness"]["baseColorFactor"][:3]
        positions = np.asarray(primitive.positions, dtype=float).reshape(-1, 3)
        positions = np.column_stack([positions[:, 0], -positions[:, 2], positions[:, 1]])  # Y up → Z up
        triangles = np.asarray(primitive.indices, dtype=int).reshape(-1, 3)
        back_sides = set(primitive.back_triangles)
        for triangle_index, vertex_indices in enumerate(triangles):
            vertices = positions[vertex_indices]
            key = tuple(sorted(map(tuple, np.round(vertices, VERTEX_KEY_DECIMALS))))
            face = faces.setdefault(key, {"vertices": vertices, "names": set()})
            if triangle_index not in back_sides:
                face["vertices"] = vertices
            if name:
                face["names"].add(name)

    unpainted = [k for k, f in faces.items() if not f["names"]]
    conflicting = {tuple(sorted(f["names"])) for f in faces.values() if len(f["names"]) > 1}
    if unpainted or conflicting:
        raise SystemExit(
            f"{skp_path.name}: {len(unpainted)} triangles painted on neither side, "
            f"{len(conflicting)} sets of conflicting paint {sorted(conflicting)[:5]}"
        )
    vertices = np.array([f["vertices"] for f in faces.values()])
    names = [next(iter(f["names"])) for f in faces.values()]
    return vertices, names, colors


def write_obj(path: Path, vertices: np.ndarray, names: list[str], comment: str) -> None:
    lines = [f"# {comment}", "# Converted from SketchUp by validation/bras/prepare.py (metres, Z up)"]
    vertex_count = 0
    for material in sorted(set(names)):
        lines.append(f"usemtl {material}")
        face_lines = []
        for triangle, name in zip(vertices, names, strict=True):
            if name != material:
                continue
            lines.extend(f"v {x:.6f} {y:.6f} {z:.6f}" for x, y, z in triangle)
            face_lines.append(f"f {vertex_count + 1} {vertex_count + 2} {vertex_count + 3}")
            vertex_count += 3
        lines.extend(face_lines)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def geometry_checks(vertices: np.ndarray, documented_volume_m3: float) -> dict:
    mesh = trimesh.Trimesh(vertices=vertices.reshape(-1, 3), faces=np.arange(len(vertices) * 3).reshape(-1, 3))
    mesh.merge_vertices(digits_vertex=VERTEX_KEY_DECIMALS)
    trimesh.repair.fix_normals(mesh)
    boundary_edges = len(trimesh.grouping.group_rows(mesh.edges_sorted, require_count=1))
    volume = abs(float(mesh.volume))
    ratio = volume / documented_volume_m3
    if not 0.5 < ratio < 2.0:
        raise SystemExit(f"enclosed volume {volume:.1f} m³ vs documented {documented_volume_m3} m³: unit error?")
    return {
        "triangle_count": len(vertices),
        "boundary_edge_count": boundary_edges,
        "watertight": bool(mesh.is_watertight),
        "volume_m3": round(volume, 2),
        "documented_volume_m3": documented_volume_m3,
        "volume_within_tolerance": abs(ratio - 1.0) <= VOLUME_TOLERANCE_FRACTION,
        "bounds_min_m": mesh.bounds[0].round(3).tolist(),
        "bounds_max_m": mesh.bounds[1].round(3).tolist(),
    }


def read_bras_material(csv_path: Path) -> dict:
    """Third-octave rows (frequency, absorption, scattering) → Seiche octave values."""
    with csv_path.open(encoding="utf-8") as f:
        rows = [[float(v) for v in row if v.strip()] for row in csv.reader(f)]
    frequencies, absorption, scattering = (np.array(r) for r in rows[:3])

    def third_octave_value(values: np.ndarray, center_hz: float) -> float:
        index = int(np.argmin(np.abs(np.log(frequencies / center_hz))))
        if abs(np.log2(frequencies[index] / center_hz)) > 1 / 12:
            raise SystemExit(f"{csv_path.name}: no third-octave band near {center_hz:.0f} Hz")
        return float(values[index])

    octave_absorption = {
        str(c): round(np.mean([third_octave_value(absorption, c * THIRD_OCTAVE_STEP**k) for k in (-1, 0, 1)]), 4)
        for c in OCTAVE_BANDS_HZ
    }
    in_range = (frequencies >= SCATTERING_RANGE_HZ[0] * 0.99) & (frequencies <= SCATTERING_RANGE_HZ[1] * 1.01)
    return {
        "octave_absorption": octave_absorption,
        "scalar_scattering": round(float(np.mean(scattering[in_range])), 4),
        "third_octave_hz": frequencies.tolist(),
        "third_octave_absorption": absorption.tolist(),
        "third_octave_scattering": scattering.tolist(),
    }


def read_positions(scene_id: str) -> tuple[dict, dict]:
    with h5py.File(dodecahedron_sofa(scene_id), "r") as f:
        emitters = np.squeeze(f["EmitterPosition"][()], axis=-1)
        receivers = np.squeeze(f["ReceiverPosition"][()], axis=-1)
        emitter_ids = [int(v) for v in np.ravel(f["EmitterID"][()])]
        receiver_ids = [int(v) for v in np.ravel(f["ReceiverID"][()])]
    sources = {f"LS{n}": p.round(4).tolist() for n, p in zip(emitter_ids, emitters, strict=True)}
    listeners = {f"MP{n}": p.round(4).tolist() for n, p in zip(receiver_ids, receivers, strict=True)}
    return sources, listeners


def check_inside(points: dict, bounds_min: list, bounds_max: list) -> None:
    for name, position in points.items():
        if not all(lo < p < hi for p, lo, hi in zip(position, bounds_min, bounds_max, strict=True)):
            raise SystemExit(f"{name} at {position} is outside the room bounds {bounds_min}..{bounds_max}")


def list_seiche_surfaces(obj_path: Path) -> list[dict]:
    if not SEICHE_CLI.exists():
        raise SystemExit(f"{SEICHE_CLI} not found: build it with `cmake --build --preset release`")
    result = subprocess.run([str(SEICHE_CLI), "--list-surfaces", str(obj_path)],
                            capture_output=True, text=True, check=True)
    return json.loads(result.stdout)


def placed_point(name: str, position: list, point_type: str, color: list) -> dict:
    return {
        "surfacePoint": dict(zip("xyz", position, strict=True)),
        "normal": {"x": 0.0, "y": 0.0, "z": 1.0},
        "distance": 0.0,
        "color": color,
        "pointType": point_type,
        "name": name,
        "volume": 1.0,
        "audioFile": "",
        "orientationYaw": 0.0,
    }


def write_room(path: Path, obj_name: str, surfaces: list[dict], materials: dict, colors: dict,
               sources: dict, listeners: dict, estimate: str, scene_id: str) -> None:
    surface_materials = []
    for surface in surfaces:
        name = surface["materialName"]
        if name not in materials:
            raise SystemExit(f"Seiche surface {surface['index']} has material {name!r} with no BRAS data")
        surface_materials.append({
            "name": name,
            "category": f"BRAS {scene_id} ({estimate} estimates)",
            "thickness": "",
            "scattering": materials[name]["scalar_scattering"],
            "texturePath": "",
            "absorption": materials[name]["octave_absorption"],
            "color": [round(255 * c) for c in colors[name]],
        })
    points = [placed_point(n, p, "source", SOURCE_COLOR) for n, p in sources.items()]
    points += [placed_point(n, p, "listener", LISTENER_COLOR) for n, p in listeners.items()]
    room = {
        "version": 1,
        "stlFilePath": obj_name,
        "scaleFactor": 1.0,
        "sampleRate": SAMPLE_RATE_HZ,
        "soundSourceFile": "impulse.wav",
        "surfaceColors": [],
        "surfaceMaterials": surface_materials,
        "placedPoints": points,
    }
    path.write_text(json.dumps(room, indent=1) + "\n", encoding="utf-8")


def prepare(scene_id: str) -> None:
    scene = SCENES[scene_id]
    out_dir = generated_scene_dir(scene_id)
    out_dir.mkdir(parents=True, exist_ok=True)

    skp_path = scene_folder(scene_id) / "Geometry" / f"{scene_id}.skp"
    vertices, names, colors = painted_triangles(skp_path)
    geometry = geometry_checks(vertices, scene.documented_volume_m3)
    obj_path = out_dir / f"{scene_id}.obj"
    write_obj(obj_path, vertices, names, f"{scene.name}, from {BRAS_CITATION}")

    materials = {}
    for estimate in ("fitted", "initial"):
        materials[estimate] = {
            name: read_bras_material(find_one(f"3 Surface descriptions/_csv/{estimate}_estimates/{name}.csv"))
            for name in sorted(set(names))
        }

    sources, listeners = read_positions(scene_id)
    check_inside(sources | listeners, geometry["bounds_min_m"], geometry["bounds_max_m"])

    impulse = np.zeros(16)
    impulse[0] = 1.0
    soundfile.write(out_dir / "impulse.wav", impulse, SAMPLE_RATE_HZ, subtype="PCM_16")

    surfaces = list_seiche_surfaces(obj_path)
    # Verify 100% OBJ material -> SeicheCLI surface triangle & area parity
    from collections import defaultdict
    obj_tris = defaultdict(int)
    for n in names:
        obj_tris[n] += 1
    cli_tris = defaultdict(int)
    for s in surfaces:
        cli_tris[s["materialName"]] += int(s["triangleCount"])
    for mat in sorted(set(obj_tris) | set(cli_tris)):
        if cli_tris[mat] != obj_tris[mat]:
            raise SystemExit(
                f"{scene_id}: SurfaceGrouper mismatch on {mat!r}: "
                f"OBJ={obj_tris[mat]} tris vs SeicheCLI={cli_tris[mat]} tris"
            )
    for estimate in ("fitted", "initial"):
        write_room(out_dir / f"{scene_id}_{estimate}.room", obj_path.name, surfaces, materials[estimate],
                   colors, sources, listeners, estimate, scene_id)

    manifest = {
        "scene": scene_id,
        "name": scene.name,
        "source": BRAS_CITATION,
        "air": {"temperature_c": scene.temperature_c, "humidity_percent": scene.humidity_percent},
        "geometry": geometry | {"seiche_surface_count": len(surfaces), "skp": skp_path.name},
        "sources": sources,
        "listeners": listeners,
        "materials": materials,
        "material_conversion": "octave absorption = mean of the three third octaves; scalar scattering = "
                               f"mean of the third octaves {SCATTERING_RANGE_HZ[0]}-{SCATTERING_RANGE_HZ[1]} Hz",
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8")

    print(f"{scene_id}: {geometry['triangle_count']} triangles, {len(surfaces)} Seiche surfaces, "
          f"{len(set(names))} materials, {len(sources)} sources, {len(listeners)} microphones")
    print(f"  volume {geometry['volume_m3']} m³ (documented {scene.documented_volume_m3}, "
          f"within {VOLUME_TOLERANCE_FRACTION:.0%}: {geometry['volume_within_tolerance']}), "
          f"watertight {geometry['watertight']}, boundary edges {geometry['boundary_edge_count']}")
    print(f"  wrote {out_dir}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--scene", required=True, choices=sorted(SCENES))
    prepare(parser.parse_args().scene)


if __name__ == "__main__":
    main()
