# AVIF sequence content-light fix

The previous qualified dependency (libavif 1.2.1) crashed during
`avifEncoderFinish()` when a timed image track contained nonzero MaxCLL/MaxFALL.
The track's HDR-property writer was called with a null output-stream argument.
The adjacent one-line upstream-source patch supplies the active track stream.
Apply it to the libavif source package, not the Majoris-Image source package.
If a newer upstream dependency already contains the equivalent fix, retain that
fix rather than applying the patch twice. Confirm the actual code and tests.

Reference: https://github.com/AOMediaCodec/libavif/blob/v1.2.1/src/write.c

Rebuild and install matching libavif runtime and development packages. Meson
now requires the actual encode/decode probe for the enabled native sequence
profile. The complete qualification requires the capability and the registered
PQ/HLG 10/12-bit metadata test to pass. Merely changing a feature flag or using
an unpatched library does not qualify the dependency. Reduced diagnostics can
still explicitly disable sequence support; release qualification cannot.
