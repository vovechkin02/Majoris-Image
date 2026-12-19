# Opt-in profiling executable: the installed library and ordinary tests have no probes.
executable(
  'profile-hdr-memory',
  'profile-hdr.vala',
  'memory-profile.c',
  image_sources,
  dependencies: image_deps + [math_dep, wayland_dep],
  include_directories: include_directories('../../src/gtk', '../../src/core', '.'),
  vala_args: ['--define=IMAGEVIEW_TEST', '--define=IMAGEVIEW_MEMORY_PROFILE'],
  c_args: ['-DIMAGEVIEW_TEST', '-DIMAGEVIEW_MEMORY_PROFILE'],
  build_by_default: false,
  install: false,
)

test('HDR memory evidence regression', python,
  args: isolated_runner + [python.full_path()] + files('test_memory_profile.py'),
  suite: 'unit', timeout: 75)
