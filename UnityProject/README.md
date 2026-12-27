# Höchst 3D Drive — Unity Android

Unity 2022.3 LTS Android project for a mobile third-person driving prototype set around Höchst im Odenwald, Hessen.

## Build
The GitHub Actions workflow is `.github/workflows/unity-android.yml`. It builds an ARM64 Android APK and uploads it as `Hoechst-3D-Android-APK`.

**Unity licensing is required for a real APK build.** Add a valid Unity Personal/Plus/Pro license activation file as the repository Actions secret `UNITY_LICENSE` (Unity GameCI activation instructions: https://game.ci/docs/github/activation). The workflow cannot produce an APK until this secret is configured. Do not commit license files or credentials.

## Runtime world
- Terrain height samples from Open-Meteo Elevation API, with an explicit approximate-terrain fallback.
- Road and building footprint geometry from OpenStreetMap Overpass API.
- Public data endpoints require an internet connection on the Android device.
- OSM building outlines are currently visualized as simplified block volumes; this is a geographic 3D reconstruction, not photogrammetry.
- Vehicle controls: WASD / arrow keys / space on keyboard, touch steering and accelerator/brake buttons on screen.

## Data attribution
© OpenStreetMap contributors — https://www.openstreetmap.org/copyright
Elevation data via https://open-meteo.com/
