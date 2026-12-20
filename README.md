# APEX TransLayer

This repository is being used as the development home for **APEX TransLayer**, an experimental general-purpose Android game compatibility project for jailbroken PlayStation 4.

The active work is kept under the [translayer directory](translayer/README.md) on the `translayer-foundation` branch so the existing default branch is left untouched.

## Current milestone

Milestone 0.1 provides a native PS4 dashboard, DualShock 4 navigation and an APK/XAPK ZIP inventory analyzer. It can identify package structure and native ABI library counts, but it does **not** execute Android apps or games yet.

## Build

Open GitHub Actions and run **Build APEX TransLayer PKG** on the `translayer-foundation` branch. The workflow compiles and validates a PS4 PKG and uploads it as an artifact.

See [the TransLayer README](translayer/README.md) for controller controls, import paths, architecture and the compatibility roadmap.

The repository name is retained for now; the software itself is named APEX TransLayer.
