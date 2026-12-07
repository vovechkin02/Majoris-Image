# Required ICC.2 dependency

Package a security-maintained upstream iccDEV release (2.3.1 or later) for the
Majoris Debian 13 repository. The upstream CMake build exports the
`RefIccMAX::IccProfLib2` target. Build the shared library with C++17, install its
headers, and supply its generated runtime/development Debian packages. The
worker links the shared CMM directly; it does not invoke ICC command-line tools.

The Majoris development-package contract is `libiccproflib-dev` with a real
`iccproflib.pc`. The adjacent template is for the dependency packager: substitute
actual installed prefix, multiarch library directory, include directory containing
`IccCmm.h`, and upstream version; verify the actual library basename and use the
package's real linker flags. Do not install a stub, empty package, or unresolved
template. Include the real shared-library dependency and symbols/shlibs metadata
so dpkg-shlibdeps identifies the runtime package. Pin the upstream source revision,
record its build options, include applicable security fixes, and preserve its license.

Upstream: https://github.com/InternationalColorConsortium/iccDEV
Build documentation: https://github.com/InternationalColorConsortium/iccDEV/blob/master/docs/build.md

The ImageKit configure-time C++ link probe and registered ICC.2 CMM tests are
mandatory. The adapter uses an isolated, explicitly validated RGB-to-D50 XYZ MPE. It
supports bounded matrix, CLUT, curve and calculator pipelines, including
validated spectral projections. For ICC.2 D2B1 input, use the general iccDEV
color selector with the D2B flag; the colorimetric-only selector excludes
D2B tags in ICC.2. The adapter rejects unintended fallback transforms.
Unrestricted material/fluorescent PCS and application-defined dynamic
environments remain outside the supported contract.
