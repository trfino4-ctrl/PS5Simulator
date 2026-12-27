# HÖCHST 3D — Odenwald Open World

A browser-based third-person driving prototype centred on Höchst im Odenwald, Hessen, Germany.

## Run
Open `index.html` in a modern browser with WebGL 2 and an internet connection. The app builds a 3D terrain mesh from Open-Meteo elevation samples, then fetches real road and building footprints from OpenStreetMap Overpass.

## Controls
- **W / Up:** accelerate
- **S / Down / Space:** brake and reverse
- **A / Left:** steer left
- **D / Right:** steer right
- **Shift:** boost
- **C:** switch between chase and driver camera
- **R:** reset to the nearest mapped road spawn
- **Mouse drag:** look around; mouse wheel adjusts camera field of view
- Touch steering and pedals appear on narrow screens.

## Data and limitations
- Terrain elevations: [Open-Meteo Elevation API](https://open-meteo.com/en/docs/elevation-api).
- Roads and building outlines: [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), queried through public Overpass instances.
- Buildings are extruded from mapped footprints and available height/level tags. Trees are procedural forest dressing, not individually surveyed tree locations.
- This is a real-geography 3D reconstruction, not a photogrammetry scan or a 1:1 scanned digital twin. No traffic AI or detailed vehicle physics yet.
- If elevation data cannot be reached, the app clearly falls back to approximate procedural terrain. OpenStreetMap buildings and roads still need the Overpass services to be reachable.
