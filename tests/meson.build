if get_option('tests')
  python = find_program('python3')

  test(
    'Native allocator ownership policy',
    python,
    args: [meson.current_source_dir() / 'release/test_native_ownership.py'],
    suite: 'unit',
  )
  # Enforce the repository's declaration-documentation contract in all test builds.
  test(
    'Source declaration documentation',
    python,
    args: [
      meson.current_source_dir() / 'release/check_source_docs.py',
      '--source-root',
      meson.project_source_root(),
    ],
    suite: 'unit',
  )
  test(
    'Performance baseline acceptance policy',
    python,
    args: [meson.current_source_dir() / 'release/test_compare_performance.py'],
    suite: 'unit',
  )
  test(
    'Extended viewer-memory diagnostic policy',
    python,
    args: [meson.current_source_dir() / 'release/test_memory_diagnostics.py'],
    suite: 'unit',
  )
  test(
    'GPU profiling subprocess safety policy',
    python,
    args: [meson.current_source_dir() / 'release/test_gpu_profiler.py'],
    suite: 'unit',
  )
  test(
    'RAW fixture and physical GPU preflight policy',
    python,
    args: [meson.current_source_dir() / 'release/test_platform_qualification.py'],
    suite: 'unit',
  )
  fs = import('fs')
  isolated = files('support/run_isolated.py')
  fixture_dir = meson.current_source_dir() / 'fixtures'
  fixture_build_dir = meson.current_build_dir()
  installed_viewer_source = files('release/test-installed-viewer.vala')
  installed_gainmap_source = files('release/test-installed-gainmap.vala')
  test_zlib = dependency('zlib')

  # Deep codec regressions exercise implementation requests without installing that API.
  subdir('private-core')

  # Packaging and installed consumers use the generated large.tiff in this directory.
  fixture_maker = executable('make-fixtures', 'support/make-fixtures.c', dependencies: native_api)
  fixtures = custom_target(
    'large and animated fixtures',
    output: [
      'large.tiff',
      'animated.gif',
      'animated.webp',
      'jpeg2000.jp2',
      'profiled.png',
      'profiled.tiff',
      'adobe.png',
      'gray-profile.png',
      'still.webp',
      'navigation.jpg',
      'photo-workload.jpg',
    ],
    command: [fixture_maker, '@OUTPUT@'],
    build_by_default: true,
  )
  large_tiff_fixture = fixtures[0]
  animated_gif_fixture = fixtures[1]
  animated_webp_fixture = fixtures[2]
  profiled_png_fixture = fixtures[4]
  still_webp_fixture = fixtures[8]
  navigation_jpeg_fixture = fixtures[9]

  extra_formats = custom_target(
    'legacy and APNG fixtures',
    input: 'support/make_formats.py',
    depend_files: files('fixtures/heic-sequence.heic'),
    output: [
      'fallback.qoi',
      'partial.apng',
      'orientation-1.tiff',
      'orientation-2.tiff',
      'orientation-3.tiff',
      'orientation-4.tiff',
      'orientation-5.tiff',
      'orientation-6.tiff',
      'orientation-7.tiff',
      'orientation-8.tiff',
      'fallback.bmp',
      'fallback.ico',
      'fallback.tga',
      'fallback.dds',
      'fallback.pgm',
      'invalid-profile.png',
      'srgb.png',
      'cicp.png',
      'infinite.heic',
      'offset.heic',
      'invalid-timing.heic',
      'rate.heic',
      'composition.heic',
      'trimmed.heic',
      'linear.qoi',
      'partial-repeat.heic',
      'wide.apng',
      'glycin-rgb16.png',
      'glycin-rgba16.png',
      'glycin-gray16.png',
      'glycin-gray-alpha16.png',
      'delta-pq.apng',
      'delta-hlg.apng',
      'navigation.apng',
      'sdr-cicp.png',
      'gamma.png',
    ],
    command: [python, '@INPUT@', profiled_png_fixture, '@OUTPUT@'],
    build_by_default: true,
  )
  fallback_qoi_fixture = extra_formats[0]
  partial_apng_fixture = extra_formats[1]
  wide_apng_fixture = extra_formats[26]
  hdr_delta_apng_fixture = extra_formats[31]


  # Long APNGs exercise cursor scaling; the larger composited source tests
  # partial-frame blending and disposal behavior with realistic pixel regions.
  apng_perf_fixtures = custom_target(
    'APNG decoder scaling fixtures',
    input: 'support/make_apng_benchmarks.py',
    output: [
      'animation-10.apng', 'animation-50.apng', 'animation-100.apng',
      'animation-composite.apng',
    ],
    command: [python, '@INPUT@', '@OUTPUT@'],
  )

  worker_env = environment(
    {'MAJORIS_IMAGE_WORKER': worker.full_path(), 'G_DEBUG': 'fatal-criticals'},
  )

  subdir('unit')
  # Integration tests also use the fault-injection executable.
  subdir('security')
  subdir('integration')
  subdir('benchmarks')
endif
