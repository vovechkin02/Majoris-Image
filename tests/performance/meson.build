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

avif_animation_generator = executable('make-avif-animation', '../support/make_avif_animation.c',
  dependencies: avif_dep, build_by_default: false, install: false)

sequence_meter = executable('measure-sequence-worker', 'measure-sequence-worker.c',
  build_by_default: false, install: false)

test('Sequence performance evidence regression', python,
  args: isolated_runner + [python.full_path()] + files('test_sequence_profile.py') + [sequence_meter],
  suite: 'unit', timeout: 75)

# Opt-in admission latency measurement, not a timing-sensitive CI gate.
executable('benchmark-preparation-admission',
  'benchmark-preparation-admission.c', '../../src/gtk/preparation-admission.c',
  dependencies: glib_dep, include_directories: include_directories('../../src/gtk'),
  build_by_default: false, install: false)
