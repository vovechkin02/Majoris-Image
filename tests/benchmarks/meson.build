benchmark_program = executable(
  'majoris-image-benchmark',
  'benchmark.vala',
  dependencies: core_api,
  vala_args: ['--pkg', 'posix'],
)
scheduler_benchmark = executable(
  'benchmark-scheduler',
  ['benchmark-scheduler.vala', scheduler_source],
  dependencies: [gio, gee],
)
foreach count : ['1200']
  benchmark(
    'Scheduler cancellation-heavy queue ' + count,
    scheduler_benchmark,
    args: [count, '75'],
    suite: 'performance',
    timeout: 120,
  )
endforeach

native_benchmark = executable(
  'majoris-image-native-benchmark',
  'benchmark-native.c',
  dependencies: native_api,
)
presentation_benchmark = executable(
  'benchmark-presentation',
  ['benchmark-presentation.c', '../../src/gtk/hdr-presentation.c', '../../native/hdr-transfer.c'],
  include_directories: include_directories('../../src/gtk', '../../native'),
  dependencies: [math, gio],
)
benchmark(
  'HDR and wide-gamut presentation conversion',
  presentation_benchmark,
  suite: 'performance',
  timeout: 120,
)
worker_output_benchmark = executable(
  'benchmark-worker-output',
  ['benchmark-worker-output.c', '../../src/core/execution/worker-output-reader.c'],
  dependencies: [core_api, c_compiler.find_library('dl')],
  link_args: [
    '-Wl,--wrap=open,--wrap=open64,--wrap=fstat,--wrap=fstat64',
    '-Wl,--wrap=g_try_malloc',
  ],
)
benchmark(
  'Bounded worker output memory and throughput',
  python,
  args: isolated + [
    python.full_path(),
    files('benchmark_worker_output.py'),
    worker_output_benchmark,
  ],
  suite: 'performance',
  timeout: 900,
)
workloads = [
  'export-png=' + (fixture_build_dir / 'large.tiff'),
  'export-jxl=' + (fixture_build_dir / 'large.tiff'),
  'export-tiff=' + (fixture_build_dir / 'large.tiff'),
  'open=' + (fixture_dir / 'rgb16.png'),
  'render=' + (fixture_build_dir / 'photo-workload.jpg'),
  'jpeg=' + (fixture_build_dir / 'photo-workload.jpg'),
  'large-tiff=' + (fixture_build_dir / 'large.tiff'),
  'pages=' + (fixture_dir / 'multipart.exr'),
  'stream=' + (fixture_dir / 'rgb16.png'),
  'cancel=' + (fixture_dir / 'corrupt.bin'),
  'thumbnail=' + (fixture_build_dir / 'photo-workload.jpg'),
  'icc=' + (
    fixture_build_dir / 'profiled.png'
  ),
  'tile=' + (
    fixture_build_dir / 'large.tiff'
  ),
  'tiles=' + (
    fixture_build_dir / 'large.tiff'
  ),
  'hdr-sdr=' + (
    fixture_dir / 'multipart.exr'
  ),
  'animation=' + (
    fixture_build_dir / 'animated.gif'
  ),
]

transfer_benchmark = executable(
  'benchmark-export-transfer',
  [
    'benchmark-export-transfer.vala',
    'benchmark-export-bytes.c',
    '../../src/core/export/export-transfer.c',
  ] + remote_publication_sources,
  dependencies: core_api,
  include_directories: include_directories('../../src/core/export'),
  vala_args: ['--pkg', 'posix', '--define=PROFILE_TIMINGS_ONLY'],
  link_args: [
    '-Wl,--wrap=g_bytes_new_take',
    '-Wl,--wrap=g_file_replace_async',
    '-Wl,--wrap=g_file_replace_finish',
  ],
)
benchmark(
  'Encoded export transfer memory and throughput',
  python,
  args: isolated + [
    python.full_path(), '-B', files('benchmark_export_transfer.py'), transfer_benchmark,
  ],
  suite: 'performance',
  timeout: 900,
)
if get_option('glycin').enabled()
  workloads += [
    'fallback=' + (fixture_build_dir / 'fallback.qoi'),
    'fallback16=' + (fixture_build_dir / 'glycin-rgb16.png'),
    'animation-apng=' + (fixture_build_dir / 'partial.apng'),
    'animation-apng-50=' + (fixture_build_dir / 'animation-50.apng'),
    'animation-apng-composite=' + (fixture_build_dir / 'animation-composite.apng'),
  ]
endif
if get_option('raw_fixtures') != ''
  workloads += [
    'raw-develop=' + (
      get_option('raw_fixtures') / '350D.CR2'
    ),
  ]
