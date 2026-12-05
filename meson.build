project('universal-installer', 'c',
  version: '1.0.0',
  license: 'GPL-3.0-or-later',
  meson_version: '>= 0.60.0',
  default_options: [
    'c_std=c11',
    'warning_level=2',
    'buildtype=debugoptimized',
  ])

cc = meson.get_compiler('c')

glib_dep    = dependency('glib-2.0', version: '>= 2.66')
gio_dep     = dependency('gio-2.0')
gthread_dep = dependency('gthread-2.0')

# GUI needs GTK4 with X11 + GL support; fall back to CLI-only build when absent.
gtk_dep = dependency('gtk4', version: '>= 4.10', required: false)
build_gui = gtk_dep.found()

add_project_arguments('-D_GNU_SOURCE', language: 'c')

core_sources = files(
  'src/core/uni-log.c',
  'src/core/uni-utils.c',
  'src/core/distro.c',
  'src/core/packages.c',
  'src/core/network.c',
  'src/core/disks.c',
  'src/core/kernel.c',
  'src/core/installer.c',
)

core_deps = [glib_dep, gio_dep, gthread_dep]

uni_core = static_library('uni-core', core_sources,
  dependencies: core_deps,
  include_directories: include_directories('src'),
)

if build_gui
  gnome = import('gnome')

  gui_sources = files(
    'src/gui/main.c',
    'src/gui/app.c',
    'src/gui/ui-welcome.c',
    'src/gui/ui-account.c',
    'src/gui/ui-wifi.c',
    'src/gui/ui-disk.c',
    'src/gui/ui-drivers.c',
    'src/gui/ui-progress.c',
  )

  resource_files = files(
    'data/logos/fedora.png',
    'data/logos/debian.png',
    'data/logos/arch.png',
    'data/logos/generic.png',
    'data/css/style.css',
  )

  resources = gnome.compile_resources('uni-resources',
    'data/uni-installer.gresource.xml',
    dependencies: resource_files,
  )

  executable('universal-installer', gui_sources, resources,
    include_directories: include_directories('src'),
    dependencies: [core_deps, gtk_dep],
    link_with: uni_core,
    install: true,
  )
  install_data('data/css/style.css', install_dir: get_option('datadir') / 'universal-installer/css')
else
  message('GTK4 not found: building CLI-only. Install libgtk-4-dev for the GUI.')
endif

executable('uni-install', 'src/cli/main.c',
  include_directories: include_directories('src'),
  dependencies: core_deps,
  link_with: uni_core,
  install: true,
)

install_data('scripts/chroot-post.sh', install_dir: get_option('datadir') / 'universal-installer/scripts')
install_data('scripts/uni-iso-common.sh', install_dir: get_option('datadir') / 'universal-installer/scripts')

if get_option('tests')
  test('core-tests', executable('core-tests', 'tests/test-core.c',
    include_directories: include_directories('src'),
    dependencies: core_deps,
    link_with: uni_core,
  ))
endif

summary({
  'GTK4 GUI': build_gui,
  'Version': meson.project_version(),
}, section: 'Universal Linux Installer')
