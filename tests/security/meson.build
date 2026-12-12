fuzz_native = executable(
  'fuzz-native-smoke',
  'fuzz-native.c',
  c_args: native_c_args,
  dependencies: [native_api, core_api, test_zlib],
)
test(
  'Native parser fuzz smoke',
  python,
  suite: 'security',
  args: isolated + [
    fuzz_native,
    fixture_dir / 'rgb16.png',
    fixture_dir / 'heic-sequence.heic',
    fixture_dir / 'avif-sequence.avif',
  ],
  timeout: 40,
)
protocol_catalog_source = configure_file(
  input: '../../src/core/export/encoder-catalog.vala',
  output: 'encoder-catalog.vala',
  copy: true,
)
protocol_options_source = configure_file(
  input: '../private-core/export-options.vala',
  output: 'protocol-export-options.vala',
  copy: true,
)
protocol_smoke = executable(
  'test-protocol-smoke',
  ['test-worker-protocol.vala', protocol_catalog_source, protocol_options_source] + worker_contract,
  dependencies: [gio, json, math],
)
test(
  'Worker protocol round trips and validation',
  protocol_smoke,
  suite: 'security',
  env: {'G_DEBUG': 'fatal-criticals'},
  timeout: 15,
)
if get_option('libfuzzer')
  executable(
    'fuzz-imagekit',
    'fuzz-native.c',
    dependencies: [native_api, core_api, test_zlib],
    c_args: native_c_args + ['-DIMAGEKIT_LIBFUZZER', '-fsanitize=fuzzer'],
    link_args: ['-fsanitize=fuzzer'],
  )
endif
worker_fault = executable('worker-fault', 'worker-fault.c')

worker_security = executable(
  'test-worker-security',
  ['test-worker-security.vala', 'worker-output-fault.c'],
  dependencies: [core_api, c_compiler.find_library('dl')],
)
test(
  'Worker timeout, cancellation, crash and response validation',
  python,
  suite: 'security',
  args: isolated + [worker_security, worker_fault.full_path()],
  depends: worker_fault,
  env: worker_env,
  timeout: 15,
)

publish_gate = shared_module(
  'cache-publish-gate',
  'cache-publish-gate.c',
  dependencies: meson.get_compiler('c').find_library('dl'),
)
cache_client = executable(
  'test-thumbnail-cache-client',
  'test-thumbnail-cache-client.vala',
  dependencies: core_api,
  vala_args: ['--pkg=posix'],
)
test(
  'Cross-process thumbnail publication',
  python,
  suite: 'security',
  args: isolated + [
    python.full_path(),
    files('cache_processes.py'),
    cache_client,
    fixture_dir / 'rgb16.png',
    publish_gate,
  ],
  depends: [worker, cache_client, publish_gate],
  env: worker_env,
  timeout: 40,
)

desktop_cache_client = executable(
  'test-desktop-thumbnail-client',
  'test-desktop-thumbnail-client.vala',
  dependencies: core_api,
  vala_args: ['--pkg=posix'],
)
test(
  'Shared desktop thumbnail cache integration',
  python,
  suite: 'security',
  args: isolated + [
    python.full_path(),
    files('desktop_cache.py'),
    desktop_cache_client,
    fixture_dir / 'rgb16.png',
  ],
  depends: [worker, desktop_cache_client],
  env: worker_env,
  timeout: 90,
)

benchmark(
  'Shared desktop thumbnail cache performance',
  python,
  suite: 'performance',
  args: isolated + [
    '--repeat', '3',
    python.full_path(),
    files('desktop_cache.py'),
    desktop_cache_client,
    fixture_build_dir / 'photo-workload.jpg',
    '--benchmark',
  ],
  depends: [worker, desktop_cache_client, fixtures],
  env: worker_env,
  timeout: 600,
)
