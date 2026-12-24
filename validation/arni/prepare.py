"""Generate watertight 3D OBJ models and Seiche .room projects for Aalto Arni configurations.

    uv run --project validation python -I validation/arni/prepare.py [--configs C00_all_open ...]

Reads validation/data/arni/combinations_setup.csv and builds for each selected configuration:
  validation/generated/arni/<config_id>/
    <config_id>.obj         watertight 8.9 x 6.3 x 3.6 m room with 55 exact 0.6 x 2.4 m panels
    <config_id>.room        Seiche project with Table II octave absorption & 5 omni mics
    impulse.wav             unit impulse at the measured sample rate (44.1 kHz)
    manifest.json           geometry checks, panel states, materials, source/mic positions
"""

from __future__ import annotations

import argparse
import csv
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import soundfile
import trimesh

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from arni.scenes import (
    ARNI_CITATION,
    CONFIGS,
    DATA_DIR,
    DOCUMENTED_VOLUME_M3,
    GENERATED_DIR,
    MATERIAL_SETS,
    MIC_POSITIONS,
    OCTAVE_BANDS_HZ,
    PANEL_H,
    PANEL_W,
    ROOM_LX,
    ROOM_LY,
    ROOM_LZ,
    SEICHE_CLI,
    SOURCE_POSITIONS,
)

SAMPLE_RATE_HZ = 44100
SOURCE_COLOR = [1.0, 0.35, 0.2]
LISTENER_COLOR = [0.2, 0.55, 1.0]


def panel_layout() -> dict[str, list[tuple[int, float, float, float, float]]]:
    """Exact 55 panel rectangles (panel_id, u0, u1, v0, v1) on each room face per Arni_panels_numbers.pdf.

    Face coordinate pairs (u, v):
      right  (x = LX): (y, z)   panels 1..8
      bottom (y = 0):  (x, z)   panels 9..16
      left   (x = 0):  (y, z)   panels 17..24
      top    (y = LY): (x, z)   panels 25..35
      ceil   (z = LZ): (x, y)   panels 36..55
    Every panel has active area PANEL_W x PANEL_H = 0.60 x 2.40 = 1.44 m².
    """
    z0, z1 = 0.60, 0.60 + PANEL_H  # [0.60, 3.00] m

    # Right wall (x = 8.90): panel 8 at bottom (y=0.75..1.35) up to panel 1 at top (y=4.95..5.55)
    right = [(8 - k, 0.75 + k * PANEL_W, 0.75 + (k + 1) * PANEL_W, z0, z1) for k in range(8)]

    # Bottom wall (y = 0.00): panel 16 at left (x=0.75..1.35) to panel 9 at right (x=4.95..5.55)
    bottom = [(16 - k, 0.75 + k * PANEL_W, 0.75 + (k + 1) * PANEL_W, z0, z1) for k in range(8)]

    # Left wall (x = 0.00): panel 17 at bottom (y=0.75..1.35) up to panel 24 at top (y=4.95..5.55)
    left = [(17 + k, 0.75 + k * PANEL_W, 0.75 + (k + 1) * PANEL_W, z0, z1) for k in range(8)]

    # Top wall (y = 6.30): bank 25..30 on left, bank 31..35 on right
    top = [(25 + k, 0.75 + k * PANEL_W, 0.75 + (k + 1) * PANEL_W, z0, z1) for k in range(6)]
    top += [(31 + k, 5.15 + k * PANEL_W, 5.15 + (k + 1) * PANEL_W, z0, z1) for k in range(5)]

    # Ceiling (z = 3.60): 20 panels symmetric about x = 4.45 m, y = 3.15 m
    yc0, yc1 = 3.15 - 0.5 * PANEL_H, 3.15 + 0.5 * PANEL_H  # [1.95, 4.35] m
    ceil = [
        (47, 0.70, 0.70 + PANEL_W, yc0, yc1),
        (42, 3.80, 3.80 + PANEL_W, yc0, yc1),
        (41, 4.50, 4.50 + PANEL_W, yc0, yc1),
        (36, 7.60, 7.60 + PANEL_W, yc0, yc1),
    ]
    for k in range(4):
        x0, x1 = 1.35 + k * PANEL_W, 1.35 + (k + 1) * PANEL_W
        ceil.append((48 + k, x0, x1, 3.15, 3.15 + PANEL_H))
        ceil.append((46 - k, x0, x1, 3.15 - PANEL_H, 3.15))
    for k in range(4):
        x0, x1 = 5.15 + k * PANEL_W, 5.15 + (k + 1) * PANEL_W
        ceil.append((52 + k, x0, x1, 3.15, 3.15 + PANEL_H))
        ceil.append((40 - k, x0, x1, 3.15 - PANEL_H, 3.15))

    layout = {"right": right, "bottom": bottom, "left": left, "top": top, "ceil": ceil}
    all_ids = sorted(p[0] for patches in layout.values() for p in patches)
    assert all_ids == list(range(1, 56)), f"expected panels 1..55, got {len(all_ids)}"
    return layout


