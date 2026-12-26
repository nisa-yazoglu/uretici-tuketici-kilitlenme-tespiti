/*
 * config.h - Yapılandırma dosyası ayrıştırıcısı.
 */
#ifndef CONFIG_H
#define CONFIG_H

#include "system.h"

/* Dosyayı okuyup sys içindeki tampon ve iş parçacığı tanımlarını doldurur.
 * Hata olursa satır numarasıyla stderr'e yazar ve -1 döner. */
int  config_load(const char *path, System *sys);

/* Okunan yapılandırmayı loga yazar. */
void config_print(const System *sys);

#endif
