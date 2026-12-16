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
  'chronoguard-host.h',
  xfce_revision_h,
]

plugin_install_subdir = 'xfce4' / 'panel' / 'plugins'

# Common dependencies for both builds. libxfce4ui supplies widgets such as
# xfce_titled_dialog and xfce_gtk_frame_box_new that are not panel-specific;
# libxfce4util supplies XfceRc, the plain INI-style config reader. Neither
# pulls in a running Xfce session, so the standalone build can use them too.
common_deps = [
  glib,
  gtk,
  libxfce4ui,
  libxfce4util,
  x11,
  xscrnsaver,
  libnotify,
  libpulse,
]

common_include_dirs = [
  include_directories('..'),
]

# ---------------------------------------------------------------------------
# 1) The Xfce panel plugin (.so) - unchanged behaviour, now via the host layer
# ---------------------------------------------------------------------------
plugin_lib = shared_module(
  'chronoguard',
  plugin_sources + ['chronoguard-host-xfce.c'],
  gnu_symbol_visibility: 'hidden',
  c_args: ['-DG_LOG_DOMAIN="@0@"'.format('chronoguard')],
  include_directories: common_include_dirs,
  dependencies: common_deps + [libxfce4panel],
  install: true,
  install_dir: get_option('prefix') / get_option('libdir') / plugin_install_subdir,
)

# ---------------------------------------------------------------------------
# 2) The standalone executable - same core, an AppIndicator host instead
# ---------------------------------------------------------------------------
appindicator = dependency('ayatana-appindicator3-0.1', required: false)
appindicator_cargs = []
if appindicator.found()
  # Ayatana's header lives in libayatana-appindicator/, the original in
  # libappindicator/, so the include name differs.
  appindicator_cargs += ['-DHAVE_AYATANA_APPINDICATOR=1']
else
  appindicator = dependency('appindicator3-0.1', required: false)
endif

if appindicator.found()
  standalone_exe = executable(
    'chronoguard',
    plugin_sources + [
      'chronoguard-host-tray.c',
      'chronoguard-main.c',
    ],
    c_args: [
      '-DG_LOG_DOMAIN="@0@"'.format('chronoguard'),
      '-DCHRONOGUARD_STANDALONE=1',
    ] + appindicator_cargs,
    include_directories: common_include_dirs,
    dependencies: common_deps + [appindicator],
    install: true,
  )
endif

i18n.merge_file(
  input: 'chronoguard.desktop.in',
  output: 'chronoguard.desktop',
  po_dir: '..' / 'po',
  type: 'desktop',
  install: true,
  install_dir: get_option('prefix') / get_option('datadir') / plugin_install_subdir,
)
