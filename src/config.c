/*
 * config.c - Yapılandırma dosyası ayrıştırıcısı.
 *
 * Desteklenen satırlar (// sonrası yorumdur, boşluklar önemsizdir):
 *   A[22]        A tamponunun boyutu
 *   t:20         çalışma süresi (sn)
 *   P1>A         P1 üreticisi A tamponuna yazar
 *   A>C1         C1 tüketicisi A tamponundan okur
 *   B>C3>A       C3, B'den okuyup A'ya yazar (aktarıcı)
 *   P1:2         P1'in aralığı / C1'in işlem süresi (ms)
 * İsteğe bağlı ek ayarlar:
 *   kilit:zit    aktarıcılar iki kilidi iç içe alır (kilitlenme deneyi)
 *   kilit:guvenli  (varsayılan) aynı anda en fazla bir kilit tutulur
 *   tut:1        iç içe kipte ilk kilit elde iken geçen süre (ms)
 *   kurtarma:1   kilitlenme tespit edilince bir kurban seçilir
 *   izleme:100   kilitlenme tarama aralığı (ms)
 *
 * Dosya üç geçişte işlenir (tamponlar ve ayarlar, bağlantılar, süreler);
 * böylece satırların dosyadaki sırası önemli olmaz.
 */
#include "config.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/utils.h"

#define MAX_LINE            256
#define MAX_LINES           1024
#define DEFAULT_INTERVAL_MS 10
#define MAX_CAPACITY        1000000

typedef struct { int no; char text[MAX_LINE]; } Line;

static int fail(int line_no, const char *msg, const char *detail)
{
    fprintf(stderr, "Yapılandırma hatası (satır %d): %s: '%s'\n", line_no, msg, detail);
    return -1;
}

/* Yorumu ve tüm boşluk karakterlerini siler. */
static void normalize(char *s)
{
    char *comment = strstr(s, "//");
    if (comment)
        *comment = '\0';
    char *w = s;
    for (char *r = s; *r; r++)
        if (!isspace((unsigned char)*r))
            *w++ = *r;
    *w = '\0';
}

/* Tüm metnin [min,max] aralığında bir tamsayı olmasını şart koşar. */
static int parse_long(const char *s, long min, long max, long *out)
{
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE || v < min || v > max)
        return -1;
    *out = v;
    return 0;
}

static int valid_name(const char *s)
{
    size_t n = strlen(s);
    if (n == 0 || n >= NAME_LEN || !isalpha((unsigned char)s[0]))
        return 0;
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && *s != '_')
            return 0;
    return 1;
}

static int find_buffer(const System *sys, const char *name)
{
    for (int i = 0; i < sys->buffer_count; i++)
        if (strcmp(sys->buffers[i].name, name) == 0)
            return i;
    return NO_ONE;
}

static int find_worker(const System *sys, const char *name)
{
    for (int i = 0; i < sys->worker_count; i++)
        if (strcmp(sys->workers[i].name, name) == 0)
            return i;
    return NO_ONE;
}

/* "A[22]" satırını işler. */
static int parse_buffer(System *sys, const Line *ln)
{
    char name[MAX_LINE];
    strcpy(name, ln->text);
    char *size = strchr(name, '[');
    *size++ = '\0';
    char *close = strchr(size, ']');
    long cap;
    if (close == NULL || close[1] != '\0')
        return fail(ln->no, "tampon tanımı AD[boyut] biçiminde olmalı", ln->text);
    *close = '\0';
    if (!valid_name(name))
        return fail(ln->no, "geçersiz tampon adı", ln->text);
    if (parse_long(size, 1, MAX_CAPACITY, &cap) != 0)
        return fail(ln->no, "tampon boyutu pozitif tamsayı olmalı", ln->text);
    if (find_buffer(sys, name) != NO_ONE)
        return fail(ln->no, "tampon iki kez tanımlandı", ln->text);
    if (sys->buffer_count == MAX_BUFFERS)
        return fail(ln->no, "en fazla tampon sayısı aşıldı", ln->text);

    Buffer *b = &sys->buffers[sys->buffer_count];
    strcpy(b->name, name);
    b->id = sys->buffer_count++;
    b->capacity = (int)cap;
    return 0;
}

