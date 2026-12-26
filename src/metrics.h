/* metrics.h - Performans raporu ve doğruluk denetimi. */
#ifndef METRICS_H
#define METRICS_H

#include "system.h"

/* Özet raporu yazar; csv_path verilirse bir satır ekler.
 * Doğruluk denetimi başarısızsa -1 döner. */
int metrics_report(const System *sys, const char *label, const char *csv_path, double cpu_s);

#endif
