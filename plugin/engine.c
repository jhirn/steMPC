/* The steMPC plugin: a screen and a preview player on a track's insert. The work happens in stemmerd (../service), a process
 * of its own, so nothing it does can disturb MPC's audio. A thread here reads the service's state file and starts the
 * service when it isn't running; taps become short messages to its socket. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "engine.h"
#include "plugin_dir.h"
#include "report.h"

#define RUN_DIR "/run/stempc"
#define TXT 128
#define CMD 512
#define FADE 256 /* frames, so a stopped preview doesn't click */
#define OPTS 6
#define SORTS 5 /* columns of the models; the samples' come after them */
#define MAXROWS 20000
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

enum { T_STATUS, T_DETAIL, T_PATH, T_UMODEL, T_DLTEXT, T_SUSE, T_SCOUNT, T_SUSED, T_SFREE, T_DNAME, T_DABOUT,
       T_DSTEMS, T_DSIZE, T_DLICENCE, T_DNOTE, T_DBY, T_DLINK, T_STORE, T_DSTORE, T_HINT, T_COUNT };
static const char *TEXTS[T_COUNT] = {"status", "detail", "path", "umodel", "dltext", "suse", "scount", "sused", "sfree", "dname",
                                     "dabout", "dstems", "dsize", "dlicence", "dnote", "dby", "dlink", "store", "dstore", "hint"};

/* parameters that show one of a few things; the service sends the word */
enum { E_PHASE, E_MVIEW, E_ACT, E_AUDITION, E_MERGE, E_COUNT };
static const char *ENUMS[E_COUNT] = {"phase", "mview", "act", "audition", "merge"};
static const char *WORDS[E_COUNT][12] = {
    {"model", "empty", "ready", "work", "done", "saved", "error", "mready", "mwork", "dready", "dsure"},
    {"list", "detail", "help", "report"},
    {"hidden", "none", "part", "busy", "installed", "used", "sure", "loading", "failed", "help"},
    {"off", "on"},
    {"off", "merge", "unpool"},
};

/* The two lists. The service sends all the rows; which of them are on the screen is decided here, so that scrolling is quick.
 * A row is lines of one text per column; the screen has "<column>_1".. for them, and "<tap>_1".. to touch. */
/* the buttons under the models; the service knows them by number, see groups in service/shelf.go */
static const char *GROUPS[] = {"All", "Instruments", "Vocals", "Cleanup"};

enum { L_POOL, L_MODEL, L_REPORT, L_COUNT };
#define COLS 9
static const struct list_def {
    const char *line, *tap, *drag, *bar, *col[COLS];
    int rows;
} LISTS[L_COUNT] = {
    {"pool", "ptap", "pdrag", "pbar", {"row", NULL, "sub", NULL, "len", "deep"}, 7},
    {"model", "mtap", "mdrag", "mbar", {NULL, "mrow", "msize", "mstems", "mlic", "mstat", NULL, NULL, "mabout"}, 5}, /* the first is the command a tap sends, the sixth and seventh are for the button */
    {"report", "rtap", "rdrag", "rbar", {"rline"}, 20}, /* the plugin's own: the service sends none */
};
#define REPORT_STRIP 5 /* lines under each of the places to touch the report */
#define REPORT_WRAP 120
#define BAR_FRAMES 28 /* in bar.png and bar2.png: nothing, then the places of the handle */

typedef struct {
    int on;
    char *cell[COLS]; /* into the text the service sent; NULL when it has no such column */
} row_t;

typedef struct {
    char text[T_COUNT][TXT], opt[OPTS][TXT], playto[24], show[TXT];
    int group, sort[2], opt_on[OPTS], e[E_COUNT], preview, opt_icon[OPTS], n[L_COUNT];
    float progress, dlprogress;
    row_t *row[L_COUNT];
    char *buf; /* what the rows point into */
} view_t;

/* a preview: 16-bit stereo at 44.1 kHz. The worker loads it, the audio thread plays it and hands the old one back. */
typedef struct {
    int frames, pos;
    int16_t pcm[];
} clip_t;

/* A finger on a list. MPC tells when it comes down on a row (tap) and how far it has moved since (drag), but not when it
 * lifts. So a touch is a tap unless the finger moves soon after. */
typedef struct {
    int list, row;      /* of the tap that waits; row < 0: none */
    int side;           /* it is on the arrow before a sample, or on a model's button */
    long long down;     /* when */
    int dragging;
    float at;           /* how far the finger is, in rows */
    long long moved;    /* when it last moved */
    float from, speed;  /* the place at the start of the measurement, and rows a second */
    long long since;
} finger_t;
#define TAP_MS 200     /* how long a tap waits for a movement */
#define SLOP 0.15f     /* rows a finger may shake without scrolling */
#define DRAG_ROWS 20.0f /* rows for the whole range of the parameter: TALL in plugin/touch_rows.py */
#define LIFT_MS 70     /* no movement for this long: the finger has lifted, or rests */

