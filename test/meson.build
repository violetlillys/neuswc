math = cc.find_library('m')
test_c_args = cc.get_supported_arguments(['-ffunction-sections', '-fdata-sections'])
has_gc_sections = cc.has_link_argument('-Wl,--gc-sections')
test_link_args = has_gc_sections ? ['-Wl,--gc-sections'] : []

util_test = executable('util_test', 'util_test.c',
  dependencies: requires + requires_private + [math],
  include_directories: include_directories('..', '../libswc', '../protocol'),
  override_options: ['b_ndebug=false'],
)
test('util', util_test, timeout: 10)

if not has_gc_sections
  warning('Linker does not support -Wl,--gc-sections; skipping stubbed compositor unit tests')
else
  test_names = [
    'overview_render',
    'input_mode',
    'repaint',
    'selection',
    'keyboard_focus',
    'surface',
    'window_init',
  ]
  if video_backend == 'drm'
    test_names += 'output'
  endif

  foreach name : test_names
    sources = [name + '_test.c']
    if name == 'selection'
      sources += protos['primary-selection-unstable-v1']
    elif name == 'input_mode'
      sources += cursor
    endif
    program = executable(name + '_test', sources,
      dependencies: requires + requires_private + [math],
      include_directories: include_directories('..', '../libswc', '../protocol'),
      c_args: test_c_args,
      link_args: test_link_args,
      override_options: ['b_ndebug=false'],
    )
    test(name, program, timeout: 10)
    if name == 'overview_render' and video_backend == 'drm'
      test('overview_render_gpu', program,
        args: ['--gpu'],
        suite: 'gpu',
        timeout: 60,
      )
    endif
  endforeach
endif
