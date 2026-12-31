# Native pixel reference fixtures

These fixtures are the self-contained synthetic pixel-layout reference samples
used by `tests/native_test.c`. Raw samples cover 4x3 layouts across 8/10/12/16/32-bit
integer, half-float and 32-bit float storage, planar and interleaved layouts,
padded strides, gray/RGB/RGBA/CMYK/YCbCr and straight/premultiplied alpha.
`manifest.json` records every raw and expected SHA-256 digest plus the layout
fields (dimensions, channels, sample format, valid/container bits, endianness,
planes, stride, alpha association and policy notes).

All 21 `*.expected.rgba` files follow the documented RGBA8 preview policies.
For three samples the expected file is recomputed from the raw bytes according
to those policies:

- `rgba8_premul`: the raw bytes are premultiplied (P=(C*A+127)/255); the preview
  unpremultiplies with `c'=min(255,(P*255+A/2)/A)` and maps `A=0 -> RGB=0`.
- `cmyk8`: `R=(1-C)(1-K)`, `G=(1-M)(1-K)`, `B=(1-Y)(1-K)` with round-half-up
  scaling and alpha=255.
- `ycbcr8`: BT.601 full-range (`R=Y+1.402(Cr-128)`,
  `G=Y-0.344136(Cb-128)-0.714136(Cr-128)`, `B=Y+1.772(Cb-128)`), round-half-up
  clamp and alpha=255.

`tests/native_test.c` additionally covers the 10 boundary classes, loss/policy
refusals, NaN/Inf rejection, HDR clamp diagnostics, cancellation and budgets.
