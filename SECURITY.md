# Security policy

## Supported versions

| Version | Supported |
|---|---|
| 1.0.x | yes |

## Reporting a vulnerability

Report suspected memory-safety or denial-of-service issues privately to the
maintainers (open a GitHub security advisory on this repository, or email the
address listed in the organisation profile). Please do not open a public issue
before a fix is available.

Include the smallest input that reproduces the problem, the build flags, the
entry point, the platform and whether a compiler sanitizer was enabled.

## Design notes

- Every operation validates the full structural contract before writing:
  non-NULL buffers, known format, width/height in `[1, 32768]`, non-overflowing
  `width*channels` and `stride*height`, `stride >= width*channels`,
  `size == stride*height`, matching dimensions/formats, disjoint source and
  destination byte ranges, and valid options (`struct_size`, mode, edge,
  matrix finite).
- All writes are confined to `[dst->pixels, dst->pixels + dst->size)`; row
  padding is written only inside the declared stride. The fuzz smoke test
  surrounds every buffer with guard bytes and rejects out-of-bounds writes.
- Integer arithmetic that can overflow uses `size_t`/`uint64_t` checks or
  guards: `width*channels` (width <= 32768, channels <= 4), `stride*height`
  checked against `SIZE_MAX`, composite formulas use 64-bit products, and the
  affine path guards casts to indices with range checks before conversion.
- Resource budgets default to 20,000,000 pixels and 80,000,000 bytes; explicit
  overrides are caller-controlled. Sampling also bounds the destination by the
  same budget before writing. Allocation failure is reported as
  `OUT_OF_MEMORY`; budget overrun as `RESOURCE_LIMIT`.
- All large inputs to sampling are bounded by the destination budget and by
  the image side cap; rotated/sheared supersampling is capped at 16x16 per
  destination pixel. Pathological finite matrices (very large scale) reduce to
  clamped/zero output without out-of-bounds access.
- No global mutable state exists; the library allocates and frees only through
  the C heap, and returns no partially populated success value.
- There is no file I/O, codec parsing or untrusted compressed input in this
  package; the attack surface is caller-provided raw pixel buffers and affine
  matrices.
- The release build can be compiled with sanitizers by the caller
  (`-DCMAKE_C_FLAGS=-fsanitize=address,undefined` on GCC/Clang); sanitizer runs
  are recorded as open verification items until executed on a supported host.
