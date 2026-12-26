/* deadlock.h - Kilitlenme tespit ve izleme modülü. */
#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "system.h"

/* İzleyici iş parçacığı; arg: System*. monitor_stop kurulana kadar tarar. */
void *deadlock_monitor_main(void *arg);

#endif