/* "anahtar:değer" bir genel ayarsa işler (1), değilse 0, hatada -1 döner. */
static int parse_setting(System *sys, const Line *ln)
{
    char key[MAX_LINE];
    strcpy(key, ln->text);
    char *value = strchr(key, ':');
    *value++ = '\0';
    long v = 0;

    if (strcmp(key, "kilit") == 0) {
        if (strcmp(value, "zit") == 0)
            sys->opposite_locks = true;
        else if (strcmp(value, "guvenli") == 0)
            sys->opposite_locks = false;
        else
            return fail(ln->no, "kilit değeri 'guvenli' ya da 'zit' olmalı", ln->text);
        return 1;
    }
    if (strcmp(key, "t") == 0) {
        if (parse_long(value, 1, 86400, &sys->duration_s) != 0)
            return fail(ln->no, "t pozitif tamsayı (sn) olmalı", ln->text);
        return 1;
    }
    if (strcmp(key, "tut") == 0) {
        if (parse_long(value, 0, 10000, &sys->hold_ms) != 0)
            return fail(ln->no, "tut 0-10000 ms olmalı", ln->text);
        return 1;
    }
    if (strcmp(key, "izleme") == 0) {
        if (parse_long(value, 1, 60000, &sys->monitor_ms) != 0)
            return fail(ln->no, "izleme 1-60000 ms olmalı", ln->text);
        return 1;
    }
    if (strcmp(key, "kurtarma") == 0) {
        if (parse_long(value, 0, 1, &v) != 0)
            return fail(ln->no, "kurtarma 0 ya da 1 olmalı", ln->text);
        sys->recovery = (v == 1);
        return 1;
    }
    return 0;
}

/* "P1>A", "A>C1" ve "B>C3>A" satırlarını işler. */
static int parse_link(System *sys, const Line *ln)
{
    char text[MAX_LINE];
    char *part[3] = { NULL, NULL, NULL };
    int n = 0;
    strcpy(text, ln->text);
    for (char *p = text; p; n++) {
        if (n == 3)
            return fail(ln->no, "bağlantı en fazla iki '>' içerebilir", ln->text);
        part[n] = p;
        p = strchr(p, '>');
        if (p)
            *p++ = '\0';
    }

    int first = find_buffer(sys, part[0]);
    int last = find_buffer(sys, part[n - 1]);
    const char *name;
    Role role;
    int in = NO_ONE, out = NO_ONE;

    if (n == 3) {
        if (first == NO_ONE || last == NO_ONE)
            return fail(ln->no, "tanımsız tampon", ln->text);
        if (first == last)
            return fail(ln->no, "aktarıcının giriş ve çıkış tamponu farklı olmalı", ln->text);
        name = part[1]; role = ROLE_TRANSFER; in = first; out = last;
    } else if (first != NO_ONE && last == NO_ONE) {
        name = part[1]; role = ROLE_CONSUMER; in = first;
    } else if (first == NO_ONE && last != NO_ONE) {
        name = part[0]; role = ROLE_PRODUCER; out = last;
    } else {
        return fail(ln->no, "bağlantının tam olarak bir ucu tanımlı bir tampon olmalı", ln->text);
    }

    if (!valid_name(name) || find_buffer(sys, name) != NO_ONE)
        return fail(ln->no, "geçersiz iş parçacığı adı", ln->text);
    if (find_worker(sys, name) != NO_ONE)
        return fail(ln->no, "iş parçacığı iki kez bağlandı", ln->text);
    if (sys->worker_count == MAX_WORKERS)
        return fail(ln->no, "en fazla iş parçacığı sayısı aşıldı", ln->text);

    Worker *w = &sys->workers[sys->worker_count];
    strcpy(w->name, name);
    w->id = sys->worker_count++;
    w->role = role;
    w->in = in;
    w->out = out;
    w->interval_ms = -1;
    w->wait_buffer = NO_ONE;
    w->sys = sys;
    return 0;
}

/* "P1:2" satırını işler. */
static int parse_interval(System *sys, const Line *ln)
{
    char name[MAX_LINE];
    strcpy(name, ln->text);
    char *value = strchr(name, ':');
    *value++ = '\0';
    int i = find_worker(sys, name);
    if (i == NO_ONE)
        return fail(ln->no, "bilinmeyen iş parçacığı ya da ayar", ln->text);
    if (parse_long(value, 0, 3600000, &sys->workers[i].interval_ms) != 0)
        return fail(ln->no, "süre 0 ya da pozitif tamsayı (ms) olmalı", ln->text);
    return 0;
}

/* Yapılandırmanın bir bütün olarak anlamlı olup olmadığını denetler. */
static int validate(System *sys)
{
    if (sys->buffer_count == 0 || sys->duration_s == 0) {
        fprintf(stderr, "Yapılandırma hatası: en az bir tampon ve t:<sn> gerekli\n");
        return -1;
    }
    if (sys->worker_count < 3) {
        fprintf(stderr, "Yapılandırma hatası: en az 3 iş parçacığı gerekli (bulunan: %d)\n",
                sys->worker_count);
        return -1;
    }
    for (int i = 0; i < sys->worker_count; i++) {
        Worker *w = &sys->workers[i];
        if (w->interval_ms < 0) {
            fprintf(stderr, "Uyarı: %s için süre verilmemiş, %d ms kullanılacak\n",
                    w->name, DEFAULT_INTERVAL_MS);
            w->interval_ms = DEFAULT_INTERVAL_MS;
        }
    }
    for (int b = 0; b < sys->buffer_count; b++) {
        int writers = 0, readers = 0;
        for (int i = 0; i < sys->worker_count; i++) {
            writers += sys->workers[i].out == b;
            readers += sys->workers[i].in == b;
        }
        if (writers == 0 || readers == 0)
            fprintf(stderr, "Uyarı: %s tamponunun %s yok\n", sys->buffers[b].name,
                    writers == 0 ? "üreticisi" : "tüketicisi");
    }
    return 0;
}

