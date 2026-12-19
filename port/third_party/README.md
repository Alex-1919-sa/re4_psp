# Third-party code

Two Media Engine libraries by mcidclan (m-c/d), MIT licence (LICENSE.md in each folder), unmodified:

| Folder | Source | Commit |
|---|---|---|
| `me-core-mapper/` | https://github.com/mcidclan/psp-media-engine-custom-core | 0197c99ea581d728188af30ccfd9bb5f7afe6280 |
| `me-mist/` | https://github.com/mcidclan/psp-media-engine-mist | 68c95326eb54ea448cfa6e77c209d38584181465 |

Samples, the VME library sources and the CMake files are left out. `Makefile` builds both into `build/me` (called by
`port/tools/link.py`), with the flags of the original CMake files; me-mist is built with `PRX_FREE`.
