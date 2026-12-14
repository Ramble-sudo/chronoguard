plugin_sources = [
  'chronoguard-countdown.c',
  'chronoguard-countdown.h',
  'chronoguard-fadeout.c',
  'chronoguard-fadeout.h',
  'chronoguard-lock-screen.c',
  'chronoguard-lock-screen.h',
  'chronoguard-idle.c',
  'chronoguard-idle.h',
  'chronoguard-focus.c',
  'chronoguard-focus.h',
  'chronoguard-audio.c',
  'chronoguard-audio.h',
  'chronoguard-images.c',
  'chronoguard-images.h',
  'chronoguard-messages.c',
  'chronoguard-messages.h',
  'chronoguard-alarm.c',
  'chronoguard-alarm.h',
  'chronoguard-alarm-ui.c',
  'chronoguard-alarm-ui.h',
  'chronoguard.c',
  'chronoguard.h',
  xfce_revision_h,
]

plugin_install_subdir = 'xfce4' / 'panel' / 'plugins'

plugin_lib = shared_module(
  'chronoguard',
  plugin_sources,
  gnu_symbol_visibility: 'hidden',
  c_args: [
    '-DG_LOG_DOMAIN="@0@"'.format('chronoguard'),
  ],
  include_directories: [
    include_directories('..'),
  ],
  dependencies: [
    glib,
    gtk,
    libxfce4panel,
    libxfce4ui,
    libxfce4util,
    x11,
    xscrnsaver,
    libnotify,
    libpulse,
  ],
  install: true,
  install_dir: get_option('prefix') / get_option('libdir') / plugin_install_subdir,
)

i18n.merge_file(
  input: 'chronoguard.desktop.in',
  output: 'chronoguard.desktop',
  po_dir: '..' / 'po',
  type: 'desktop',
  install: true,
  install_dir: get_option('prefix') / get_option('datadir') / plugin_install_subdir,
)