typedef struct {
    pthread_mutex_t mu;
    pthread_t th;
    int started, quit;
    unsigned rev;
    view_t v;
    float top[L_COUNT];
    finger_t finger;
    long long switched; /* when a stem or audition last was */
    int sock;
    char id[24]; /* tells this instance's previews from another's */
    clip_t *_Atomic next, *_Atomic dead;
    clip_t *cur; /* the audio thread's */
    atomic_int stop, playing, report; /* report: one was asked for */
    int help; /* 1: the "Not working?" page is open, 2: the report. They are the plugin's own, so that they work without the service */
    char *lines; /* the report's text; its rows are in v */
    char said[TXT], saidpath[TXT]; /* how saving a report went, and where it is when that is one place */
} st_t;

static long long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

/* "msize_3" is column msize, row 2; rest is what follows the number. -1 when key isn't name_<number>. */
static int row_key(const char *key, const char *name, const char **rest) {
    size_t n = strlen(name);
    if (strncmp(key, name, n) || key[n] != '_' || key[n + 1] < '1' || key[n + 1] > '9') return -1;
    int i = 0;
    for (key += n + 1; *key >= '0' && *key <= '9' && i < 100; key++) i = i * 10 + *key - '0';
    *rest = key;
    return i - 1;
}

static float max_top(const st_t *s, int l) { return s->v.n[l] > LISTS[l].rows ? (float)(s->v.n[l] - LISTS[l].rows) : 0; }

static void scroll_to(st_t *s, int l, float top) {
    float m = max_top(s, l);
    s->top[l] = top < 0 ? 0 : top > m ? m : top;
}

static int first_row(const st_t *s, int l) { return (int)(s->top[l] + 0.5f); }

static void send_cmd(st_t *s, const char *c) {
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    strcpy(a.sun_path, RUN_DIR "/cmd.sock");
    if (s->sock >= 0) (void)!sendto(s->sock, c, strlen(c), MSG_DONTWAIT | MSG_NOSIGNAL, (struct sockaddr *)&a, sizeof a);
}

static int service_up(st_t *s) { /* a hello that arrives means it is running, and keeps it from going idle */
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    strcpy(a.sun_path, RUN_DIR "/cmd.sock");
    return s->sock >= 0 && sendto(s->sock, "hello", 5, MSG_DONTWAIT | MSG_NOSIGNAL, (struct sockaddr *)&a, sizeof a) == 5;
}

static int start_service(void) { /* or why it can't: an errno */
    char dir[512], exe[600];
    if (!mpc_plugin_dir(dir, sizeof dir)) return 0;
    snprintf(exe, sizeof exe, "%s/stemmerd", dir);
    if (access(exe, X_OK)) return errno;
    /* its own systemd unit, without MPC's LD_PRELOAD; it outlives MPC restarts and leaves by itself when idle */
    char *argv[] = {"systemd-run", "--collect", "--quiet", "--unit=stempc", exe, NULL};
    char *envp[] = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL};
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    for (int fd = 0; fd < 3; fd++) posix_spawn_file_actions_addopen(&fa, fd, "/dev/null", O_RDWR, 0);
    pid_t pid;
    if (!posix_spawn(&pid, "/usr/bin/systemd-run", &fa, NULL, argv, envp)) waitpid(pid, NULL, 0);
    posix_spawn_file_actions_destroy(&fa);
    return 0;
}

/* saves a report, and says where */
static void save_report(char *said, int n, char *path, int pn) {
    char out[1024];
    int got = 0, r;
    char dir[512] = "";
    int p[2];
    pid_t pid;
    strcpy(said, "The report couldn't be saved");
    if (!mpc_plugin_dir(dir, sizeof dir)) strcpy(dir, "unknown");
    if (pipe2(p, O_CLOEXEC)) return;
    char *argv[] = {"sh", "-c", (char *)REPORT, "report", dir, NULL};
    char *envp[] = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL};
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    int bad = posix_spawn(&pid, "/bin/sh", &fa, NULL, argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    close(p[1]);
    if (!bad) {
        while (got < (int)sizeof out - 1 && (r = read(p[0], out + got, sizeof out - 1 - got)) > 0) got += r;
        out[got] = 0;
        char *end = strchr(out, '\n'); /* what to say, and the path */
        if (end) {
            *end++ = 0;
            snprintf(said, n, "%s", out);
            snprintf(path, pn, "%.*s", (int)strcspn(end, "\n"), end);
        }
        waitpid(pid, NULL, 0);
    }
    close(p[0]);
}