endif
benchmark(
  'Public API performance',
  python,
  suite: 'performance',
  timeout: 900,
  args: isolated + [
    python.full_path(),
    files('run_benchmarks.py'),
    '--build',
    meson.project_build_root(),
    '--worker',
    worker,
    '--fault-worker',
    worker_fault,
    '--executable',
    benchmark_program,
  ] + workloads,
  depends: [fixtures, extra_formats, apng_perf_fixtures, worker, worker_fault],
)

benchmark(
  'Native pixel output and JPEG XL encoding performance',
  python,
  suite: 'performance',
  timeout: 1800,
  env: {'VIPS_CONCURRENCY': '2'},
  args: isolated + [
    python.full_path(),
    files('run_benchmarks.py'),
    '--build',
    meson.project_build_root(),
    '--executable',
    native_benchmark,
    '--native',
    'mif1-3b-16mp',
    'mif1-4b-16mp',
    'mif1-lazy-16mp',
    'jxl-rgb-16mp',
    'jxl-rgba-16mp',
    'jxl-hdr-lossless',
  ],
)

if get_option('gtk')
  benchmark(
    'GTK tile planning and progressive rendering',
    python,
    suite: 'performance',
    timeout: 900,
    args: isolated + [tile_test, '--benchmark', large_tiff_fixture],
    depends: [worker, fixtures],
    env: worker_env,
  )
  if xvfb.found()
    image_view_benchmark = executable(
      'majoris-image-view-benchmark',
      'benchmark-image-view.vala',
      dependencies: gtk_api,
    )
    view_benchmark_env = {
      'MAJORIS_IMAGE_WORKER': worker.full_path(),
      'G_DEBUG': 'fatal-criticals',
      'GDK_BACKEND': 'x11',
      'GDK_SCALE': '1',
      'GSK_RENDERER': 'cairo',
    }
    benchmark(
      'GTK ImageView snapshots and progressive presentation',
      python,
      suite: 'performance',
      timeout: 300,
      args: isolated + [
        xvfb.full_path(),
        '-a',
        '-s',
        '-screen 0 1920x1200x24',
        image_view_benchmark,
        large_tiff_fixture,
      ],
      depends: [worker, fixtures],
      env: view_benchmark_env,
    )
    lifecycle_benchmark = executable(
      'benchmark-viewer-lifecycle',
      ['benchmark-viewer-lifecycle.vala', 'viewer-memory.c'],
      include_directories: include_directories('.'),
      dependencies: [gtk_api, gee],
    )
    benchmark(
      'GTK ImageView repeated disposal and RSS',
      python,
      suite: 'performance',
      timeout: 600,
      args: isolated + [
        xvfb.full_path(), '-a', '-s', '-screen 0 1600x900x24',
        lifecycle_benchmark, fixture_dir / 'rgb16.png', '6', '8', 'preview',
      ],
      depends: [worker, fixtures],
      env: view_benchmark_env,
    )
    benchmark(
      'GTK ImageView eight large tiled images and RSS',
      python,
      suite: 'performance',
      timeout: 900,
      args: isolated + [
        xvfb.full_path(), '-a', '-s', '-screen 0 1600x900x24',
        lifecycle_benchmark, large_tiff_fixture, '6', '8', 'tiled',
      ],
      depends: [worker, fixtures],
      env: view_benchmark_env,
    )
    if get_option('raw_fixtures') != ''
      benchmark(
        'GTK RAW full development latency',
        python,
        suite: 'performance',
        timeout: 300,
        args: isolated + [
          xvfb.full_path(),
          '-a',
          python.full_path(),
          files('run_benchmarks.py'),
          '--build',
          meson.project_build_root(),
          '--worker',
          worker,
          '--executable',
          image_view_benchmark,
          'raw-develop=' + (get_option('raw_fixtures') / '350D.CR2'),
        ],
        depends: [worker],
        env: view_benchmark_env,
      )
    endif
  endif
endif

if glycin.found()
  foreach workload : [
    'large-rgb8',
    'rgba16',
    'linear-rgb16',
    'large-downscale',
  ]
    benchmark(
      'Glycin pixel conversion (' + workload + ')',
      glycin_pixels_test,
      args: ['--benchmark', workload],
      suite: 'performance',
      timeout: 60,
    )
  endforeach
  foreach fixture : [
    ['RGB16 PNG', extra_formats[27], 'srgb'],
    ['Profiled TIFF', fixtures[5], 'srgb'],
  ]
    benchmark(
      'Sandboxed Glycin loading and conversion (' + fixture[0] + ')',
      glycin_pixels_test,
      args: ['--real-frame', fixture[1], fixture[2]],
      suite: 'performance',
      timeout: 60,
    )
  endforeach
endif
