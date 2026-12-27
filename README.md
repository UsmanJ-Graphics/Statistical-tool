<p align="center"><img src="assets/banner.svg" alt="STATIX Engine" width="100%"></p>

# STATIX Engine

**A real-time sociology survey analytics dashboard in native C++ — OpenGL + Dear ImGui, no spreadsheet required.**

![C++](https://img.shields.io/badge/C%2B%2B-informational?style=flat-square) ![OpenGL](https://img.shields.io/badge/OpenGL-informational?style=flat-square) ![Dear ImGui](https://img.shields.io/badge/Dear_ImGui-informational?style=flat-square) ![GLFW](https://img.shields.io/badge/GLFW-informational?style=flat-square) ![Statistics](https://img.shields.io/badge/Statistics-informational?style=flat-square)

## Overview

STATIX Engine is a native Windows desktop application for loading, visualizing and statistically analyzing Likert-scale survey data. It was built to support sociology research into social media's effects on society, turning raw CSV/XLSX datasets into actionable insights through a GPU-accelerated dashboard. The packaged installer and screenshots are in [Statix-Setup](https://github.com/UsmanJ-Graphics/Statix-Setup).

## Features

- **Data ingestion** — native file picker for CSV/XLSX, paste-and-parse text input, append mode to merge datasets, schema-driven column mapping with case-insensitive header matching.
- **Dashboard** — per-metric summary cards (mean, median, std dev, min/max), gender breakdown with group averages, full scrollable respondent matrix.
- **Charts** — bar chart with animated hover, pie chart with explode-on-hover, scatter plot with tooltips, configurable histogram, live metric switching.
- **Analytics** — 5×5 Pearson correlation matrix, linear regression with slope/intercept/R² and verbal strength interpretation, regression-line scatter, descriptive-statistics table.
- **Custom rendering** — chart/axis renderers and shaders written directly on OpenGL + ImGui DrawList.

## Demo preview

![Demo preview](assets/demo.svg)

*Animated preview illustrating the project's visuals (not a screen capture). Replace with a real capture when available.*

## Tech stack

- C++
- OpenGL
- Dear ImGui
- GLFW
- Statistics

## Build & run

Windows + Visual Studio 2022. The included script configures CMake, builds Release and launches the app:

```bat
"TAKE 3uild.bat"
```

Or open `TAKE 3.slnx` in Visual Studio and build the `TAKE 3` project.

## Project structure

```text
TAKE 3/src/   data manager/processor, statistics engine, chart renderers, UI
TAKE 3/*.csv  sample datasets
```

## Status

Working application; installer distributed via Statix-Setup. Animated demo preview is an illustrative preview — real screenshots are in Statix-Setup.

---

Built by [Usman Javed](https://github.com/UsmanJ-Graphics) · Graphics programmer & systems developer
