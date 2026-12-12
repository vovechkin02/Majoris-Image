# The same implementation is compiled once for private codec regression executables.
# Only the three private request types and their test entry points are visible here.
private_core = static_library(
  'imagekit-private-test-core',
  core_sources + files('export-options.vala'),
  dependencies: core_dependencies,
  include_directories: include_directories('../..', '../../native',
    '../../src/core', '../../src/core/execution', '../../src/core/export'),
  vala_args: core_vala_args + ['--define=PRIVATE_CODEC_TESTS'],
  vala_header: 'majoris-image.h',
  vala_vapi: 'imagekit-private-test-core.vapi',
  install: false,
)
private_core_api = declare_dependency(
  link_with: private_core,
  include_directories: include_directories('.'),
  dependencies: core_dependencies,
)
