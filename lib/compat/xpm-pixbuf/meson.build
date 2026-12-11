# Minimal in-tree replacement for xpm-pixbuf, used when the real library is
# unavailable (see xpm-pixbuf.h)
xpm_compat_lib = static_library(
    'xpm-pixbuf-compat',
    'xpm-pixbuf.c',
    dependencies: [dependency('gdk-pixbuf-2.0'), config_dep],
    pic: true,
)

xpm_dep = declare_dependency(
    link_with: xpm_compat_lib,
    include_directories: include_directories('.'),
    dependencies: [dependency('gdk-pixbuf-2.0')],
)
