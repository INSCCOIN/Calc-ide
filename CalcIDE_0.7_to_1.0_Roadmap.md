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

## Version Roadmap

### 0.7 — Core Rewrite & Separation
**Theme**: Tear down and rebuild the core. Move non-core features to packages.

**Deliverables**:
- Complete rewrite of core subsystems (compiler front-end/back-end integration, VM, editor, shell, package manager, pagefile, code cache, Wi-Fi stack) focused on performance.
- New, tighter memory layout and allocation strategy.
- Package system capable of cleanly installing/removing the former built-in features.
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
| **Package system** | Reliable, low-overhead install/remove, good dependency support |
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
