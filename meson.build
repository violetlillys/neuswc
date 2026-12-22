project('swc', 'c',
  version: '0.0',
  meson_version: '>=1.8.0',
  license: 'MIT',
  default_options: [
    'c_std=c11',
    'warning_level=1',
    'default_library=both',
  ],
)

cc = meson.get_compiler('c')
os = host_machine.system()
pkg = import('pkgconfig')
wl = import('wayland')

add_project_arguments(cc.get_supported_arguments([
  '-fvisibility=hidden',

  '-Werror=implicit-function-declaration',
  '-Werror=implicit-int',
  '-Werror=pointer-sign',
  '-Werror=pointer-arith',
  '-Wno-missing-braces',
  '-fstack-protector-strong',
]) + [
  os == 'linux' ? '-D_GNU_SOURCE' : [], # Required for mkostemp
  os in ['freebsd', 'netbsd', 'openbsd'] ? '-D_DEFAULT_SOURCE' : [],
  get_option('buildtype').startswith('debug') ? '-DENABLE_DEBUG=1' : [],
], language: 'c')

if get_option('optimization') not in ['0', 'plain', 'g'] and cc.get_define('_FORTIFY_SOURCE') == ''
  add_project_arguments(cc.get_supported_arguments(['-D_FORTIFY_SOURCE=2']), language: 'c')
endif

wld = dependency('wld')
if not cc.has_header('wld/pixman.h', dependencies: wld) or \
   not cc.has_header_symbol('wld/wld.h', 'wld_read_pixels', dependencies: wld) or \
   not cc.has_header_symbol('wld/wld.h', 'wld_blend_scaled', dependencies: wld)
  error('neuswc requires the neuwld fork of wld (with wld/pixman.h, wld_read_pixels, and wld_blend_scaled)')
endif

requires = [
  # wl_global_remove and wl_global_set_user_data, for unplugged outputs.
  dependency('wayland-server', version: '>=1.18.0'),
]
requires_private = [
  dependency('pixman-1'),
  # Stable tablet v2 requires >=1.47 (CI uses 1.49; nix-shell uses 1.50).
  dependency('wayland-protocols', version: '>=1.47'),
  wld,
  dependency('xkbcommon'),
]

video_backend = get_option('video')
framebuffer_backend = get_option('fb')
drm = disabler()
if video_backend == 'drm'
  if framebuffer_backend != 'auto'
    error('-Dfb applies only when -Dvideo=fb')
  endif
  drm = dependency('libdrm')
  requires_private += drm
  add_project_arguments('-DENABLE_DRM=1', language: 'c')
elif video_backend == 'fb'
  if framebuffer_backend == 'auto'
    if os == 'linux'
      framebuffer_backend = 'fbdev'
    elif os == 'netbsd' or os == 'openbsd'
      framebuffer_backend = 'wsdisplay'
    else
      error('Failed to determine framebuffer interface for ' + os)
    endif
  endif

  if framebuffer_backend == 'fbdev'
    if os != 'linux'
      error('The fbdev framebuffer interface is supported only on Linux')
    endif
    add_project_arguments([
      '-DENABLE_FBDEV=1',
      '-DFBDEV_DEVICE="@0@"'.format(get_option('fbdev-device')),
    ], language: 'c')
  elif framebuffer_backend == 'wsdisplay'
    if os != 'netbsd' and os != 'openbsd'
      error('The wsdisplay framebuffer interface is supported only on NetBSD and OpenBSD')
    endif
    add_project_arguments([
      '-DENABLE_WSDISPLAY=1',
      '-DWSDISPLAY_DEVICE="@0@"'.format(get_option('wsdisplay-device')),
    ], language: 'c')
  endif
endif

if video_backend != 'drm' and get_option('xwayland').enabled()
  error('Xwayland requires the DRM video backend')
endif
xwayland = video_backend == 'drm' \
  ? dependency('xwayland', required: get_option('xwayland')) \
  : disabler()
xwayland_deps = [
  'xcb',
  'xcb-composite',
  'xcb-xfixes',
  'xcb-ewmh',
  'xcb-icccm',
]
xcb_cursor = disabler()
if xwayland.found()
  add_project_arguments('-DENABLE_XWAYLAND=1', language: 'c')
  requires_private += xwayland
  foreach dep : xwayland_deps
    requires_private += dependency(dep, required: xwayland.found())
  endforeach
  # Only used to give the X root window a cursor from the configured theme,
  # so that X clients which set none of their own do not fall back to the
  # core X shape. Optional: without it they keep that shape.
  xcb_cursor = dependency('xcb-cursor', required: false)
  if xcb_cursor.found()
    add_project_arguments('-DENABLE_XCB_CURSOR=1', language: 'c')
    requires_private += xcb_cursor
  endif
endif

input_backend = get_option('input')
# libinput_event_pointer_get_scroll_value_v120() requires libinput >= 1.19.
libinput = dependency('libinput', version: '>=1.19', required: input_backend == 'libinput')

if input_backend == 'auto'
  if os == 'linux' or os == 'freebsd'
    if not libinput.found()
      error('libinput is required for the @0@ input backend'.format(os))
    endif
    input_backend = 'libinput'
  elif os == 'netbsd' or os == 'openbsd'
    input_backend = 'wscons'
  else
    error('Failed to determine input backend for ' + os)
  endif
endif

if input_backend == 'wscons' and os not in ['netbsd', 'openbsd']
  error('-Dinput=wscons is only supported on NetBSD and OpenBSD')
endif

udev = disabler()
if input_backend == 'libinput'
  udev = dependency('libudev', required: get_option('udev'))
  if udev.found()
    add_project_arguments('-DENABLE_LIBUDEV=1', language: 'c')
    requires_private += [libinput, udev]
  else
    if not cc.has_function('libinput_netlink_create_context', dependencies: libinput)
      error('libinput without libudev requires the oasislinux/libinput fork providing libinput_netlink_create_context(); enable -Dudev=enabled or install the fork')
    endif
    add_project_arguments('-DHAVE_LIBINPUT_NETLINK=1', language: 'c')
    requires_private += libinput
  endif
endif

subdir('protocol')
subdir('cursor')
subdir('launch')
subdir('libswc')
# The regression fixtures currently use Linux input keycodes.
if os == 'linux'
  subdir('test')
endif

if get_option('extra')
  subdir('extra')
endif

if get_option('example')
  subdir('example')
endif

summary({
  'Xwayland support': xwayland.found(),
  'xcb-cursor support': xwayland.found() ? xcb_cursor.found() : false,
  'Input backend': input_backend,
  'udev support': input_backend == 'libinput' ? udev.found() : false,
  'Video backend': video_backend,
  'Framebuffer interface': video_backend == 'fb' ? framebuffer_backend : 'n/a',
}, bool_yn: true)
