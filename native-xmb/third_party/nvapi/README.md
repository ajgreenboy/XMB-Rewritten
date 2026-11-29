# NVAPI public headers (vendored subset)

NVIDIA's official public NVAPI SDK. `xmb-gpu-profile` (`src/gpu_profile_cli.cpp`) uses only its Driver Settings (DRS)
interface, and loads `nvapi64.dll` from the Windows system folder at run time through `nvapi_QueryInterface`, so no
import library and no NVIDIA binary is built into or shipped with this tree.

- Upstream: https://github.com/NVIDIA/nvapi (branch `main`, commit message "R620-Developer SDK")
- Commit: `51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e` (2026-11-10)
- Licence: MIT, NVIDIA CORPORATION & AFFILIATES (`LICENSE` is upstream's `License.txt`)
- Local modifications: none. The files are byte-for-byte upstream.

| File | SHA-256 | Used for |
|------|---------|----------|
| `NvApiDriverSettings.h` | `F90B9E286930B6BEEC64D99FAD9A35EC4594239AB30CE099F1A82EFC2C1BF0AE` | `VSYNCMODE_ID` and the `VSYNCMODE_*` values |
| `nvapi_interface.h` | `553E74136D7527C296BEC86B41D9BB2F2913A581F06D06E302057D31849618B7` | the function ids passed to `nvapi_QueryInterface` |
| `LICENSE` | `52F7F5B6B1DC4A4DFB075CA150D5D9F5E6334CBCAF45A08873FD8B78BFA79874` | |

Not vendored: `nvapi.h` (1.4 MB) and the `nvapi_lite_*.h` files it includes, and the import libraries. The handful of DRS
types the helper needs (`NVDRS_SETTING_V1`, `NVDRS_PROFILE_V1`, the status codes) are restated in `src/nvapi_drs.h`
with the upstream line numbers they come from (`nvapi.h` SHA-256
`6969BF2E9657F9C113B592333E26213ABE8D50390137B6B49E6F5599C99DFD9B` at the commit above) and checked by `static_assert`s on
their sizes. `xmb-gpu-profile-tests` also checks every function id the helper uses against `nvapi_interface.h` and every
setting value against `NvApiDriverSettings.h`.

`nvapi_QueryInterface` is an export of `nvapi64.dll`, not a declaration in any public header.