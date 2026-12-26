#ifndef METRICS_H
#define METRICS_H

#include "system.h"

int metrics_report(const System *sys, const char *label, const char *csv_path, double cpu_s);

#endif
