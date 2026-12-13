# Software and package qualification

Use a disposable provisioned Debian environment with a non-root build user,
matching native codec dependencies, Xvfb and permitted sandbox execution.
The normal full package profile requires the dependencies in `debian/control`;
reduced developer profiles are not complete shipping builds. Use matching codec
backports from `debian/dependencies/` where required.

```sh
meson setup build -Dextended_tests=true -Dglycin=enabled -Dsequence=enabled \
  -Dultrahdr=enabled -Dintrospection=enabled
sh tests/release/qualify-debian.sh --candidate build
```

The shared `qualify.py` runner checks configured features, mandatory Meson results,
ABI 6 symbols, installed consumers and fresh benchmark logs. The Debian wrapper
builds reproducible source archives and five packages, checks exact versions,
and runs both clean installation cycles. Installed tests cover C/Vala/GI,
conversion, HDR, editable pixels, thumbnails and representative GTK workflows.
The candidate profile is software-only. The same runner's release profile also
requires licensed RAW/corpus manifests and a valid release maintainer; supply
`-Draw_fixtures=/absolute/path` and `-Dimage_corpus=/absolute/manifest` and omit
`--candidate` when those prerequisites are available.

Evidence and logs describe only actual completed runs. Retain the package checksums,
source fingerprint and both installation logs. Application workflow integration,
physical HDR/GPU/stylus testing and distribution publication approval belong to
the consuming application or distribution release process; this repository no
longer orchestrates their worksheets or publication decisions. Representative
consumers are not evidence of actual application integration.

Create deterministic source artifacts outside the source tree:

```sh
python3 tests/release/source_release.py --zip /tmp/majoris-image-source.zip
python3 tests/release/source_release.py --archive /tmp/majoris-image-source.tar.gz
python3 tests/release/check_release_modes.py /tmp/majoris-image-source.tar.gz
```

The packaging tools preserve required executable modes and exclude build output.
Only the ABI 6 symbol inventories are active. Keep historical release records in
the changelog. Rebuild consumers using matching development packages. The current
source release does not imply a passed native build, installation cycle or measured
performance comparison; retain actual evidence from the provisioned environment.
