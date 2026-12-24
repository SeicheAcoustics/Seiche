"""Aalto University variable acoustics laboratory Arni — geometry, configurations, and materials.

Dataset: Karolina Prawda, Sebastian J. Schlecht, Vesa Välimäki (2022),
"Dataset of impulse responses from variable acoustics room Arni at Aalto Acoustic Labs",
Zenodo DOI 10.5281/zenodo.6985104, CC BY 4.0.
Companion paper: "Calibrating the Sabine and Eyring formulas", JASA 152(2), 1158–1169 (2022).
"""

from __future__ import annotations

from dataclasses import dataclass
import os
from pathlib import Path
import sys

VALIDATION_DIR = Path(__file__).resolve().parent.parent
REPO_DIR = VALIDATION_DIR.parent
DATA_DIR = VALIDATION_DIR / "data" / "arni"
GENERATED_DIR = VALIDATION_DIR / "generated" / "arni"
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

ARNI_CITATION = (
    "Aalto Arni Variable Acoustics Dataset (Prawda, Schlecht, Välimäki, 2022), "
    "DOI 10.5281/zenodo.6985104, CC BY 4.0"
)

ZENODO_RECORD_ID = "6985104"
OCTAVE_BANDS_HZ = (125, 250, 500, 1000, 2000, 4000)

#: Room dimensions (metres) from Prawda et al. (JASA 2022) and Arni_layout.jpg.
#: Origin (0,0,0) is bottom-left floor corner of Arni_layout.jpg: +X right, +Y top, +Z up.
ROOM_LX = 8.90
ROOM_LY = 6.30
ROOM_LZ = 3.60
DOCUMENTED_VOLUME_M3 = ROOM_LX * ROOM_LY * ROOM_LZ  # 201.85 m³ (~200 m³)

#: Laboratory atmospheric conditions (standard Aalto Acoustics Lab indoor climate).
TEMPERATURE_C = 21.0
HUMIDITY_PERCENT = 40.0

#: Source and 5 omnidirectional microphone coordinates (metres), read directly from Arni_layout.jpg.
SOURCE_POSITIONS = {
    "S1": [2.40, 1.80, 1.43],
}
MIC_POSITIONS = {
    "M1": [ROOM_LX - 1.75, 2.00, 1.35],           # [7.15, 2.00, 1.35]
    "M2": [ROOM_LX - 2.00, ROOM_LY - 1.49, 1.39], # [6.90, 4.81, 1.39]
    "M3": [4.45, ROOM_LY - 2.50, 1.44],           # [4.45, 3.80, 1.44]
    "M4": [1.30, 3.15, 1.54],                     # [1.30, 3.15, 1.54]
    "M5": [3.81, 1.45, 1.54],                     # [3.81, 1.45, 1.54]
}

#: Single variable acoustic panel active face dimensions (m): 0.60 m x 2.40 m = 1.44 m² (Prawda 2022).
PANEL_W = 0.60
PANEL_H = 2.40

#: Octave-band absorption coefficients from Prawda, Schlecht & Välimäki (JASA 2022, Table II).
#: 125 Hz is not tabulated in Table II (below room Schroeder frequency) and is extrapolated smoothly.
#: Note: Prawda et al. (2022) show that these uncalibrated initial estimates severely under-estimate
#: Arni's closed-room background absorption (curtains, door, rig, panel frames), motivating calibration.
MATERIALS_INITIAL = {
    "mat_panel_open": {
        "absorption": {"125": 0.55, "250": 0.86, "500": 0.77, "1000": 0.66, "2000": 0.45, "4000": 0.38},
        "scattering": 0.35,  # 0.4 m deep slotted/open panel housing
        "color": [70, 140, 210],
    },
    "mat_panel_closed": {
        "absorption": {"125": 0.12, "250": 0.09, "500": 0.05, "1000": 0.05, "2000": 0.04, "4000": 0.02},
        "scattering": 0.20,  # 0.4 m deep metal panel housing protrusions
        "color": [195, 200, 205],
    },
    "mat_wall": {
        "absorption": {"125": 0.02, "250": 0.02, "500": 0.03, "1000": 0.03, "2000": 0.04, "4000": 0.05},
        "scattering": 0.15,
        "color": [215, 210, 200],
    },
    "mat_floor": {
        "absorption": {"125": 0.02, "250": 0.02, "500": 0.03, "1000": 0.03, "2000": 0.02, "4000": 0.02},
        "scattering": 0.10,
        "color": [155, 145, 135],
    },
}