def read_panel_states(num_comb: int) -> dict[int, int]:
    """Return {panel_id (1..55): state (0=reflective/closed, 1=absorptive/open)}."""
    csv_path = DATA_DIR / "combinations_setup.csv"
    with csv_path.open(encoding="utf-8") as f:
        reader = csv.reader(f, delimiter=";")
        next(reader)  # header
        for row in reader:
            if int(row[0]) == num_comb:
                return {i + 1: int(round(float(row[i + 1]))) for i in range(55)}
    raise SystemExit(f"combination {num_comb} not found in {csv_path}")


def build_room_triangles(panel_states: dict[int, int], include_corner_curtains: bool = False) -> tuple[np.ndarray, list[str]]:
    """Build a 100% watertight, inward-facing triangle mesh partitioned by panel state."""
    layout = panel_layout()

    def unique_sorted(vals: list[float]) -> list[float]:
        out: list[float] = []
        for v in sorted(round(x, 6) for x in vals):
            if not out or abs(v - out[-1]) > 1e-5:
                out.append(v)
        return out

    xs = unique_sorted(
        [0.0, ROOM_LX]
        + [x for face in ("bottom", "top", "ceil") for _, x0, x1, _, _ in layout[face] for x in (x0, x1)]
    )
    ys = unique_sorted(
        [0.0, ROOM_LY]
        + [y for face in ("left", "right") for _, y0, y1, _, _ in layout[face] for y in (y0, y1)]
        + [y for _, _, _, y0, y1 in layout["ceil"] for y in (y0, y1)]
    )
    zs = unique_sorted(
        [0.0, ROOM_LZ]
        + [z for face in ("left", "right", "bottom", "top") for _, _, _, z0, z1 in layout[face] for z in (z0, z1)]
    )

    tris: list[list[list[float]]] = []
    mats: list[str] = []

    def classify(face_name: str, uc: float, vc: float, default_mat: str) -> str:
        for pid, u0, u1, v0, v1 in layout.get(face_name, ()):
            if u0 < uc < u1 and v0 < vc < v1:
                return "mat_panel_open" if panel_states[pid] == 1 else "mat_panel_closed"
        if include_corner_curtains and face_name in ("left", "right") and (uc < 0.65 or uc > ROOM_LY - 0.65) and 0.60 < vc < 3.00:
            return "mat_curtain"
        return default_mat

    def emit_face(face_name: str, us: list[float], vs: list[float], to_xyz, inward_normal: tuple[float, float, float], default_mat: str) -> None:
        n_ref = np.array(inward_normal, dtype=float)
        for i in range(len(us) - 1):
            for j in range(len(vs) - 1):
                u0, u1 = us[i], us[i + 1]
                v0, v1 = vs[j], vs[j + 1]
                p00 = np.array(to_xyz(u0, v0), dtype=float)
                p10 = np.array(to_xyz(u1, v0), dtype=float)
                p11 = np.array(to_xyz(u1, v1), dtype=float)
                p01 = np.array(to_xyz(u0, v1), dtype=float)
                if np.dot(np.cross(p10 - p00, p11 - p00), n_ref) < 0:
                    p10, p01 = p01, p10
                mat = classify(face_name, 0.5 * (u0 + u1), 0.5 * (v0 + v1), default_mat)
                tris.append([p00.tolist(), p10.tolist(), p11.tolist()])
                mats.append(mat)
                tris.append([p00.tolist(), p11.tolist(), p01.tolist()])
                mats.append(mat)

    emit_face("floor",  xs, ys, lambda x, y: (x, y, 0.0),     (0, 0, 1),  "mat_floor")
    emit_face("ceil",   xs, ys, lambda x, y: (x, y, ROOM_LZ), (0, 0, -1), "mat_wall")
    emit_face("bottom", xs, zs, lambda x, z: (x, 0.0, z),     (0, 1, 0),  "mat_wall")
    emit_face("top",    xs, zs, lambda x, z: (x, ROOM_LY, z), (0, -1, 0), "mat_wall")
    emit_face("left",   ys, zs, lambda y, z: (0.0, y, z),     (1, 0, 0),  "mat_wall")
    emit_face("right",  ys, zs, lambda y, z: (ROOM_LX, y, z), (-1, 0, 0), "mat_wall")

    return np.array(tris, dtype=float), mats


def write_obj(path: Path, vertices: np.ndarray, names: list[str], comment: str) -> None:
    lines = [f"# {comment}", "# Generated by validation/arni/prepare.py (metres, Z up)"]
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


def placed_point(name: str, position: list[float], point_type: str, color: list[float]) -> dict:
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


