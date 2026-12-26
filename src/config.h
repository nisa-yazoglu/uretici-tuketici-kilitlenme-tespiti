#ifndef CONFIG_H
#define CONFIG_H

#include "system.h"

int  config_load(const char *path, System *sys);

void config_print(const System *sys);

#endif
