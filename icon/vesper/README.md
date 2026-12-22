# Vesper app icon

The amber V folds around the evening star on a midnight-blue tile.

| File | Use | Sizes in pixels |
| --- | --- | --- |
| [vesper.png](vesper.png) | Qt, Windows and Linux trays, Linux launchers | 1024 |
| [menu-bar.svg](menu-bar.svg) | macOS menu bar template | 22 × 22 viewBox |
| [app_icon.ico](app_icon.ico) | Windows executables, NSIS and WiX | 16, 24, 32, 48, 64, 128, 256 |
| [app_icon.icns](app_icon.icns) | macOS Finder and Dock | 16, 32, 64, 128, 256, 512, 1024 |

The original artwork was created with the built-in image generation tool with transparency enabled.

Run `swift scripts/build-macos-icon.swift` from the repository root on macOS
to rebuild the checked-in ICNS after changing the PNG. The script uses AppKit
and `iconutil` to create standard and Retina representations. The 1024 px
canvas has a 100 px transparent inset on each side, matching the measured
Dock footprint of Terminal. Smaller representations use whole-pixel insets.

<details>
<summary>Generation prompt</summary>

Use case: logo-brand. Asset type: final 1024x1024 square desktop app icon, original for Vesper, an elegant private cinema player named for the evening star. Create ONE exceptionally polished, instantly recognizable icon. A solid, deep ink midnight-blue squircle tile with slightly softer indigo in its upper left, edge-to-edge to the canvas, all four rounded corners intact, outside the squircle transparent. Center a single striking, wide geometric uppercase V monogram made of a boldly folded satin ribbon of evening light. Its broad left arm softly curves in from upper left in vermilion and tangerine; its right arm sweeps upward to the right in luminous golden apricot and pale amber, with a subtle dimensional overlap and a deep burnt-orange crease where the two converge at the softly rounded lower tip. Nest ONE clearly visible, crisp four-point champagne evening star in the negative space between the upper arms of the V, like the first star at twilight. Generous optical breathing room between star and arms, bold 16px legibility. V takes about 74% of tile width, optically centered. Refined, minimalist, clean vector-like contours with rich smooth gradients suggesting a projector's light. Restrained cinematic mood. Orthographic perfectly straight-on, no tilt. No lettering except the V symbol, no words, no extra stars, no particles, no landscape, no frame, no outline, no outer drop shadow, no mockup, no white surround. Finish to premium OS icon quality.

</details>
