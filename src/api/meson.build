public_header_python = import('python').find_installation()
public_headers = [['core', 'majoris-image', core_library]]
if get_option('gtk')
  public_headers += [['gtk', 'majoris-image-gtk4', gtk_library]]
endif
foreach item : public_headers
  header = item[1] + '.h'
  custom_target(
    item[1] + ' public header',
    output: header,
    command: [
      public_header_python,
      files('public_header.py'),
      meson.project_build_root() / 'src' / item[0] / header,
      '@OUTPUT@',
    ],
    depends: item[2],
    build_by_default: true,
    install: true,
    install_dir: get_option('includedir') / (item[1] + '-1'),
  )
endforeach
