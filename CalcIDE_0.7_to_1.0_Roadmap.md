# CalcIDE 0.7 → 1.0 Roadmap

**Goal**: Complete rewrite of the core system for maximum performance and minimal footprint.  
**Philosophy**: Lean, fast core + everything else as packages.

**Core that stays (rewritten for performance)**:
- Tiny-C Compiler
- Bytecode VM
- Editor
- Shell
- Package system
- Pagefile + code cache
- Wi-Fi support

---

## Guiding Principles

1. **Performance first** — Every core subsystem is rewritten with speed, memory efficiency, and low latency as the primary goals.
2. **Minimal core** — Only what is required to write, compile, run, debug, and manage packages on-device stays in the base firmware.
3. **Everything else is a package** — Tools, media, games, extra networking, advanced UI, etc. move out of the core.
4. **Self-hosting preserved** — The compiler must still be able to compile itself on RP2350.
5. **Safety retained** — Runtime checks in the VM stay (null, bounds, stack, etc.). Performance improvements must not remove them.
6. **Clean architecture** — Clear HAL, modular components, and a codebase that is easier to optimize and maintain.

---

## What Moves Out of Core (Becomes Packages)

| Category | Features |
|----------|----------|
| **System tools** | Two-pane file manager (`fm`), cron + cron editor, `top`, encryption/decryption, full settings app, disk image mounting, `make` helpers, lock PIN extras |
| **Programming extras** | Advanced debugger views, interactive C prompt (`c`), `learn` course, code formatter (`fmt`), extra stats |
| **Networking extras** | Home Assistant, RSS, MQTT, email, weather, web IDE (optional), `wifitool` diagnostics |
| **Sound & media** | Synthesizer, tracker, `.song` player, WAV tools, bundled songs |
| **Games & graphics** | Game library, UI library, themes, individual games (snake, maze, mines, etc.) |
| **Other** | Units, vault, calendar, notes, timer, hexedit, db, zip/unzip, browse, basic, rpn, notify, worldclock, etc. |

**Minimal versions that may stay in core** (if needed for usability):
- Basic step/break debugger
- Simple screenshot (text or framebuffer)
- Essential Wi-Fi commands for updates and package fetching

---

## Package System Redesign (Linux-style)

The package system is rewritten to follow a clear, predictable layout similar to traditional Linux package managers.

### Directory Layout

| Path | Purpose |
|------|---------|
| `/bin/pkg/` | **Installed packages**. All package binaries, scripts, and supporting files live here after installation. Commands become available by being present in this tree (or via symlinks/aliases into `/bin`). |
| `/home/downloads/pkg/` | **Download staging area**. Packages are downloaded here first. |
| `/pkg/` (optional legacy) | May be kept temporarily for migration; new installs go to `/bin/pkg`. |

### Install Flow

1. `pkg install NAME` (or automatic on download)
2. Package is downloaded into `/home/downloads/pkg/NAME/`
3. Package is **automatically installed**:
   - Files are placed under `/bin/pkg/NAME/`
   - Executables/scripts are made available as shell commands
   - Dependencies are resolved and installed if needed
4. After successful install, `/home/downloads/pkg/` is **cleared** (the staging folder is emptied)

### Update Flow

1. `pkg update` (or `pkg update NAME`)
2. The existing installed package is **removed** from `/bin/pkg/NAME/`
3. The new version is downloaded to `/home/downloads/pkg/NAME/`
4. The new version is installed into `/bin/pkg/NAME/`
5. Staging area `/home/downloads/pkg/` is cleared

### Remove Flow

- `pkg remove NAME` deletes `/bin/pkg/NAME/` and unregisters its commands.

### Design Goals

- Installed packages are always under `/bin/pkg` — easy to inspect, backup, or wipe.
- Download area is ephemeral — no leftover partial downloads after a successful install.
- Updates are clean (remove old → install new) rather than in-place mutation.
- Shell discovers commands from installed packages automatically (presence in `/bin` or `/bin/pkg` + PATH).
- Low overhead: the core only needs to know how to stage, install, and clean.

### Package Contents (unchanged spirit, cleaner placement)

- `pkg.txt` metadata
- Compiled program → becomes a command
- Scripts (`.sh`) → become commands
- Headers → `/include` or package-local include
- Data files, themes, settings pages as before

---

## Version Roadmap

### 0.7 — Core Rewrite & Separation
**Theme**: Tear down and rebuild the core. Move non-core features to packages.

**Deliverables**:
- Complete rewrite of core subsystems (compiler front-end/back-end integration, VM, editor, shell, package manager, pagefile, code cache, Wi-Fi stack) focused on performance.
- New, tighter memory layout and allocation strategy.
- Package system rewritten with Linux-style paths (`/bin/pkg` for installed packages, `/home/downloads/pkg` for staging), automatic install on download, and clean update/remove behavior.
- Migration notes and a “reinstall classic features” package set.
- Measurable reductions in base firmware size and baseline RAM use.
- Self-hosting still works.

