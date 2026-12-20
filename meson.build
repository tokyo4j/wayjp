project('wayjp', 'c',
  version : '0.1',
  license : ['MIT'],
  default_options : ['c_std=c11', 'warning_level=2', 'buildtype=debugoptimized'])

cc = meson.get_compiler('c')

add_project_arguments('-D_DEFAULT_SOURCE', language : 'c')
add_project_arguments(cc.get_supported_arguments([
  '-Wundef',
  '-Wlogical-op',
  '-Wmissing-include-dirs',
  '-Wold-style-definition',
  '-Wpointer-arith',
  '-Winit-self',
  '-Wstrict-prototypes',
  '-Wimplicit-fallthrough=2',
  '-Wendif-labels',
  '-Wstrict-aliasing=2',
  # Makes -Wstrict-aliasing take effect at -O0 too.
  '-fstrict-aliasing',
  '-Woverflow',
  '-Wmissing-prototypes',
  '-Walloca',
  '-Wunused-macros',
  '-Wshadow',

  '-Wno-unused-parameter',
  '-Wno-expansion-to-defined',
]), language : 'c')

wayland_client = dependency('wayland-client')
wayland_protocols = dependency('wayland-protocols')
wayland_scanner = dependency('wayland-scanner', native : true)
xkbcommon = dependency('xkbcommon')
cairo = dependency('cairo')
pangocairo = dependency('pangocairo')

# Wayland protocols
scanner = find_program(wayland_scanner.get_variable('wayland_scanner'), native : true)
protocol_dir = wayland_protocols.get_variable('pkgdatadir')
protocol_src = []
foreach xml : [
  'unstable/input-method/input-method-unstable-v1.xml',
  'unstable/text-input/text-input-unstable-v1.xml',
]
  name = xml.split('/')[-1].replace('.xml', '')
  protocol_src += custom_target(name + '-client-header',
    input : protocol_dir / xml,
    output : name + '-client-protocol.h',
    command : [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  protocol_src += custom_target(name + '-protocol-code',
    input : protocol_dir / xml,
    output : name + '-protocol.c',
    command : [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach

# Dictionary compiled from mozc's data
mozc_data_dir = meson.project_source_root() / get_option('mozc_data_dir')
mkdict = executable('mkdict', 'tools/mkdict.c',
  include_directories : include_directories('src'))
dict_dir = get_option('datadir') / 'wayjp'
dict_inputs = [
  mozc_data_dir / 'dictionary_oss/id.def',
  mozc_data_dir / 'rules/segmenter.def',
  mozc_data_dir / 'dictionary_oss/connection_single_column.txt',
]
foreach i : range(10)
  dict_inputs += mozc_data_dir / 'dictionary_oss/dictionary0@0@.txt'.format(i)
endforeach
dict = custom_target('dict',
  input : dict_inputs,
  output : 'dict.bin',
  command : [mkdict, '@OUTPUT@', '@INPUT@'],
  build_by_default : true,
  install : true,
  install_dir : dict_dir)

engine_src = files(
  'src/composer.c',
  'src/converter.c',
  'src/dict.c',
  'src/engine.c',
  'src/kana.c',
  'src/romaji_table.c',
)

executable('wayjp',
  'src/main.c',
  'src/popup.c',
  engine_src,
  protocol_src,
  c_args : '-DWAYJP_DICT_PATH="@0@"'.format(get_option('prefix') / dict_dir / 'dict.bin'),
  dependencies : [wayland_client, xkbcommon, cairo, pangocairo],
  install : true)

# Lets KWin offer wayjp as a virtual keyboard (input method)
install_data('data/wayjp.desktop', install_dir : get_option('datadir') / 'applications')

executable('convert',
  'tools/convert.c',
  engine_src,
  include_directories : include_directories('src'),
  dependencies : [xkbcommon])