#: Two-endpoint Eyring-calibrated absorption (fitted strictly to the two extreme states C55_all_closed
#: and C00_all_open, matching Prawda et al. JASA 2022's calibration methodology; the 4 intermediate
#: and asymmetric wall-vs-ceiling configurations C20, C27, C35, C47 remain 100% out-of-sample).
MATERIALS_CALIBRATED = {
    "mat_panel_open": {
        "absorption": {"125": 0.942, "250": 0.990, "500": 0.898, "1000": 0.875, "2000": 0.508, "4000": 0.481},
        "scattering": 0.35,
        "color": [70, 140, 210],
    },
    "mat_panel_closed": {
        "absorption": {"125": 0.134, "250": 0.095, "500": 0.106, "1000": 0.110, "2000": 0.113, "4000": 0.120},
        "scattering": 0.20,
        "color": [195, 200, 205],
    },
    "mat_wall": {
        "absorption": {"125": 0.134, "250": 0.095, "500": 0.106, "1000": 0.110, "2000": 0.113, "4000": 0.120},
        "scattering": 0.15,
        "color": [215, 210, 200],
    },
    "mat_floor": {
        "absorption": {"125": 0.134, "250": 0.095, "500": 0.106, "1000": 0.110, "2000": 0.113, "4000": 0.120},
        "scattering": 0.10,
        "color": [155, 145, 135],
    },
}

MATERIAL_SETS = {
    "calibrated": MATERIALS_CALIBRATED,
    "initial": MATERIALS_INITIAL,
}
HELD_OUT_CONFIGS = ("C20_walls_open", "C27_half", "C35_ceil_open", "C47_mostly_closed")


@dataclass(frozen=True)
class ArniConfig:
    config_id: str
    label: str
    num_closed: int
    num_comb: int
    archive: str
    description: str


#: Six canonical panel configurations spanning dead (0 closed) to live (55 closed) plus
#: asymmetric horizontal-vs-vertical absorption placement (walls-open vs ceiling-open).
CONFIGS: dict[str, ArniConfig] = {
    "C00_all_open": ArniConfig(
        "C00_all_open", "0 closed / 55 open (all absorptive)",
        num_closed=0, num_comb=1, archive="IR_Arni_upload_numClosed_0-5.zip",
        description="All 35 wall panels and 20 ceiling panels open (deadest configuration).",
    ),
    "C20_walls_open": ArniConfig(
        "C20_walls_open", "20 closed / 35 open (walls open, ceiling closed)",
        num_closed=20, num_comb=6, archive="IR_Arni_upload_numClosed_16-25.zip",
        description="All 35 wall panels absorptive, all 20 ceiling panels reflective (horizontal damping).",
    ),
    "C27_half": ArniConfig(
        "C27_half", "27 closed / 28 open (~50% absorptive)",
        num_closed=27, num_comb=21, archive="IR_Arni_upload_numClosed_26-35.zip",
        description="20 ceiling panels + 8 wall panels absorptive, 27 wall panels reflective.",
    ),
    "C35_ceil_open": ArniConfig(
        "C35_ceil_open", "35 closed / 20 open (ceiling open, walls closed)",
        num_closed=35, num_comb=27, archive="IR_Arni_upload_numClosed_26-35.zip",
        description="All 20 ceiling panels absorptive, all 35 wall panels reflective (non-diffuse grazing walls).",
    ),
    "C47_mostly_closed": ArniConfig(
        "C47_mostly_closed", "47 closed / 8 open (1 wall open)",
        num_closed=47, num_comb=28, archive="IR_Arni_upload_numClosed_46-55.zip",
        description="8 panels on one wall absorptive, 47 panels reflective.",
    ),
    "C55_all_closed": ArniConfig(
        "C55_all_closed", "55 closed / 0 open (all reflective)",
        num_closed=55, num_comb=0, archive="IR_Arni_upload_numClosed_46-55.zip",
        description="All 55 panels closed/reflective (livest configuration).",
    ),
}