**Performance targets**:
- Faster VM dispatch (new interpreter structure).
- Lower memory overhead at the prompt.
- Faster compile times for typical programs.
- Snappier editor.

### 0.8 — Performance Deep Dive
**Theme**: Optimize the rewritten core.

**Deliverables**:
- Advanced VM optimizations (better dispatch, more fused opcodes, improved constant folding).
- Smarter code cache (better reuse, lower overhead).
- Editor responsiveness improvements (faster redraw, better large-file handling).
- Memory allocator refinements.
- Optional PSRAM support for boards that have it (larger heaps / caches).
- Benchmark suite comparing 0.66 vs. 0.8.

### 0.9 — Polish & Package Ecosystem
**Theme**: Make the slim core feel complete and the package system excellent.

**Deliverables**:
- Refined package dependency handling and metadata.
- High-quality packages for the most-used former built-ins (file manager, debugger extras, sound, game lib, etc.).
- Improved documentation and in-device help for the core.
- Stability and edge-case hardening.
- Optional “classic CalcIDE” meta-package that pulls in the old feature set.

### 1.0 — Stable Release
**Theme**: Fast, lean, reliable on-device C IDE.

**Deliverables**:
- Locked-in core performance and memory characteristics.
- Stable package format and tooling.
- Clear documentation of what is in the base system vs. packages.
- Full self-hosting verification.
- Release binaries for RP2350 (with/without Wi-Fi) and RP2040.

---

## Core Rewrite Focus Areas

| Subsystem | Rewrite Goals |
|-----------|---------------|
| **VM** | Faster dispatch, better fused instructions, tighter memory model, lower overhead while keeping safety checks |
| **Compiler** | Faster compilation, better constant folding, reduced peak memory during self-host |
| **Editor** | Lower latency, more efficient rendering, solid multi-file support without bloat |
| **Shell** | Minimal but fast; excellent file and package operations |
| **Package system** | Linux-style layout (`/bin/pkg` installed, `/home/downloads/pkg` staging), auto-install on download, clean update (remove + reinstall), low-overhead command registration |
| **Pagefile / Code cache** | Higher efficiency, faster loading of cached programs |
| **Wi-Fi** | Lean implementation sufficient for updates, package fetches, and basic networking |
| **Memory management** | Faster allocator, better fragmentation resistance, more predictable headroom |

---

## Success Criteria for 1.0

- Base firmware significantly smaller and uses less RAM than 0.66.
- Noticeably faster compile → run loop.
- VM executes typical programs faster.
- Self-hosting works reliably on RP2350.
- Users can restore previous functionality via packages.
- Clean, maintainable core codebase optimized for performance.

---

## Notes

- The rewrite prioritizes the on-device experience: edit, compile, run, debug, and manage packages with minimal friction and maximum speed.
- Features that are valuable but not essential to that loop move to packages so they do not tax the core.
- Performance measurements (compile time, VM throughput, RAM at prompt, firmware size) should be tracked from 0.7 onward.

*Roadmap for CalcIDE core rewrite — 0.7 to 1.0*

---

## What shipped in 1.0

| Success criterion | Status |
|---|---|
| Firmware smaller than 0.66 | Done: 28–44% less flash (Pico 2 W 1,084 → 787 KB; Pico 2 677 → 380 KB; Pico 694 → 392 KB). |
| Less RAM than 0.66 | Done: Pico 2 W static RAM 159 → 117 KB; the package index no longer takes a fixed 230 KB while `pkg` runs. |
| Faster compile → run | Done: the self-hosted compiler executes 1.64x fewer instructions compiling itself; the native compiler 1.24x fewer. |
| Faster VM (target 1.5x) | Partly: 1.24x fewer instructions on the general benchmark on the PC build. The SRAM-resident loop's gain on the PicoCalc is not measured yet; the hardware is untested. |
| Self-hosting works | Done, checked by the tests (cc1 == cc2), and through the `ccsrc` package. |
| Features restorable via packages | Done: `pkg install classic` (settings, fm, top, fmt, c, xfer, play, songs, theme, examples). |
| Clean core | Done: 17 modules removed from the firmware (see the README). |
| RP2350 and RP2040 support | Done: four builds (RP2350, RP2350 W, RP2040, and the new RP2040 W). |

Dropped on purpose: encryption and the vault, `learn`, `httpd` and the web IDE, `share`, `make`, `tracker`, `selftest`, `calcfetch`, disk-image creation (`mkimg`), wireless `xfer`, and the SD boot launcher builds.

Package layout as built: `/bin/pkg/NAME` (installed), `/home/downloads/pkg/NAME` (staging, emptied after each install), `/bin/pkg/installed.txt`, `/bin/pkg/commands.txt` (commands found automatically), headers to `/include`, themes to `/bin/themes`, and `/packages` on the SD card for installing without Wi-Fi.