/* Dosyadaki boş olmayan satırları temizlenmiş olarak okur; satır sayısı ya da -1. */
static int read_lines(const char *path, Line *lines)
{
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        fprintf(stderr, "Yapılandırma dosyası açılamadı: %s (%s)\n", path, strerror(errno));
        return -1;
    }
    char raw[MAX_LINE];
    int n = 0, no = 0, status = 0;
    while (status == 0 && fgets(raw, sizeof raw, f)) {
        no++;
        if (strchr(raw, '\n') == NULL && !feof(f)) {
            status = fail(no, "satır çok uzun", "...");
            break;
        }
        /* Windows düzenleyicilerinin eklediği UTF-8 BOM işaretini atla. */
        char *s = (no == 1 && strncmp(raw, "\xEF\xBB\xBF", 3) == 0) ? raw + 3 : raw;
        normalize(s);
        if (*s == '\0')
            continue;
        if (n == MAX_LINES) {
            status = fail(no, "çok fazla satır", s);
            break;
        }
        lines[n].no = no;
        strcpy(lines[n++].text, s);
    }
    fclose(f);
    return status == 0 ? n : -1;
}

int config_load(const char *path, System *sys)
{
    sys->hold_ms = 1;
    sys->monitor_ms = 100;

    Line *lines = calloc(MAX_LINES, sizeof *lines);
    if (lines == NULL) {
        fprintf(stderr, "Bellek yetersiz\n");
        return -1;
    }
    int n = read_lines(path, lines);
    int status = n < 0 ? -1 : 0;

    /* 1. geçiş: tamponlar ve genel ayarlar (işlenen satır boşaltılır) */
    for (int i = 0; status == 0 && i < n; i++) {
        if (strchr(lines[i].text, '[')) {
            status = parse_buffer(sys, &lines[i]);
            lines[i].text[0] = '\0';
        } else if (strchr(lines[i].text, ':')) {
            int r = parse_setting(sys, &lines[i]);
            if (r < 0)
                status = -1;
            else if (r == 1)
                lines[i].text[0] = '\0';
        } else if (!strchr(lines[i].text, '>')) {
            status = fail(lines[i].no, "anlaşılamayan satır", lines[i].text);
        }
    }
    /* 2. geçiş: üretici-tüketici bağlantıları */
    for (int i = 0; status == 0 && i < n; i++)
        if (strchr(lines[i].text, '>')) {
            status = parse_link(sys, &lines[i]);
            lines[i].text[0] = '\0';
        }
    /* 3. geçiş: iş parçacığı süreleri */
    for (int i = 0; status == 0 && i < n; i++)
        if (lines[i].text[0] != '\0')
            status = parse_interval(sys, &lines[i]);

    free(lines);
    return status == 0 ? validate(sys) : -1;
}

void config_print(const System *sys)
{
    log_event(LOG_ONEMLI, "AYAR", "süre=%ld sn, kilit=%s, tut=%ld ms, kurtarma=%s, izleme=%ld ms",
              sys->duration_s, sys->opposite_locks ? "zit" : "guvenli", sys->hold_ms,
              sys->recovery ? "açık" : "kapalı", sys->monitor_ms);
    for (int i = 0; i < sys->buffer_count; i++)
        log_event(LOG_ONEMLI, "AYAR", "tampon %s[%d]", sys->buffers[i].name,
                  sys->buffers[i].capacity);
    for (int i = 0; i < sys->worker_count; i++) {
        const Worker *w = &sys->workers[i];
        log_event(LOG_ONEMLI, "AYAR", "%-4s %-9s %s%s%s  %ld ms", w->name,
                  w->role == ROLE_PRODUCER ? "üretici" :
                  w->role == ROLE_CONSUMER ? "tüketici" : "aktarıcı",
                  w->in != NO_ONE ? sys->buffers[w->in].name : "",
                  w->role == ROLE_TRANSFER ? " -> " : (w->in != NO_ONE ? " -> (tüketim)" : "(üretim) -> "),
                  w->out != NO_ONE ? sys->buffers[w->out].name : "", w->interval_ms);
    }
}
