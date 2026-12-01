# Need for Speed: ProStreet — in the browser

A from-scratch **static recompilation** of the 2007 PC game *Need for Speed: ProStreet*. The x86 executable is lifted to C ahead of time, compiled to **WebAssembly**, and run in the browser with a hand-written Win32 / Direct3D 9 / D3DX high-level emulation layer — **WebGPU** for rendering, **Web Audio** for sound.

**The browser is the primary target.** A native Linux build exists as a secondary target for testing (see [Native build](#native-build-secondary)).

<img width="1642" height="911" alt="image" src="https://github.com/user-attachments/assets/8e898882-bb85-4f7c-ac73-a1ad06defed2" />

> **Status: playable in the browser.** Boots intro movies, creates and loads profiles via OPFS, navigates menus, selects cars, streams tracks, renders via WebGPU, plays audio via Web Audio, and completes full Race Day races. Details in [`docs/milestones.md`](docs/milestones.md).

**Bring your own copy of the game.** This repository contains no game code, game data, shaders, or Microsoft DLLs. Everything derived from the game (lifted C, images, shader blobs) is generated locally and git-ignored.

> Not affiliated with or endorsed by Electronic Arts. *Need for Speed* and *ProStreet* are trademarks of Electronic Arts Inc.

---

## Play in the browser

### 1. Prerequisites

- Linux x86-64 with GCC/Clang, `make`, Python 3.10+ (`pip install capstone pefile`)
- Node.js 20+
- WASI-SDK in `deps/wasi-sdk` (the script pins the version and downloads it):
  ```bash
  scripts/install_wasi_sdk.sh
  ```
- A Chromium-based browser with WebGPU enabled
- Your own installed copy of *Need for Speed: ProStreet* (PC)

### 2. Point at your game files

```bash
# 1. Your game directory:
ln -s "/path/to/Need for Speed ProStreet" game

# 2. An unpacked, unprotected memory image of nfs.exe, then verify it:
python3 scripts/verify_target.py artifacts/nfs.exe.unpacked

# 3. The retail executable (provides the complete .data / .rsrc sections):
export PROSTREET_HEADER_IMAGE="/path/to/Need for Speed ProStreet/nfsps.exe"
```

### 3. Lift, build, serve

```bash
scripts/lift_boot.sh artifacts/nfs.exe.unpacked   # x86 → C shards (~10–15 GB RAM; use J=2/J=4 on smaller machines)
scripts/build_wasm.sh                             # → out/wasm/prostreet.wasm (~99 MB)
cd web && npm ci && node build.mjs && cd ..       # web frontend + WGSL shader pipeline
node web/tools/serve-prostreet.mjs --port 8080
```

Open **http://localhost:8080/** in your browser and play.

### 4. Verify headlessly

```bash
node web/tools/browser-prostreet.mjs --secs 30 --gpu
```

---

## Verified target

The lifter operates on `artifacts/nfs.exe.unpacked`, checked by `scripts/verify_target.py`:

| Property | Value |
|---|---|
| `.text` SHA-256 | `963934d66f447eb21e81ca66f0df8d8e8d2a598acc9f0726c3dc1e68b5e65e31` |
| Machine / image base | i386 (`0x014c`) / `0x00400000` |
| Entry point | `0x00828c25` (`_WinMainCRTStartup`) |
| Functions lifted | 56,140 (+ 4,950 `diabolus` functions) |
| Imports bound | 371 across 15 DLLs |

Only the `.text` hash is verified — rebuild tools reorder sections or pad files differently, so the overall file hash may vary. SecuROM repacks often strip `.rsrc` or rename it to `.HEAVEN`; `PROSTREET_HEADER_IMAGE` (the full ~28.7 MB retail `nfsps.exe`) ensures all 34 shader effects load.

---

## What works in the browser

- **Win32 / D3D9 / D3DX HLE** — 371 imports bound across 15 DLLs; all 34 `IDI_*_FX` effects parsed and bound
- **Shaders** — 591/591 precompiled D3D9 shader blobs translated to WGSL, validated with `naga` (`scripts/validate_wgsl.sh`)
- **Game systems** — `GLOBALA.BUN` / `GlobalMemoryFile.bin` streaming, `ATTRIBUTES.BIN` parsing, car geometry/textures
- **Rendering** — WebGPU pipeline with vertex pulling, uniform buffers, and textures
- **Audio** — Web Audio mixing of EA's dynamic AEMS sound modules
- **Input & saves** — keyboard/gamepad input, OPFS persistent profile saves

## Native build (secondary)

The native Linux binary boots headlessly and is used for regression testing (offline frame dumps via a software rasterizer; interactive display and audio are not implemented):

```bash
STRICT=1 scripts/build_runtime.sh
scripts/run_boot.sh artifacts/nfs.exe.unpacked 60                                  # boot + log
PROSTREET_FRAMEDUMP=300 scripts/run_boot.sh artifacts/nfs.exe.unpacked 15          # dump a frame to .ppm
```

---

## How it works

| Path | Description |
|---|---|
| `lifter/tools/` | x86-32 → C lifter (Capstone), shader disassembler, WGSL translator |
| `lifter/runtime/` | C runtime: memory, CPU state, Win32 + D3D9/D3DX HLE |
| `web/` | Browser host: WebAssembly worker, WebGPU renderer, Web Audio, OPFS filesystem |
| `scripts/` | Lifter, build, verification, and run scripts |
| `tests/`, `docs/` | Tests; design docs, milestones, and roadmaps |

More detail: [`docs/phase3-lifter.md`](docs/phase3-lifter.md) (lifter), [`docs/import-coverage.md`](docs/import-coverage.md) / [`docs/d3dx-coverage.md`](docs/d3dx-coverage.md) (HLE), [`docs/web-build-and-hle-port-guide.md`](docs/web-build-and-hle-port-guide.md) (web port), [`docs/ROADMAP.md`](docs/ROADMAP.md).

## Credits

- Based on the recompilation architecture of [th0mk/nfsu2-web](https://github.com/th0mk/nfsu2-web) (MIT) and Talha Müderrisoğlu's static recompilation work.
- Concepts inspired by [N64: Recompiled](https://github.com/N64Recomp/N64Recomp) and [XenonRecomp](https://github.com/hedge-dev/XenonRecomp).
- Parts of this project were developed with AI coding assistants.

Third-party attributions: [`THIRD_PARTY.md`](THIRD_PARTY.md).

## License

MIT — see [`LICENSE`](LICENSE).
