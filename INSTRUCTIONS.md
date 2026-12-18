# INSTRUCTIONS

This document will guide you through all the controls and features of the Seiche software. It is also available on the web at [seicheacoustics.github.io/docs.html](https://seicheacoustics.github.io/docs.html).

On macOS, use **⌘ Cmd** wherever this guide says **ctrl**.

## Opening Projects

To start a new project, use **ctrl + N** or go to File -> "New Project", and select a 3D mesh. Currently, the accepted file types are `.stl` and `.obj`. Near-coincident vertices are welded on import, so meshes exported with tiny gaps still form closed surfaces.

Saved work is stored as a `.room` file (**ctrl + S**, or **ctrl + shift + S** to save as), keeping track of the mesh, room scaling, source/listening points, and surface materials. These files can be opened later using **ctrl + O** or by going to File -> "Open Project". You can also see recently opened projects in File -> Recent Projects.

## Simulation Workflow

It's important to understand the application workflow before jumping into fine details.
Every project or `.room` file consists of surfaces and points.

**Surfaces** describe walls, floors and ceilings that can reflect and absorb sound. A surface can have a **material** which dictates how much sound that surface absorbs in each frequency band. To interact with surfaces, simply **left-click** the desired surface for modification, and left-click away from the mesh space to de-select the surface.

**Points** describe both source and listening objects that exist in the space. **Source points** act as speakers that output sound in all directions, while **listening points** act as "simulated heads" which take input in left and right channels. Additionally, the direction of listening points (i.e. where someone is facing) is indicated by an arrow on the point.

- To add new points, press **P** (cycles: off → add sources → add listeners → off) or use **Add Source** / **Add Listener** in the bottom tool bar. Click the active add button again to stop placement.
- To position a point, select a point on an existing surface, then use the **scroll-wheel** or "Point Distance" in the Properties panel to change the distance perpendicular to said surface.
- Points can be selected with **left-click**, and **ctrl + A** selects all points. **Left-click** away from points and surfaces clears the current selection.
- Points take priority when selecting something in the mesh space, even if the point is on the other side of several surfaces.

By default, surfaces are non-transparent, which makes point placement difficult. For a clearer point view, press **T** for *Transparency Mode*.

## Camera & Navigation

- **Orbit**: hold left-click and drag the mouse.
- **Zoom**: use the scroll-wheel. Zooming moves toward the surface under the cursor. Hold **J** to zoom in and **K** to zoom out toward the center of the view. Zooming in has no limit: past the orbit center, the camera keeps moving forward.
- **Move**: **W A S D** or the arrow keys smoothly move the camera forward, left, back and right. Hold several keys to move diagonally.
- **Reset**: press **R** or go to View -> "Reset Camera" to frame the whole model again.

## Library Panel

On the left, the **Library Panel** gives you access to available sounds and materials to apply to your working space. For sound sources, click "Browse Folder" to find and select your sounds folder.
For materials, `.mat` files are stored and loaded from the `materials` folder, shown as a tree that mirrors its sub-folders. Use the search bar to filter both sounds and materials.

To use sounds and materials, select the appropriate object, then double-click the appropriate item. Surfaces take on the material's identifying color/texture, while sound sources show the sound in the Properties panel. You can also click-and-drag materials directly onto surfaces.

## Properties Panel

The **Properties Panel** shows one context at a time: room options when nothing is selected, point options when a point is selected, or surface options when a surface is selected.

- *Room Scale* (room context): Adjusts the size of the room by volume, while maintaining surface and point proportions.
- *Point Distance* (point context): Adjusts the perpendicular distance from the surface on which the point was placed.
- *Selected Point* (point context): Naming, type as *source* or *listener*, audio and volume for sources, and "Facing Direction" for listeners.
- *Selected Surface* (surface context): Material and texture options for the selected surface, with a preview of the assigned material.

## Assets Panel

The **Assets Panel** lists everything in the scene: **SURFACES** shows all mesh surfaces as a tree, including any groups you create, while **SOURCES** and **LISTENERS** list placed points by name. Clicking an entry selects it in the viewport. A search bar filters the list.

Panels can be resized by dragging the splitter handles between them.

## Editing Tools

A standard set of shortcuts is available with **ctrl + key**, the Edit dropdown menu, or the tool banner just below the dropdown menus. These include: cut, copy, paste, delete, undo, and redo. Undo and redo apply to actions you perform in the scene, while cut, copy, paste, and delete are specifically for points.

Move and Measure are also provided in the tool banner. *Move* allows a selected point to be dragged across surfaces. *Measure* computes the distance after left-clicking the measurement's start and end points; the result (in meters) is shown in the status bar at the bottom of the window. The measurement grid under the model is labeled with its units.

## Space Simulation

Once at least one source point (with an audio file) and one listener point are placed, you can press "Render" in the bottom tool bar to open the "Render Options" popup. Here you select which listeners to simulate and a method:

| Method | Description | Output |
|---|---|---|
| Ray Tracing (ISM + Monte Carlo) | Exact early reflections from image sources plus a ray-traced reverberant tail. Fast; GPU-accelerated where available. | Stereo `.wav` + metrics |
| DG Wave Solver (2D) | Wave-based discontinuous Galerkin solver on a 2D slice; captures low-frequency wave effects. | Mono `.wav` |
| DG Wave Solver (3D) | Full wave-based simulation. Much slower; keep the max frequency low. | Mono `.wav` |

Rendering a series of listening points places them in the *Simulation Queue* (open from **View → Simulation Queue**). Progress can be monitored there; use "Cancel Current" and "Cancel All" to stop jobs.

Completing a simulation will offer to open the *Comparison Menu* for playback, A/B comparison, and acoustic metrics per source/listener pair:

- **T20 / T30**: reverberation time extrapolated from the first 20 / 30 dB of decay.
- **EDT**: early decay time.
- **SPL**: direct, reflected and total sound pressure level, plus A-, B- and C-weighted totals.

Double-click a completed batch in the queue to open comparisons again.

For headless rendering of `.room` files, see *Command-Line Rendering* in `README.md`.

## Settings

### Preferences

This section allows you to choose a default folder to save project files to, along with toggling auto-save and choosing an auto-save interval in minutes.

### Display

This section includes options for visual elements within the rendered space. *Show measurement grid* and *grid minor spacing* toggle and change the spacing of grid squares under the mesh. *Transparency alpha* determines how transparent surfaces are while in **T-mode**. *Point marker size* increases or decreases the size of source/listener points (and affects click targeting). *Solid colors only* draws surfaces without textures, using their material colors only.

### Audio

Choose the output *sample rate* from a select list. Output files are in 16-bit PCM WAV format.

### Simulation

Hover over any setting to see a tooltip explaining it.

- *Max ISM Order* (1–10, default 3): The highest reflection order computed exactly by the Image-Source Method for early reflections. Higher is more accurate but much slower.
- *Number of Rays* (1,000–100,000, default 10,000): Rays traced per source and listener ear for the late reverberation tail.
- *Default Absorption* (0–1, default 0.2): Absorption coefficient for surfaces with no material assigned.
- *Default Scattering* (0–1, default 0.1): Fraction of reflected energy scattered diffusely by surfaces with no material assigned. 0 is mirror-like, 1 is fully diffuse.
- *Enable air absorption* (default on): Attenuates traced rays with the distance they travel through air.

### Language

Settings -> Language switches the interface between English and Simplified Chinese.

### Keyboard Shortcuts

This section shows a list of all available shortcuts. Currently, shortcuts are not modifiable.

## Keyboard Shortcuts

| Keys | Action |
|---|---|
| ctrl + N | New project |
| ctrl + O | Open project |
| ctrl + S / ctrl + shift + S | Save / Save as |
| ctrl + Z / ctrl + Y | Undo / Redo |
| ctrl + X / C / V | Cut / Copy / Paste points |
| ctrl + A | Select all points |
| Delete / Backspace | Delete selected point |
| P | Cycle placement: sources → listeners → off |
| T | Toggle Transparency Mode |
| W A S D / arrow keys | Move camera |
| R | Reset camera |
| C | Clear **all** placed points |

> **Careful:** **C** on its own (without ctrl) removes every source and listener, and currently cannot be undone. Save your project before experimenting.

## Help

Help -> "About Seiche Acoustics" shows your version and credits. For bugs and questions, open an issue on [GitHub](https://github.com/SeicheAcoustics/Seiche/issues) or join our [Discord](https://discord.gg/Q9ZtTcZZvH).
