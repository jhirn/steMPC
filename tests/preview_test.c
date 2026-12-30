/* The plugin's audio: the track passes through untouched, a preview plays on top once, and stops without a click.
 * Its lists: which rows are on the screen, and what a tap, a drag and a flick do.
 * Runs as root in a container, with files standing in for the service. */
#include "engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define N 128
#define CHECK(c) do { if (!(c)) { printf("preview_test.c:%d: %s\n", __LINE__, #c); exit(1); } } while (0)

static const mpc_engine_t *E;
static int16_t in[2 * N], out[2 * N];

static void state(int preview, const char *to) {
    FILE *f = fopen("/run/stempc/state.new", "w");
    fprintf(f, "phase=ready\nstatus=Ready\npreview=%d\nplayto=%s\npool=1\tS0\t0\t\t0\t\n", preview, to);
    fclose(f);
    rename("/run/stempc/state.new", "/run/stempc/state");
}

static int playing(void *p) {
    char b[8] = "";
    E->get_param(p, "playing", b, sizeof b);
    return atoi(b);
}

static int wait_playing(void *p, int want) {
    for (int i = 0; i < 300 && playing(p) != want; i++) usleep(10000);
    return playing(p) == want;
}

static const char *get(void *p, const char *key) {
    static char b[256];
    b[0] = 0;
    E->get_param(p, key, b, sizeof b);
    return b;
}

static int first(void *p) { return atoi(get(p, "mrow_1") + 1); }

/* a finger moves by so many rows in so many steps of 10 ms */
static void move(void *p, float rows, int steps) {
    char v[16];
    for (int i = 1; i <= steps; i++) {
        snprintf(v, sizeof v, "%.4f", 0.5f + rows / 20 * i / steps);
        E->set_param(p, "mdrag", v);
        usleep(10000);
    }
}

/* the command the plugin sent last, or "" */
static char sent_last[512];
static const char *sent(int sock) {
    char b[sizeof sent_last];
    ssize_t n;
    sent_last[0] = 0;
    usleep(500000);
    while ((n = recv(sock, b, sizeof b - 1, MSG_DONTWAIT)) > 0) {
        b[n] = 0;
        if (strncmp(b, "hello", 5)) strcpy(sent_last, b); /* hello comes every 3 s, whatever else is sent */
    }
    return sent_last;
}

