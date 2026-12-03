/* settings.h - the settings app. */
#ifndef SETTINGS_H
#define SETTINGS_H

int c_settings(int argc, char **argv);
int c_lock(int argc, char **argv);
int c_setting(int argc, char **argv);   /* setting PKG KEY [VALUE] */
void lock_screen(void);         /* asks for the lock PIN, if one is set */

#endif
