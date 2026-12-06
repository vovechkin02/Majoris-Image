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
mandatory. The new adapter is intentionally limited to explicit RGB/D50 XYZ
colorimetric matrix and float CLUT pipelines, not arbitrary iccMAX calculators,
spectral transforms, or dynamic connection conditions.