def prepare(config_id: str, include_corner_curtains: bool = False) -> None:
    cfg = CONFIGS[config_id]
    panel_states = read_panel_states(cfg.num_comb)
    actual_closed = sum(1 for v in panel_states.values() if v == 0)
    if actual_closed != cfg.num_closed:
        raise SystemExit(f"{config_id}: CSV has {actual_closed} closed panels, expected {cfg.num_closed}")

    out_dir = GENERATED_DIR / config_id
    out_dir.mkdir(parents=True, exist_ok=True)

    vertices, names = build_room_triangles(panel_states, include_corner_curtains=include_corner_curtains)
    mesh = trimesh.Trimesh(vertices=vertices.reshape(-1, 3), faces=np.arange(len(vertices) * 3).reshape(-1, 3))
    mesh.merge_vertices(digits_vertex=5)
    trimesh.repair.fix_normals(mesh)
    boundary_edges = len(trimesh.grouping.group_rows(mesh.edges_sorted, require_count=1))
    volume = abs(float(mesh.volume))
    if not mesh.is_watertight or abs(volume - DOCUMENTED_VOLUME_M3) > 0.5:
        raise SystemExit(f"{config_id}: geometry error (watertight={mesh.is_watertight}, V={volume:.2f} m³)")

    obj_path = out_dir / f"{config_id}.obj"
    write_obj(obj_path, vertices, names, f"Aalto Arni {cfg.label}, {ARNI_CITATION}")

    impulse = np.zeros(16, dtype=np.float32)
    impulse[0] = 1.0
    soundfile.write(out_dir / "impulse.wav", impulse, SAMPLE_RATE_HZ, subtype="PCM_16")

    if not SEICHE_CLI.exists():
        raise SystemExit(f"{SEICHE_CLI} not found: build it with `cmake --build --preset release`")
    surfaces = json.loads(
        subprocess.check_output([str(SEICHE_CLI), "--list-surfaces", str(obj_path)], text=True)
    )

    points = [placed_point(n, p, "source", SOURCE_COLOR) for n, p in SOURCE_POSITIONS.items()]
    points += [placed_point(n, p, "listener", LISTENER_COLOR) for n, p in MIC_POSITIONS.items()]

    for mat_set_name, mat_dict in MATERIAL_SETS.items():
        surface_materials = []
        for surf in surfaces:
            mname = surf["materialName"]
            m = mat_dict[mname]
            surface_materials.append({
                "name": mname,
                "category": f"Aalto Arni ({mat_set_name})",
                "thickness": "",
                "scattering": m["scattering"],
                "texturePath": "",
                "absorption": m["absorption"],
                "color": m["color"],
            })
        room = {
            "version": 1,
            "stlFilePath": obj_path.name,
            "scaleFactor": 1.0,
            "sampleRate": SAMPLE_RATE_HZ,
            "soundSourceFile": "impulse.wav",
            "surfaceColors": [],
            "surfaceMaterials": surface_materials,
            "placedPoints": points,
        }
        (out_dir / f"{config_id}_{mat_set_name}.room").write_text(json.dumps(room, indent=1) + "\n", encoding="utf-8")

    # Compute area per material for manifest diagnostics
    area_by_mat: dict[str, float] = {}
    for tri, mname in zip(vertices, names, strict=True):
        a = 0.5 * float(np.linalg.norm(np.cross(tri[1] - tri[0], tri[2] - tri[0])))
        area_by_mat[mname] = area_by_mat.get(mname, 0.0) + a

    manifest = {
        "config_id": config_id,
        "label": cfg.label,
        "num_closed": cfg.num_closed,
        "num_open": 55 - cfg.num_closed,
        "num_comb": cfg.num_comb,
        "source": ARNI_CITATION,
        "geometry": {
            "triangle_count": len(vertices),
            "seiche_surface_count": len(surfaces),
            "boundary_edge_count": boundary_edges,
            "watertight": bool(mesh.is_watertight),
            "volume_m3": round(volume, 2),
            "area_by_material_m2": {k: round(v, 2) for k, v in sorted(area_by_mat.items())},
        },
        "sources": SOURCE_POSITIONS,
        "listeners": MIC_POSITIONS,
        "materials": {ms: {k: md[k] for k in sorted(set(names))} for ms, md in MATERIAL_SETS.items()},
        "panel_states": panel_states,
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"{config_id}: {len(vertices)} tris, {len(surfaces)} surfaces, watertight={mesh.is_watertight}, "
          f"areas={manifest['geometry']['area_by_material_m2']}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--configs", nargs="+", default=list(CONFIGS), choices=list(CONFIGS))
    parser.add_argument("--curtains", action="store_true", help="include corner curtain patches")
    args = parser.parse_args()
    for cid in args.configs:
        prepare(cid, include_corner_curtains=args.curtains)


if __name__ == "__main__":
    main()
