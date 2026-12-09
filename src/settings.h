/* settings.h - the PIN lock and package settings (the settings app is a package). */
#ifndef SETTINGS_H
#define SETTINGS_H

int c_lock(int argc, char **argv);
int c_setting(int argc, char **argv);   /* setting PKG KEY [VALUE] */
void lock_screen(void);         /* asks for the lock PIN, if one is set */
int pkgcfg_get(const char *file, const char *key, char *out, int cap);
int pkgcfg_set(const char *file, const char *key, const char *val);

#endif
