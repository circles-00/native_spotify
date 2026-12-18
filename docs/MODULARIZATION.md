# Modularization Standard

This document defines the project modularization standard for C, Kotlin, and Rust code in this repository. It combines classic software decomposition principles with empirical refactoring practices so large translation units and UI screens can be split safely without introducing architectural drift or regressions.

## 1. File Size Targets

- **Target range (soft cap):** 300 to 500 lines of code (LOC) per source file.
- **Hard review trigger:** 800 LOC. Any file exceeding 800 LOC requires an explicit modularization review before adding new features, and new files should not be created above this threshold.
- **Exception criteria:** Generated tables, embedded assets, or tightly coupled state-machine dispatch tables may exceed the soft cap only when splitting would obscure invariants or force artificial indirection.

Size is a heuristic, not an end in itself. Never split a file arbitrarily by line count; always split along cohesive responsibility boundaries.

## 2. Theoretical Foundations

### Parnas Information Hiding

Following David Parnas (1972), modules should be decomposed around **design decisions that are likely to change**, not around sequential execution steps. Each module should hide its internal data representation, helper algorithms, and platform details behind a narrow, stable interface. Callers depend on what a module provides, never on how it stores or computes internal state.

### Hybrid Structural and Semantic Cohesion (Bavota / Tsantalis)

Empirical refactoring research by Bavota et al. and Tsantalis et al. demonstrates that effective module extraction relies on both:

1. **Structural cohesion:** Functions that read or mutate the same struct fields, share helper routines, or exchange closely related types belong together.
2. **Semantic cohesion:** Functions that operate on the same domain concept (for example, dialog overlays, player bar rendering, or search history popups) belong together even when they interact with a shared container struct.

When evaluating a split, verify that extracted functions minimize cross-file call chatter and share a single, nameable responsibility.

### Lakos Acyclic Dependency Graphs

Following John Lakos (*Large-Scale C++ Software Design*), physical file dependencies must form a **directed acyclic graph (DAG)**:

- Lower-level modules (primitives, data models, palette tokens, canvas helpers) must never include or call higher-level modules (scenes, controllers, feature screens).
- Sibling modules at the same architectural layer should avoid mutual dependencies. If two sibling files need shared helpers, extract those helpers into a lower-level shared unit rather than creating a cycle.
- Prefer levelized layering: `core` -> `ui` primitives -> feature scenes -> `platform` frontends.

## 3. Language-Specific Guidelines

### C17 (`src/core/`, `src/ui/`, `src/platform/`)

- **`static` by default:** Every helper function and file-scoped constant must be `static` unless it is explicitly part of the module's public or internal contract.
- **Minimal private headers (`*_internal.h`):** When a subsystem spans multiple `.c` files (such as `scene.c`, `scene_draw.c`, `scene_input.c`, and `scene_actions.c`), expose cross-file helpers only in a dedicated `*_internal.h` header within the same directory. Keep public headers (`*.h`) focused on the external API.
- **Forward declarations over transitive includes:** In headers, prefer forward declarations (`typedef struct Scene Scene;`) when only pointers are needed, and include heavy headers only in the `.c` files that dereference them.
- **No `extern` globals:** Avoid mutable global state shared across translation units via `extern`. Pass state explicitly through context structs (`Scene *`, `const View *`, `Canvas *`) or encapsulate module state behind accessor functions.
- **Readable formatting:** Preserve blank lines between logical steps, expand error branches, and format with `.clang-format`.

### Kotlin (`android/`)

- **Visibility boundaries:** Default helper functions, composables, and state holders to `private` (within a file) or `internal` (within a module). Expose `public` APIs only across module boundaries.
- **Compose decomposition:** Split large screen files by visual and behavioral responsibility (top-level screen scaffold, reusable row/card components, modal sheets/dialogs, and pure state/formatting helpers). Pass immutable state down and event callbacks up (unidirectional data flow).
- **Avoid god files:** Keep each screen file focused on orchestration and layout composition, moving reusable widgets and dialogs into dedicated files in the same package.

### Rust (`rust/`)

- **Module boundaries:** Organize crates into focused submodules (`mod foo;`) with explicit `pub(crate)` visibility for internal helpers and `pub` reserved for the crate's external FFI or library surface.
- **Pure logic separation:** Isolate protocol parsing, state transitions, and serialization from FFI shims and I/O wrappers so pure logic remains directly unit-testable.

## 4. Two-Pass Refactoring Workflow

Never mix structural file splits with behavioral changes or API redesigns in the same commit. Use a strict two-pass workflow:

1. **Pass 1 (Behavior-preserving structural split):**
   - Move existing functions and static helpers into their target files with minimal edits (signature visibility adjustments and `#include` updates only).
   - Keep function bodies, control flow, and ordering identical so diffs are easy to audit and `git blame -C` / `-M` tracks code movement cleanly.
   - Verify the full build and test suite pass with zero behavioral changes.
2. **Pass 2 (Dedicated design and cleanup):**
   - In separate follow-up commits, tighten interfaces, remove duplication, simplify control flow, or improve abstractions now that module boundaries are visible.
   - Keep each cleanup commit small, focused, and independently testable.

## 5. Characterization and Golden-Master Testing

Before splitting a large, complex file (especially UI rendering, layout, or input dispatch code), establish a **characterization test** (also known as a Golden-Master test) that locks in current observable behavior:

- **Deterministic inputs:** Construct fixed state fixtures without relying on live network calls, wall-clock drift, or platform windowing side effects.
- **Recorded output verification:** Wrap side-effect boundaries (such as the `Canvas` vtable in `src/ui/canvas.h`) with a deterministic recording mock to capture draw commands, text strings, rectangles, colors, and clip/unclip nesting.
- **Invariants and regression checks:** Assert structural invariants (for example, balanced `clip`/`unclip` depth and non-zero draw calls) alongside exact command counts and deterministic hashes across representative states.
- **Workflow:** Run the characterization test before Pass 1 to establish a baseline, then re-run it after Pass 1 to prove the structural split preserved rendering and behavior identically.