static void lists(void *p) {
    struct sockaddr_un a = {.sun_family = AF_UNIX, .sun_path = "/run/stempc/cmd.sock"};
    int sock = socket(AF_UNIX, SOCK_DGRAM, 0);
    CHECK(!bind(sock, (void *)&a, sizeof a));
    FILE *f = fopen("/run/stempc/state.new", "w");
    fprintf(f, "phase=ready\nmview=list\nmsort=2\npsort=-1\nopt2=Bass\nopt2_on=1\nopt2_icon=2\n");
    for (int i = 0; i < 40; i++) fprintf(f, "model=%d\topen m%d\tM%d\t%d MB\t2\tMIT\t%s\t%s\t%d\n", i == 1, i, i, i * 10, i == 1 ? "Selected" : "Get", i == 3 ? "get m3" : "", i == 1 ? 1 : 3);
    for (int i = 0; i < 3; i++) fprintf(f, "pool=0\t%s\t%d\t%s\t%d\t8.0 s\n", i ? "" : "S0", i, i == 1 ? "S1" : i ? "S2" : "", i ? 0 : 2);
    fclose(f);
    rename("/run/stempc/state.new", "/run/stempc/state");
    for (int i = 0; i < 300 && strcmp(get(p, "mrow_1"), "M0"); i++) usleep(10000);
    CHECK(!strcmp(get(p, "mrow_7"), "M6") && !strcmp(get(p, "msize_7"), "60 MB") && !strcmp(get(p, "mlic_1"), "MIT"));
    CHECK(!strcmp(get(p, "mrow_2_on"), "1") && !strcmp(get(p, "mrow_1_on"), "0"));
    CHECK(!strcmp(get(p, "sub_3"), "S2") && !strcmp(get(p, "row_3"), " ") && !strcmp(get(p, "len_1"), "8.0 s") && !strcmp(get(p, "row_4"), " ") && atof(get(p, "pbar")) == 0 && atof(get(p, "mbar")) > 0);
    sent(sock);

    E->set_param(p, "mtap_3", "1");
    move(p, 0.1f, 2); /* a finger is never quite still */
    CHECK(!strcmp(sent(sock), "open m2") && first(p) == 0);
    CHECK(atof(get(p, "mlook_2")) == 0.25 && atof(get(p, "mlook_1")) == 0.75 && !strcmp(get(p, "mstat_2"), "Selected"));
    E->set_param(p, "mget_4", "1");
    CHECK(!strcmp(sent(sock), "get m3"));
    E->set_param(p, "mget_2", "1"); /* not a button: opens it */
    CHECK(!strcmp(sent(sock), "open m1"));
    E->set_param(p, "ptap_2", "1");
    CHECK(!strncmp(sent(sock), "row 2 ", 6));
    CHECK(atof(get(p, "tagicon_1")) == 0 && atof(get(p, "tagicon_3")) > atof(get(p, "tagicon_2")));
    CHECK(!strcmp(get(p, "opt_2"), "Bass") && !strcmp(get(p, "opt_2_on"), "1") && atof(get(p, "oicon_2")) > 0 && atof(get(p, "oicon_1")) == 0);
    E->set_param(p, "opttap_2", "1");
    E->set_param(p, "opttap_2", "1"); /* one touch may come twice */
    usleep(10000);
    CHECK(!strcmp(sent(sock), "opt 2"));
    CHECK(atof(get(p, "arrow_2")) == 0.5 && atof(get(p, "arrow_1")) == 0 && atof(get(p, "arrow_6")) == 1 && atof(get(p, "arrow_7")) == 0);
    CHECK(atof(get(p, "fold_1")) == 1 && atof(get(p, "fold_2")) == 0);
    E->set_param(p, "osort_7", "1");
    CHECK(!strcmp(sent(sock), "sort 7"));
    E->set_param(p, "pfold_1", "1");
    CHECK(!strcmp(sent(sock), "fold 1"));
    E->set_param(p, "pfold_2", "1"); /* no arrow there: an ordinary tap */
    CHECK(!strncmp(sent(sock), "row 2 ", 6));
    E->set_param(p, "opttap_7", "1");
    CHECK(!strncmp(sent(sock), "audition ", 9));
    E->set_param(p, "ptap_7", "1"); /* an empty row */
    CHECK(!*sent(sock));

    E->set_param(p, "mtap_7", "1");
    move(p, 5.15f, 120); /* slowly: the list stays under the finger, and nothing is opened */
    CHECK(!*sent(sock) && first(p) == 5);
    E->set_param(p, "mtap_1", "1");
    move(p, -9, 120);
    CHECK(!*sent(sock) && first(p) == 0); /* no further than the start */
    E->set_param(p, "mtap_7", "1");
    move(p, 5.15f, 10); /* a flick runs on */
    CHECK(!*sent(sock) && first(p) > 7);
    E->set_param(p, "mtap_7", "1"); /* and a touch stops it, without opening anything */
    usleep(150000);
    int at = first(p);
    CHECK(!*sent(sock) && first(p) == at);

    E->set_param(p, "opttap_8", "1");
    CHECK(!strcmp(sent(sock), "merge") && !strcmp(get(p, "mrg_1_on"), "0"));
    f = fopen("/run/stempc/state.new", "w"); /* a sample that can't be picked, a picked stem and one that can be */
    fprintf(f, "phase=mready\nmerge=merge\npool=0\tS0\t0\t\t2\t8.0 s\t\t3\npool=1\t\t1\tS1\t0\t8.0 s\t\t2\npool=0\t\t1\tS2\t0\t8.0 s\t\t1\n");
    fclose(f);
    rename("/run/stempc/state.new", "/run/stempc/state");
    for (int i = 0; i < 300 && strcmp(get(p, "mrg_1_on"), "1"); i++) usleep(10000);
    CHECK(atoi(get(p, "phase")) == 7 && atoi(get(p, "merge")) == 1);
    CHECK(atof(get(p, "shade_1")) == 1 && atof(get(p, "shade_2")) == 0 && atof(get(p, "shade_3")) == 0 && atof(get(p, "shade_4")) == 0);
    CHECK(atof(get(p, "check_1")) == 0 && atof(get(p, "check_2")) == 1 && atof(get(p, "check_3")) == 0.5 && atof(get(p, "check_4")) == 0);
    CHECK(!strcmp(get(p, "del_1_on"), "0"));
    E->set_param(p, "opttap_9", "1");
    CHECK(!strcmp(sent(sock), "unpool"));
    E->set_param(p, "pfold_2", "1"); /* on its box */
    CHECK(!strncmp(sent(sock), "row 2 ", 6));
    close(sock);
}

int main(void) {
    enum { LEN = 4410 };
    char id[24];
    mkdir("/run/stempc", 0755);
    FILE *f = fopen("/run/stempc/preview.raw", "w");
    for (int i = 0; i < LEN * 2; i++) { int16_t v = 1000; fwrite(&v, 2, 1, f); }
    fclose(f);
    for (int i = 0; i < 2 * N; i++) in[i] = (int16_t)(i * 7 - 900);
    state(3, "someone-else");
    E = mpc_engine();
    void *p = E->create(NULL);
    usleep(500000);
    E->process(p, in, out, N);
    CHECK(!memcmp(in, out, sizeof in)); /* passes through; an old preview doesn't start */

    snprintf(id, sizeof id, "%d-0", (int)getpid());
    state(4, id);
    CHECK(wait_playing(p, 1));
    E->process(p, in, out, N);
    for (int i = 0; i < 2 * N; i++) CHECK(out[i] == in[i] + 1000);
    int blocks = 1;
    while (playing(p) && blocks < 1000) { E->process(p, in, out, N); blocks++; }
    CHECK(blocks == (LEN + N - 1) / N);
    E->process(p, in, out, N);
    CHECK(!memcmp(in, out, sizeof in));

    memset(in, 0, sizeof in);
    state(5, id);
    CHECK(wait_playing(p, 1));
    E->process(p, in, out, N);
    CHECK(out[0] == 1000);
    E->set_param(p, "ptap_1", "1"); /* on the picked one that plays: stop */
    usleep(400000);
    int last = 1000;
    for (blocks = 0; playing(p) && blocks < 100; blocks++) {
        E->process(p, in, out, N);
        for (int i = 0; i < N; i++) { CHECK(abs(out[2 * i] - last) < 20); last = out[2 * i]; }
    }
    CHECK(blocks <= 3 && last < 20);

    state(6, "someone-else");
    usleep(500000);
    CHECK(!playing(p));
    lists(p);
    E->destroy(p);
    puts("preview test: all passed");
    return 0;
}
