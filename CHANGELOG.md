# Changelog

## 1.0.0 (2026-12-16)

First independent release of `quirewise-pixel`, ABI 1.

### Added

- Public C11 header `include/quirewise/pixel/pixel.h` and installed CMake
  package `QuirewisePixel` (`Quirewise::Pixel`), static and shared builds,
  installed-package consumer example, and deterministic release archives with
  `SHA256SUMS` generation/verification.
- Four 8-bit formats: `GRAY8`, `RGB24`, `RGBA32` (straight alpha) and
  `RGBA32_PREMUL` (premultiplied alpha), row-major top-down with arbitrary
  strides and zeroed output padding.
- Ownership contract: library heap allocation, NULL/double-release-safe
  `qwpixel_image_release`, output reset on failure, and no implicit alpha
  flattening.
- Exact integer pixel conversion (including integer BT.601 luma and opaque
  alpha discard), premultiply/unpremultiply with documented quantization bounds
  (exhaustively verified), planar channel unpack/pack, strict-rectangle crop.
- Affine sampling: nearest, bilinear and area/coverage modes; axis-aligned
  exact box integration and adaptive supersampling for rotated/sheared
  matrices; clamp and transparent edge modes; filtering in premultiplied
  colour space (no black/white fringes); band-consistent output.
- Porter-Duff source-over compositing for any source/destination format pair,
  clipped offsets, global opacity and premultiplied destinations with exact
  integer rounding.
- Resource budgets, cancellation polling and comprehensive negative/error
  handling.
- Deterministic fuzz smoke test with guard canaries, deterministic
  microbenchmark tool, CI and release workflows, and documentation including
  operator capability matrix, extension list and Image/PDF migration map.
- Six-class release archives (`tools/make_release.py build-all`): source
  snapshot, static package, shared package, public-header archive, CMake
  package archive and outer `SHA256SUMS`; `verify` checks outer and inner
  manifests plus archive hygiene and rejects tampered or internal-path
  entries.
- Neutral, self-contained public documentation and source comments: no
  internal planning paths, local absolute paths or task identifiers.
- Migration map recording the old Image helpers and the PDF raster resampler
  semantics used as input; no Image/SDK source files are included.

### Verification

Windows x64 (GCC 15.2.0): static and shared CTest 4/4 suites pass; static and
shared installed consumers run; Zig CC and G++ compile the installed header;
all six release archives build, verify and pass tamper/source-rebuild checks.
MSVC, clang, Linux/macOS CTest runs and sanitizer runs are not yet executed
locally; CI workflow definitions cover Linux/macOS/Windows.

### Deliberately not included

Image codecs/containers, 16-bit/packed/float formats, colour management, blend
modes other than source-over, bicubic/Lanczos filters, wrap/mirror edges,
PDF-specific raster semantics and document scan correction. See
`docs/capability-matrix.md` for the full status table and extension list.