static void put(char *d, const char *v) {
    size_t n = strnlen(v, TXT - 1);
    if (n == TXT - 1) while (n && ((unsigned char)v[n] & 0xC0) == 0x80) n--; /* no half UTF-8 character */
    memcpy(d, v, n);
    d[n] = 0;
}

static void add_row(view_t *v, int l, char *e) {
    row_t r = {.on = *e == '1'};
    for (int c = 0; c < COLS && (e = strchr(e, '\t')); c++) {
        *e++ = 0;
        r.cell[c] = e;
    }
    if (v->n[l] >= MAXROWS) return;
    if (v->n[l] % 64 == 0) {
        row_t *more = realloc(v->row[l], (v->n[l] + 64) * sizeof r);
        if (!more) return;
        v->row[l] = more;
    }
    v->row[l][v->n[l]++] = r;
}

/* reads the service's lines; the rows keep pointing into b */
static void parse(char *b, view_t *v) {
    char *save = NULL;
    v->buf = b;
    for (char *l = strtok_r(b, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        char *e = strchr(l, '=');
        if (!e) continue;
        *e++ = 0;
        for (int i = 0; i < L_COUNT; i++) if (!strcmp(l, LISTS[i].line)) add_row(v, i, e);
        for (int i = 0; i < T_COUNT; i++) if (!strcmp(l, TEXTS[i])) put(v->text[i], e);
        for (int i = 0; i < E_COUNT; i++) if (!strcmp(l, ENUMS[i]))
            for (int k = 0; k < COUNT(WORDS[i]) && WORDS[i][k]; k++) if (!strcmp(e, WORDS[i][k])) v->e[i] = k;
        if (!strcmp(l, "progress")) v->progress = strtof(e, NULL);
        else if (!strcmp(l, "dlprogress")) v->dlprogress = strtof(e, NULL);
        else if (!strcmp(l, "preview")) v->preview = atoi(e);
        else if (!strcmp(l, "playto")) snprintf(v->playto, sizeof v->playto, "%s", e);
        else if (!strcmp(l, "show")) put(v->show, e);
        else if (!strcmp(l, "group")) v->group = atoi(e);
        else if (!strcmp(l, "msort")) v->sort[0] = atoi(e);
        else if (!strcmp(l, "psort")) v->sort[1] = atoi(e);
        else if (!strncmp(l, "opt", 3) && l[3] >= '1' && l[3] < '1' + OPTS) {
            if (!l[4]) put(v->opt[l[3] - '1'], e);
            else if (!strcmp(l + 4, "_on")) v->opt_on[l[3] - '1'] = *e == '1';
            else v->opt_icon[l[3] - '1'] = atoi(e);
        }
    }
}

static void free_view(view_t *v) {
    for (int l = 0; l < L_COUNT; l++) free(v->row[l]);
    free(v->buf);
}

static char *read_state(void) {
    struct stat st;
    char *b = NULL;
    int fd = open(RUN_DIR "/state", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NULL;
    if (!fstat(fd, &st) && st.st_size > 0 && st.st_size < 8 << 20 && (b = malloc(st.st_size + 1))) {
        ssize_t n = read(fd, b, st.st_size);
        b[n > 0 ? n : 0] = 0;
    }
    close(fd);
    return b;
}

static clip_t *load_clip(void) {
    clip_t *c = NULL;
    struct stat st;
    int fd = open(RUN_DIR "/preview.raw", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NULL;
    if (!fstat(fd, &st) && st.st_size >= 4 && st.st_size < 64 << 20 && (c = malloc(sizeof *c + st.st_size))) {
        size_t n = 0;
        ssize_t r;
        while (n < (size_t)st.st_size && (r = read(fd, (char *)c->pcm + n, st.st_size - n)) > 0) n += r;
        c->frames = (int)(n / 4);
        c->pos = 0;
    }
    close(fd);
    return c;
}

/* follow the service's preview number: a new one for this instance starts, any change stops what plays */
static void follow_preview(st_t *s, const view_t *v, int *was) {
    free(atomic_exchange(&s->dead, NULL));
    if (v->preview == *was) return;
    *was = v->preview;
    if (v->preview && !strcmp(v->playto, s->id)) {
        clip_t *c = load_clip();
        if (!c) return;
        atomic_store(&s->stop, 0);
        atomic_store(&s->playing, 1);
        free(atomic_exchange(&s->next, c));
    } else atomic_store(&s->stop, 1);
}

/* the pool's cells: name, picture, name of a stem under its sample, fold (0 none, 1 closed, 2 open), length, name of a stem
 * under a stem, and to merge or remove: 1 can be picked, 2 is picked, 3 can't be */
static const char *pool_cell(const view_t *v, int i, int c) {
    return i < v->n[L_POOL] && v->row[L_POOL][i].cell[c] ? v->row[L_POOL][i].cell[c] : "";
}

/* takes over what the service says; s->mu is held */
static void show_view(st_t *s, view_t *v) {
    char shown[TXT];
    strcpy(shown, s->v.show);
    if (v->group != s->v.group) s->top[L_MODEL] = 0;
    v->row[L_REPORT] = s->v.row[L_REPORT], v->n[L_REPORT] = s->v.n[L_REPORT]; /* not the service's */
    s->v.row[L_REPORT] = NULL;
    free_view(&s->v);
    s->v = *v;
    for (int l = 0; l < L_COUNT; l++) scroll_to(s, l, s->top[l]);
    if (strcmp(shown, v->show)) { /* turn to a sample that has just come in, once it is in the list */
        int i = 0;
        while (i < v->n[L_POOL] && strcmp(pool_cell(v, i, 0), v->show) && strcmp(pool_cell(v, i, 2), v->show) && strcmp(pool_cell(v, i, 5), v->show)) i++;
        if (i == v->n[L_POOL]) strcpy(s->v.show, shown);
        else if (i < first_row(s, L_POOL) || i >= first_row(s, L_POOL) + LISTS[L_POOL].rows) scroll_to(s, L_POOL, i);
    }
    s->rev++;
}

/* a tap that no movement followed */
static void settle_tap(st_t *s, long long now) {
    char c[CMD] = "";
    pthread_mutex_lock(&s->mu);
    finger_t *f = &s->finger;
    if (f->row >= 0 && now - f->down >= TAP_MS) {
        int i = first_row(s, f->list) + f->row;
        if (i < s->v.n[f->list]) {
            if (f->list == L_POOL && f->side && atoi(pool_cell(&s->v, i, 3))) snprintf(c, sizeof c, "fold %d", i + 1);
            else if (f->list == L_POOL && !s->v.e[E_MERGE] && s->v.row[L_POOL][i].on && atomic_load(&s->playing)) { /* again: stop */
                atomic_store(&s->stop, 1);
                strcpy(c, "stop");
            } else if (f->list == L_POOL) snprintf(c, sizeof c, "row %d %s", i + 1, s->id);
            else {
                char **w = s->v.row[f->list][i].cell, *does = f->side && w[6] && *w[6] ? w[6] : w[0];
                if (does) snprintf(c, sizeof c, "%s", does);
            }
        }
        f->row = -1;
    }
    pthread_mutex_unlock(&s->mu);
    if (*c) send_cmd(s, c);
}

/* lets a list run on after a flick */
static void coast(st_t *s, long long now, long long ms) {
    pthread_mutex_lock(&s->mu);
    finger_t *f = &s->finger;
    if (f->speed != 0 && now - f->moved > LIFT_MS) {
        float was = s->top[f->list];
        scroll_to(s, f->list, was + f->speed * ms / 1000);
        f->speed *= powf(0.08f, ms / 1000.0f);
        if (fabsf(f->speed) < 2 || s->top[f->list] == was) f->speed = 0;
        s->rev++;
    }
    pthread_mutex_unlock(&s->mu);
}

static void say(st_t *s, const char *t, const char *path) {
    pthread_mutex_lock(&s->mu);
    snprintf(s->said, sizeof s->said, "%s", t);
    snprintf(s->saidpath, sizeof s->saidpath, "%s", path);
    s->rev++;
    pthread_mutex_unlock(&s->mu);
}

/* reads the saved report into rows that fit the screen: long lines are cut up, and runs of spaces are shortened */
static void load_report(st_t *s, const char *path) {
    enum { MOST = 200000 };
    FILE *f = fopen(path, "r");
    if (!f) return;
    char *in = malloc(MOST + 1), *out = malloc(3 * MOST + 2), *o = out;
    int n = in ? (int)fread(in, 1, MOST, f) : 0, count = 0, room = 0;
    row_t *rows = NULL;
    fclose(f);
    if (out && n > 0) {
        in[n] = 0;
        for (char *l = in, *next; l; l = next) {
            if ((next = strchr(l, '\n'))) *next++ = 0;
            if (!next && !*l) break;
            do {
                if (count == room) {
                    row_t *more = realloc(rows, (room += 256) * sizeof *rows);
                    if (!more) goto done;
                    rows = more;
                }
                rows[count] = (row_t){0};
                rows[count++].cell[0] = o;
                int w = 0;
                for (; *l && (w < REPORT_WRAP || (*l & 0xC0) == 0x80); l++) {
                    if (w > 1 && *l == ' ' && o[-1] == ' ' && o[-2] == ' ') continue;
                    *o++ = *l == '\t' ? ' ' : *l;
                    w++;
                }
                if (*l) { /* between words, if there is a space not too far back */
                    int back = 0;
                    while (back < 40 && back < w - 1 && o[-1 - back] != ' ') back++;
                    if (back < 40 && back < w - 1) o -= back, l -= back;
                }
                *o++ = 0;
            } while (*l);
        }
    }
done:
    free(in);
    if (!count) {
        free(out), free(rows);
        return;
    }
    pthread_mutex_lock(&s->mu);
    free(s->v.row[L_REPORT]), free(s->lines);
    s->v.row[L_REPORT] = rows, s->v.n[L_REPORT] = count, s->lines = out, s->top[L_REPORT] = 0;
    s->rev++;
    pthread_mutex_unlock(&s->mu);
}

static void *worker(void *p) {
    st_t *s = p;
    int since = 1000, tries = 0, why = 0, preview = -1, played = 0;
    char *was = NULL;
    long long before = now_ms();
    for (;;) {
        pthread_mutex_lock(&s->mu);
        int quit = s->quit;
        pthread_mutex_unlock(&s->mu);
        if (quit) break;
        long long now = now_ms();
        settle_tap(s, now);
        coast(s, now, now - before);
        before = now;
        if (++since >= 60) { /* every 3 s */
            since = 0;
            if (service_up(s)) tries = 0;
            else if (tries++ < 3 || why) why = start_service();
        }
        int report = atomic_load(&s->report);
        if (report == 1) { /* say so first, it can take a few seconds */
            say(s, "Saving", "");
            atomic_store(&s->report, 2);
        } else if (report == 2) {
            char said[TXT], path[512] = "";
            save_report(said, sizeof said, path, sizeof path);
            if (*path) load_report(s, path);
            say(s, said, !strcmp(said, "Report saved to") && !strncmp(path, "/media/", 7) ? path + 7 : ""); /* as the MPC and a computer show it */
            atomic_store(&s->report, 0);
        }
        char *b = read_state();
        if (!b && (b = malloc(400))) { /* the texts of path and hint are written over the empty list */
            if (why == ENOENT) snprintf(b, 400, "phase=error\nstatus=steMPC isn't complete\nact=hidden\npath=A part of steMPC is missing\nhint=Install it again with the Plugin Manager\n");
            else if (why) snprintf(b, 400, "phase=error\nstatus=steMPC can't run here\nact=hidden\npath=MPC won't run steMPC from this drive\nhint=Install it on the internal drive with the Plugin Manager\n");
            else if (tries > 3) snprintf(b, 400, "phase=error\nstatus=The stemmer service didn't start\nact=hidden\npath=steMPC didn't start\nhint=Turn the MPC off and on. If that doesn't help, install steMPC again\n");
            else snprintf(b, 400, "phase=error\nstatus=Starting\nact=hidden\n");
        }
        int playing = atomic_load(&s->playing), news = b && (!was || strcmp(b, was));
        if (news) {
            free(was);
            was = strdup(b);
            view_t v;
            memset(&v, 0, sizeof v);
            parse(b, &v);
            b = NULL;
            pthread_mutex_lock(&s->mu);
            show_view(s, &v);
            pthread_mutex_unlock(&s->mu);
        }
        free(b);
        if (preview < 0) preview = s->v.preview; /* one that was playing before this instance existed */
        follow_preview(s, &s->v, &preview);
        if (playing != played) {
            pthread_mutex_lock(&s->mu);
            s->rev++;
            pthread_mutex_unlock(&s->mu);
        }
        played = playing;
        struct timespec t = {0, 50000000};
        nanosleep(&t, NULL);
    }
    free(was);
    return NULL;
}

static void *create(const char *d) {
    (void)d;
    st_t *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    pthread_mutex_init(&s->mu, NULL);
    s->v.e[E_PHASE] = 6;
    s->finger.row = -1;
    strcpy(s->v.text[T_STATUS], "Starting");
    static atomic_int count;
    snprintf(s->id, sizeof s->id, "%d-%d", (int)getpid(), atomic_fetch_add(&count, 1));
    s->sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    pthread_attr_t a; /* an ordinary thread even when MPC creates us from a real-time one */
    struct sched_param sp = {0};
    pthread_attr_init(&a);
    pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&a, SCHED_OTHER);
    pthread_attr_setschedparam(&a, &sp);
    s->started = !pthread_create(&s->th, &a, worker, s);
    pthread_attr_destroy(&a);
    return s;
}

static void destroy(void *i) {
    st_t *s = i;
    if (!s) return;
    pthread_mutex_lock(&s->mu);
    s->quit = 1;
    pthread_mutex_unlock(&s->mu);
    if (s->started) pthread_join(s->th, NULL);
    if (s->sock >= 0) close(s->sock);
    free(atomic_load(&s->next));
    free(atomic_load(&s->dead));
    free(s->cur);
    free_view(&s->v);
    free(s->lines);
    pthread_mutex_destroy(&s->mu);
    free(s);
}

static void midi(void *i, const uint8_t *m, int n) { (void)i, (void)m, (void)n; }

/* buttons that send their own name */
static const char *PLAIN[] = {"start", "cancel", "download", "use", "remove", "keep", "delete", "back"};
static const char *TAPPED[] = {"addpool", "report", "help", "helpback", "viewreport"};

static void tap(st_t *s, int l, int row, int side) {
    long long now = now_ms();
    pthread_mutex_lock(&s->mu);
    finger_t *f = &s->finger;
    int running = f->speed != 0; /* a touch stops it, and does nothing else */
    memset(f, 0, sizeof *f);
    f->list = l;
    f->side = side;
    f->row = running ? -1 : row;
    f->down = f->since = now;
    pthread_mutex_unlock(&s->mu);
}

static void drag(st_t *s, int l, float at) {
    long long now = now_ms();
    pthread_mutex_lock(&s->mu);
    finger_t *f = &s->finger;
    if (!f->dragging && fabsf(at) > SLOP) {
        f->dragging = 1;
        f->row = -1;
        f->at = f->from = at > 0 ? SLOP : -SLOP;
    }
    if (f->dragging && f->list == l) {
        if (now - f->since > 100) { /* measure the speed over the last tenth of a second or so */
            f->since = f->moved > f->since ? f->moved : now;
            f->from = f->at;
        }
        scroll_to(s, l, s->top[l] + at - f->at);
        f->at = at;
        f->moved = now;
        float v = (at - f->from) * 1000 / (now - f->since > 30 ? now - f->since : 30);
        f->speed = fabsf(v) < 6 ? 0 : v > 60 ? 60 : v < -60 ? -60 : v;
        s->rev++;
    }
    pthread_mutex_unlock(&s->mu);
}

/* MPC doesn't say which tab is open. Something touched in SPLIT does, and then MODELS goes back to its list. */
static void left_models(st_t *s, const char *key) {
    static const char *SPLIT[] = {"ptap", "pfold", "opttap"};
    const char *rest;
    int i = 0, in = !strcmp(key, "start") || !strcmp(key, "addpool") || !strcmp(key, "pdrag");
    for (; i < COUNT(SPLIT); i++) in |= row_key(key, SPLIT[i], &rest) >= 0;
    if (!in) return;
    pthread_mutex_lock(&s->mu);
    int back = s->v.e[E_MVIEW] == 1;
    if (back) s->v.e[E_MVIEW] = 0; /* asked once */
    if (s->help) s->help = 0, s->rev++;
    pthread_mutex_unlock(&s->mu);
    if (back) send_cmd(s, "back");
}

static void set_param(void *inst, const char *key, const char *val) {
    st_t *s = inst;
    char c[48];
    const char *rest;
    float v = strtof(val, NULL);
    left_models(s, key);
    for (int l = 0; l < L_COUNT; l++) {
        int i = row_key(key, LISTS[l].tap, &rest);
        if (i >= 0) tap(s, l, l == L_REPORT ? -1 : i, 0); /* nothing to pick in a report */
        else if ((i = row_key(key, l == L_POOL ? "pfold" : "mget", &rest)) >= 0) tap(s, l, i, 1);
        else if (!strcmp(key, LISTS[l].drag)) drag(s, l, (v - 0.5f) * DRAG_ROWS * (l == L_REPORT ? REPORT_STRIP : 1));
        else continue;
        return;
    }
    if (!strcmp(key, "odrag")) return;
    int sort = row_key(key, "osort", &rest), group = row_key(key, "ogroup", &rest), store = row_key(key, "ostore", &rest), i = sort >= 0 ? sort : group >= 0 ? group : store >= 0 ? store : row_key(key, "opttap", &rest);
    if (i >= 0) {
        long long now = now_ms(); /* a switch must not turn twice for one touch */
        if (now - s->switched < 150) return;
        s->switched = now;
        if (sort >= 0) snprintf(c, sizeof c, "sort %d", i + 1);
        else if (store >= 0) strcpy(c, "store");
        else if (group >= 0) snprintf(c, sizeof c, "group %d", i + 1);
        else if (i < OPTS) snprintf(c, sizeof c, "opt %d", i + 1);
        else if (i == OPTS) snprintf(c, sizeof c, "audition %s", s->id);
        else strcpy(c, i == OPTS + 1 ? "merge" : "unpool");
        send_cmd(s, c);
        return;
    }
    if (v < 0.5f) return; /* the rest are taps */
    int help = !strcmp(key, "help");
    if (help || !strcmp(key, "helpback")) {
        pthread_mutex_lock(&s->mu);
        s->help = help ? 1 : s->help - (s->help > 0);
        if (!s->help || help) *s->said = *s->saidpath = 0;
        s->rev++;
        pthread_mutex_unlock(&s->mu);
    } else if (!strcmp(key, "viewreport")) {
        pthread_mutex_lock(&s->mu);
        if (s->v.n[L_REPORT]) s->help = 2, s->top[L_REPORT] = 0, s->rev++;
        pthread_mutex_unlock(&s->mu);
    } else if (!strcmp(key, "report")) atomic_store(&s->report, 1);
    else if (!strcmp(key, "addpool")) send_cmd(s, "pool");
    else for (i = 0; i < COUNT(PLAIN); i++) if (!strcmp(key, PLAIN[i])) send_cmd(s, key);
}

/* the place of a stem's picture in icons.png and tags.png: nothing, then each one off and on */
#define ICONS 21
static float icon(int kind, int on) { return kind > 0 && kind <= ICONS ? (float)(2 * kind - 1 + on) / (2 * ICONS) : 0; }

static float bar(const st_t *s, int l) {
    float m = max_top(s, l);
    return m > 0 ? (1 + s->top[l] / m * (BAR_FRAMES - 2)) / (BAR_FRAMES - 1) : 0;
}

static int get_param(void *inst, const char *key, char *b, int n) {
    st_t *s = inst;
    int r = 0, i;
    const char *t = NULL, *rest;
    pthread_mutex_lock(&s->mu);
    const view_t *v = &s->v;
    if (!strcmp(key, "display_rev")) r = snprintf(b, n, "%u", s->rev);
    else if (!strcmp(key, "progress")) r = snprintf(b, n, "%.4f", v->progress);
    else if (!strcmp(key, "dlprogress")) r = snprintf(b, n, "%.4f", v->dlprogress);
    else if (!strcmp(key, "playing")) r = snprintf(b, n, "%d", atomic_load(&s->playing));
    else if ((i = row_key(key, "opt", &rest)) >= 0 && i < OPTS) {
        if (!*rest) t = v->opt[i];
        else if (!strcmp(rest, "_on")) r = snprintf(b, n, "%d", v->opt_on[i]);
    } else {
        if (!strcmp(key, "aud_1")) t = "AUDITION";
        if (!strcmp(key, "mrg_1")) t = "MERGE";
        if (!strcmp(key, "mrg_1_on")) r = snprintf(b, n, "%d", v->e[E_MERGE] == 1);
        if (!strcmp(key, "del_1")) t = "REMOVE";
        if (!strcmp(key, "del_1_on")) r = snprintf(b, n, "%d", v->e[E_MERGE] == 2);
        if (!strcmp(key, "aud_1_on")) r = snprintf(b, n, "%d", v->e[E_AUDITION]);
        for (i = 0; i < T_COUNT; i++) if (!strcmp(key, TEXTS[i])) t = v->text[i];
        for (i = 0; i < E_COUNT; i++) if (!strcmp(key, ENUMS[i])) r = snprintf(b, n, "%d", !s->help ? v->e[i] : i == E_MVIEW ? s->help + 1 : i == E_ACT ? 9 : v->e[i]);
        if (!strcmp(key, "said")) t = s->said;
        if (!strcmp(key, "hasreport")) r = snprintf(b, n, "%d", s->help == 1 && v->n[L_REPORT] > 0);
        if (!strcmp(key, "saidpath")) t = s->saidpath;
        for (i = 0; i < COUNT(PLAIN); i++) if (!strcmp(key, PLAIN[i])) r = snprintf(b, n, "0");
        for (i = 0; i < COUNT(TAPPED); i++) if (!strcmp(key, TAPPED[i])) r = snprintf(b, n, "0");
        if ((i = row_key(key, "group", &rest)) >= 0 && i < COUNT(GROUPS)) {
            if (!*rest) t = GROUPS[i];
            else r = snprintf(b, n, "%d", v->group == i + 1);
        }
        if (row_key(key, "ogroup", &rest) >= 0 || row_key(key, "ostore", &rest) >= 0) r = snprintf(b, n, "0.5");
        if ((i = row_key(key, "opttap", &rest)) >= 0 || !strcmp(key, "odrag")) r = snprintf(b, n, "0.5");
        if ((i = row_key(key, "optbox", &rest)) >= 0 && i < OPTS) r = snprintf(b, n, "%.1f", !*v->opt[i] ? 0.0f : v->opt_on[i] ? 1.0f : 0.5f);
        if ((i = row_key(key, "oicon", &rest)) >= 0 && i < OPTS) r = snprintf(b, n, "%.4f", icon(v->opt_icon[i], v->opt_on[i]));
        if ((i = row_key(key, "tagicon", &rest)) >= 0) {
            i += first_row(s, L_POOL);
            r = snprintf(b, n, "%.4f", icon(atoi(pool_cell(v, i, 1)), 0));
        }
        int check = row_key(key, "check", &rest); /* the box to pick a stem with, or a shade over a row that can't be picked */
        if ((i = check >= 0 ? check : row_key(key, "shade", &rest)) >= 0) {
            int mark = atoi(pool_cell(v, i + first_row(s, L_POOL), 6));
            r = snprintf(b, n, "%.1f", check < 0 ? (mark == 3 ? 1.0f : 0.0f) : mark == 1 ? 0.5f : mark == 2 ? 1.0f : 0.0f);
        }
        int nest = row_key(key, "nest", &rest); /* a sample's arrow is at the left, a stem's a step further in */
        if ((i = nest >= 0 ? nest : row_key(key, "fold", &rest)) >= 0) {
            i += first_row(s, L_POOL);
            r = snprintf(b, n, "%.4f", !*pool_cell(v, i, 2) == (nest < 0) ? atoi(pool_cell(v, i, 3)) / 2.0f : 0);
        }
        if (row_key(key, "pfold", &rest) >= 0 || row_key(key, "mget", &rest) >= 0 || row_key(key, "osort", &rest) >= 0) r = snprintf(b, n, "0.5");
        if ((i = row_key(key, "mlook", &rest)) >= 0) {
            i += first_row(s, L_MODEL);
            r = snprintf(b, n, "%.4f", i < v->n[L_MODEL] && v->row[L_MODEL][i].cell[7] ? atoi(v->row[L_MODEL][i].cell[7]) / 4.0f : 0);
        }
        if ((i = row_key(key, "arrow", &rest)) >= 0) { /* none, up, down */
            int by = v->sort[i >= SORTS], at = i >= SORTS ? i - SORTS + 1 : i + 1;
            r = snprintf(b, n, "%.1f", by == at ? 0.5f : by == -at ? 1.0f : 0.0f);
        }
        for (int l = 0; l < L_COUNT; l++) {
            const struct list_def *d = &LISTS[l];
            if (row_key(key, d->tap, &rest) >= 0 || !strcmp(key, d->drag)) r = snprintf(b, n, "0.5");
            if (!strcmp(key, d->bar)) r = snprintf(b, n, "%.4f", bar(s, l));
            for (int c = 0; c < COLS; c++) {
                if (!d->col[c] || (i = row_key(key, d->col[c], &rest)) < 0) continue;
                i += first_row(s, l);
                const row_t *w = i < v->n[l] ? &v->row[l][i] : NULL;
                if (!*rest) t = w && w->cell[c] ? w->cell[c] : "";
                else if (!strcmp(rest, "_on")) r = snprintf(b, n, "%d", w && w->on);
            }
        }
    }
    if (t) r = snprintf(b, n, "%.*s", TXT - 1, *t ? t : " ");
    pthread_mutex_unlock(&s->mu);
    return r;
}

/* The track's audio passes through untouched; a preview is added on top. */
static void process(void *inst, const int16_t *in, int16_t *out, int frames) {
    st_t *s = inst;
    memcpy(out, in, sizeof(int16_t) * 2 * frames);
    if (atomic_load(&s->next) && (!s->cur || !atomic_load(&s->dead))) {
        if (s->cur) atomic_store(&s->dead, s->cur);
        s->cur = atomic_exchange(&s->next, NULL);
    }
    clip_t *c = s->cur;
    if (!c || c->pos >= c->frames) return;
    if (atomic_load(&s->stop) && c->frames - c->pos > FADE) c->frames = c->pos + FADE;
    for (int i = 0; i < frames && c->pos < c->frames; i++, c->pos++) {
        int left = c->frames - c->pos;
        for (int k = 0; k < 2; k++) {
            int x = c->pcm[c->pos * 2 + k];
            if (left < FADE) x = x * left / FADE;
            x += out[i * 2 + k];
            out[i * 2 + k] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
        }
    }
    if (c->pos >= c->frames && !atomic_load(&s->next)) atomic_store(&s->playing, 0);
}

static const mpc_engine_t ENGINE = {create, destroy, midi, set_param, get_param, NULL, process, NULL};
const mpc_engine_t *mpc_engine(void) { return &ENGINE; }
