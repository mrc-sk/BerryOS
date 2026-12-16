/* #1.0: build-time flag.  Normal kernel = 0 (full desktop), installer kernel
 * (ISO) = 1 (pure full-screen setup, no desktop icons/taskbar/terminal). */
#ifdef BERRY_INSTALLER
int g_installer_build = 1;
#else
int g_installer_build = 0;
#endif
