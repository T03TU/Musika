# Third-Party Notices and License Information

## Musika License & Copyright

**Musika**  
Copyright (C) 2026 MusikaAudio

This program is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public License** as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version (`AGPL-3.0-or-later`).

This program is distributed in the hope that it will be useful, **WITHOUT ANY WARRANTY**; without even the implied warranty of **MERCHANTABILITY** or **FITNESS FOR A PARTICULAR PURPOSE**. See the GNU Affero General Public License in [LICENSE](LICENSE) (installed as `LICENSE.txt`) for full terms and conditions.

- **Corresponding Source:** <https://github.com/T03TU/Musika>
- **License Text:** [LICENSE](LICENSE) (`LICENSE.txt` in installed copies)

---

## Bundled and Linked Third-Party Components

Installed binary distributions of Musika include copies of applicable third-party license texts under the `Licenses/` directory alongside `LICENSE.txt` and `NOTICE.md`.

### Runtime & Application Dependencies

| Component | License | Notice / Location |
| --- | --- | --- |
| **JUCE 8.0.4** | GNU AGPL-3.0 (open-source license used by Musika) | `Licenses/JUCE.md` — <https://github.com/juce-framework/JUCE> |
| **Steinberg VST3 SDK** (via JUCE `juce_audio_processors`) | GNU GPL-3.0 (combined with Musika under AGPL-3.0 §13) | `Licenses/VST3.txt` — *VST is a registered trademark of Steinberg Media Technologies GmbH.* |
| **FLAC** (via JUCE `juce_audio_formats`) | BSD License | `Licenses/FLAC.txt` |
| **Ogg Vorbis** (via JUCE `juce_audio_formats`) | BSD-3-Clause License | `Licenses/Ogg Vorbis.txt` |
| **Independent JPEG Group (`jpeglib`)** (via JUCE `juce_graphics`) | Independent JPEG Group License | `Licenses/JPEG.txt` |
| **libpng** (via JUCE `juce_graphics`) | libpng / zlib License | `Licenses/libpng.txt` |
| **zlib** (via JUCE `juce_core`) | zlib License | `Licenses/zlib.txt` |
| **HarfBuzz** (via JUCE `juce_graphics`) | Old MIT License | `Licenses/HarfBuzz.txt` |
| **SheenBidi** (via JUCE `juce_graphics`) | Apache License 2.0 | `Licenses/SheenBidi.txt` |
| **Microsoft Visual C++ Redistributable Runtime** | Microsoft Software License Terms | Redistributable MSVC x64 runtime DLLs packaged by the Windows installer |

### Test-Only Dependencies (Not Distributed in `Musika.exe`)

| Component | License | Usage |
| --- | --- | --- |
| **Catch2 v3.7.1** | Boost Software License 1.0 | Used exclusively to compile and run `MusikaTests`; not linked into or distributed with `Musika.exe` or the Windows installer. |

### Optional Steinberg ASIO SDK (Excluded from Official Releases)

Musika's CMake build provides an opt-in `MUSIKA_ENABLE_ASIO` option (`OFF` by default). Official Musika releases and binary distributions are built with `MUSIKA_ENABLE_ASIO=OFF`. Steinberg's proprietary ASIO SDK is **not** included in this repository, **not** linked into official AGPL-3.0 binaries, and **not** redistributable with AGPL-3.0 builds; enabling `-DMUSIKA_ENABLE_ASIO=ON` is strictly for private, local, non-redistributed builds by developers who have obtained the ASIO SDK directly under Steinberg's license terms.
