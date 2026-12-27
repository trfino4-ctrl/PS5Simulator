# HÖCHST — Odenwald Drive (Prototype 0.1)

Browser-playable driving prototype centred on **Höchst im Odenwald, Hessen, Germany**.

## Run
Open `index.html` in a modern browser with an internet connection. Leaflet 1.9.4 renders standard OpenStreetMap tiles. The town centre is looked up at launch using the OpenStreetMap Nominatim service; an approximate fallback is used if lookup fails.

## Controls
- **W / Up:** accelerate
- **S / Down:** brake / reverse
- **A / Left:** steer left
- **D / Right:** steer right
- Touch controls appear on narrow screens.
- Gamepad: left stick / D-pad to steer; A or RT to accelerate; B or LT to brake.

## Prototype limits
This uses the real OpenStreetMap street map as a 2D layer. It does not include aerial/street-level photos, 3D terrain, building collision, road-snapping or traffic AI yet. Five checkpoints are generated for gameplay and are not real-world points of interest.

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright). Geocoding uses OpenStreetMap Nominatim.
