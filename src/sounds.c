/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See sounds.h. */
#include "sounds.h"

#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "params.h"
#include "scenes.h"

Sound sound[MAXSOUND];
int nsound;
static char dir[400];

typedef struct { Set s[MAXSET]; int n, at; } Wait;
typedef struct { uint32_t id; char name[NAMELEN]; int patch; } Label;
static Wait wait_[NU];              /* what is still to be sent */
static Label label[NU];
#define NSLOTNAME 64              /* (sixteen SP-1s' worth) */
static struct { uint32_t id; int slot; char name[NAMELEN]; } slotname[NSLOTNAME];
static int nslotname;

/* everything a sound is, in the order it must go: the chord first (it takes the voices' notes back) */
static const uint8_t self_cc[4] = {CC_SCALE, CC_RANGE, CC_LENGTH, CC_SELF};    /* (it begins with the last) */
int sounds_keys(Set *k)
{
    static const uint8_t U[] = {CC_CHORD, CC_ROOT, CC_WAVE, CC_FILTER},
                         T[] = {CC_FOLD, CC_FM, CC_CUTOFF, CC_RESONANCE, CC_SYMMETRY, CC_WAVE, CC_NOTE, CC_FILTER};
    int n = 0, i, b;
#define ADD(ba, c) (k[n].bank = (uint8_t)(ba), k[n].cc = (uint8_t)(c), k[n++].val = 0)
    for (i = 0; i < 4; i++) ADD(0, U[i]);
    for (i = CC_FOLD; i <= CC_HIGHCUT; i++) ADD(0, i);
    for (i = CC_MORPH; i <= CC_GATE; i++) ADD(0, i);
    for (i = 0; i < NHOW; i++) ADD(0, how_cc[i]);
    ADD(0, CC_DETUNE);
    for (i = CC_LEVEL; i < CC_LEVEL + 16; i++) ADD(0, i);
    for (i = 0; i < 4; i++) ADD(0, self_cc[i]);
    for (b = 1; b < BANKS; b++) {
        for (i = 0; i < 8; i++) ADD(b, T[i]);
        for (i = CC_MORPH; i <= CC_GATE; i++) ADD(b, i);
    }
#undef ADD
    return n;
}

static void path(char *out, int n, const char *name) { snprintf(out, (size_t)n, "%s/%s.txt", dir, name); }
static int by_name(const void *a, const void *b) { return strcmp(((const Sound *)a)->name, ((const Sound *)b)->name); }

static int good_name(const char *s)
{
    int n = 0;
    if (*s == ' ')
        return 0;
    for (; *s; s++, n++)
        if (!isupper((unsigned char)*s) && !isdigit((unsigned char)*s) && *s != ' ' && *s != '-')
            return 0;
    return n > 0 && n < NAMELEN && s[-1] != ' ';
}
static int find(const char *name)
{
    int i;
    for (i = 0; i < nsound; i++)
        if (!strcmp(sound[i].name, name))
            return i;
    return -1;
}

/* one file: how many parts; with a part's number, that part. Anything out of range is left out */
static int read_sound(const char *name, int part, Set *out, int *nout)
{
    char p[460], line[80];
    int parts = 0, b, c, v;
    FILE *f;
    path(p, sizeof p, name);
    if (nout)
        *nout = 0;
    if (!(f = fopen(p, "r")))
        return 0;
    if (!fgets(line, sizeof line, f) || strncmp(line, "quartet sound 1", 15)) {
        fclose(f);
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "part", 4))
            parts++;
        else if (out && parts - 1 == part && *nout < MAXSET && sscanf(line, "%d %d %d", &b, &c, &v) == 3 && b >= 0 && b < BANKS &&
                 c >= 0 && c < 120 && v >= 0 && v < 128) {
            out[*nout].bank = (uint8_t)b;
            out[*nout].cc = (uint8_t)c;
            out[(*nout)++].val = (uint8_t)v;
        }
    }
    fclose(f);
    return parts > NU ? NU : parts;
}

void sounds_init(const char *d)
{
    DIR *h;
    struct dirent *e;
    snprintf(dir, sizeof dir, "%s", d);
    nsound = nslotname = 0;
    memset(wait_, 0, sizeof wait_);
    memset(label, 0, sizeof label);
    if (!(h = opendir(d)))
        return;
    while ((e = readdir(h)) && nsound < MAXSOUND) {
        size_t n = strlen(e->d_name);
        char nm[NAMELEN];
        if (n < 5 || n - 4 >= NAMELEN || strcmp(e->d_name + n - 4, ".txt"))
            continue;
        memcpy(nm, e->d_name, n - 4);
        nm[n - 4] = 0;
        if (!good_name(nm) || !(sound[nsound].parts = read_sound(nm, 0, NULL, NULL)))
            continue;
        strcpy(sound[nsound++].name, nm);
    }
    closedir(h);
    qsort(sound, (size_t)nsound, sizeof sound[0], by_name);
}

/* a number that is to be in it: at val unless it has one already, or whatever it has */
static int has(const Wait *w, int bank, int cc)
{
    int k;
    for (k = 0; k < w->n; k++)
        if (w->s[k].bank == bank && w->s[k].cc == cc)
            return w->s[k].val;
    return -1;
}
static void put_in(Wait *w, int bank, int cc, int val, int over)
{
    int k;
    for (k = 0; k < w->n && (w->s[k].bank != bank || w->s[k].cc != cc); k++) {}
    if (k == w->n && w->n < MAXSET)
        w->s[w->n++] = (Set){(uint8_t)bank, (uint8_t)cc, (uint8_t)val};
    else if (over && k < w->n)
        w->s[k].val = (uint8_t)val;
}

/* how it is played. A drone's sound on an SP-1 being played as a synth gives it its timbre, and leaves it a synth; a synth's
 * sound brings its envelope along. From before there were envelopes: a drone */
static void played(Wait *w, int u)
{
    const int synth = units_get(u, 0, CC_KEYS) >= 64, was = has(w, 0, CC_KEYS);
    int k, drone = was >= 0 && was < 64;
    if (was < 0) {
        for (k = 0; k < NHOW - 1 && (has(w, 0, how_cc[k]) < 0 || has(w, 0, how_cc[k]) == how[PLAY_DRONE].set[k]); k++) {}
        drone = k == NHOW - 1;
    }
    for (k = 0; k < NHOW; k++)
        if (synth && (drone || how_cc[k] == CC_KEYS))
            put_in(w, 0, how_cc[k], units_get(u, 0, how_cc[k]), drone);
        else
            put_in(w, 0, how_cc[k], how[PLAY_DRONE].set[k], 0);
    if (has(w, 0, CC_SELF) <= 0)          /* one that doesn't play by itself leaves an SP-1 that does at it */
        for (k = 0; k < 4; k++)
            put_in(w, 0, self_cc[k], units_get(u, 0, self_cc[k]) < 0 ? 0 : units_get(u, 0, self_cc[k]), 1);
    if (!synth && was >= 64)
        for (k = 0; k < NVOICE; k++)      /* silent till it is played */
            put_in(w, 0, CC_ON + k, 0, 1);
}

void sounds_call(int u, const char *name)
{
    label[u].id = unit[u].id;
    label[u].patch = units_get(u, 0, CC_PATCH);
    strcpy(label[u].name, name);
}

int sounds_play(int i, int sel)
{
    int u, ok = 0;
    if (i < 0 || i >= nsound)
        return 0;
    for (u = 0; u < NU; u++) {
        Wait *w = &wait_[u];
        int k;
        if ((sel && sel != u + 1) || !units_here(u))
            continue;
        if (!read_sound(sound[i].name, u % sound[i].parts, w->s, &w->n) || !w->n)
            continue;
        for (k = 0; k < BANKS; k++)
            put_in(w, k, CC_FILTER, 0, 0);
        put_in(w, 0, CC_DETUNE, 44, 0);
        played(w, u);
        w->at = 0;
        sounds_call(u, sound[i].name);
        scenes_drop(u);
        ok = 1;
    }
    return ok;
}

static void new_name(char *out)
{
    static const char *const A[] = {"SLOW", "PALE", "DEEP", "WARM", "THIN", "LOW", "DIM", "WIDE", "SOFT", "RAW", "COLD", "LONG",
                                    "GREY", "FAR", "STILL", "DARK"},
                      *const B[] = {"TIDE", "GLASS", "REED", "SALT", "MOTH", "IRON", "FOG", "BELL", "WIRE", "MOSS", "TIN", "DUNE",
                                    "ASH", "PINE", "LAMP", "RAIN"};
    static unsigned r;
    int k;
    for (k = 0; k < 2000; k++) {
        r = r * 1103515245u + 12345u + (unsigned)nsound * 7919u;
        if (k < 1000)
            snprintf(out, NAMELEN, "%s %s", A[r >> 9 & 15], B[r >> 17 & 15]);
        else
            snprintf(out, NAMELEN, "SOUND %d", k - 999);
        if (find(out) < 0)
            return;
    }
}

int sounds_store(int i, int sel)
{
    char nm[NAMELEN], p[460], t[470];
    Set k[MAXSET];
    int u, j, n = sounds_keys(k), parts = 0, ok;
    FILE *f;
    for (u = 0; u < NU; u++)
        if ((!sel || sel == u + 1) && units_here(u))
            for (j = 0, parts++; j < n; j++)
                if ((units_get(u, k[j].bank, k[j].cc) < 0 && !units_newer(k[j].cc)) || sounds_busy(u) || !units_ready(u))
                    return -1;    /* (not all of it heard yet) */
    if (!parts || (i < 0 && nsound == MAXSOUND) || i >= nsound)
        return -1;
    if (i < 0)
        new_name(nm);
    else
        strcpy(nm, sound[i].name);
    path(p, sizeof p, nm);
    snprintf(t, sizeof t, "%s.new", p);
    if (!(f = fopen(t, "w")))
        return -1;
    fprintf(f, "quartet sound 1\n");
    for (u = 0; u < NU; u++) {
        if ((sel && sel != u + 1) || !units_here(u))
            continue;
        fprintf(f, "part\n");
        for (j = 0; j < n; j++)
            if (units_get(u, k[j].bank, k[j].cc) >= 0)
                fprintf(f, "%d %d %d\n", k[j].bank, k[j].cc, units_get(u, k[j].bank, k[j].cc));
    }
    ok = !fflush(f) && !fsync(fileno(f));
    ok &= !fclose(f);
    if (!ok || rename(t, p)) {
        unlink(t);
        return -1;
    }
    if (i < 0) {
        strcpy(sound[nsound].name, nm);
        sound[nsound++].parts = parts;
        qsort(sound, (size_t)nsound, sizeof sound[0], by_name);
        i = find(nm);
    }
    sound[i].parts = parts;
    for (u = 0; u < NU; u++)
        if ((!sel || sel == u + 1) && units_here(u))
            sounds_call(u, nm);
    return i;
}

/* the sounds it comes with, for playing: how each is played, and what of it isn't plain */
static const struct { const char *name; uint8_t how, set[11][2]; } START[] = {
    {"SUB BASS", PLAY_LEAD, {{CC_FOLD, 12}, {CC_CUTOFF, 70}, {CC_DRIVE, 40}, {CC_ATTACK, 3}, {CC_SUSTAIN, 90}, {CC_LEVEL, 118}}},
    {"FOLD BASS", PLAY_LEAD, {{CC_FOLD, 62}, {CC_CUTOFF, 62}, {CC_RESONANCE, 25}, {CC_SYMMETRY, 30}, {CC_DECAY, 80}, {CC_SUSTAIN, 65}, {CC_ATTACK, 0}, {CC_LEVEL, 122}}},
    {"ACID WIRE", PLAY_LEAD, {{CC_WAVE, 3}, {CC_CUTOFF, 52}, {CC_RESONANCE, 84}, {CC_DRIVE, 50}, {CC_DECAY, 80}, {CC_SUSTAIN, 45}, {CC_ATTACK, 0}, {CC_GLIDE, 36}, {CC_LEVEL, 112}}},
    {"BIG BASS", PLAY_UNISON, {{CC_WAVE, 2}, {CC_CUTOFF, 48}, {CC_RESONANCE, 20}, {CC_DECAY, 85}, {CC_SUSTAIN, 70}, {CC_ATTACK, 0}, {CC_DETUNE, 34}}},
    {"GLIDE LEAD", PLAY_LEAD, {{CC_WAVE, 3}, {CC_CUTOFF, 78}, {CC_RESONANCE, 45}, {CC_GLIDE, 42}, {CC_DRIFT, 25}, {CC_LEVEL, 118}}},
    {"FM LEAD", PLAY_LEAD, {{CC_FM, 58}, {CC_FEEDBACK, 50}, {CC_FOLD, 15}, {CC_CUTOFF, 95}, {CC_DRIFT, 25}, {CC_LEVEL, 118}}},
    {"HUGE SAW", PLAY_UNISON, {{CC_WAVE, 3}, {CC_CUTOFF, 92}, {CC_RESONANCE, 15}, {CC_DETUNE, 58}, {CC_DRIFT, 30}}},
    {"HOLLOW LEAD", PLAY_UNISON, {{CC_WAVE, 1}, {CC_FOLD, 30}, {CC_CUTOFF, 80}, {CC_RESONANCE, 50}, {CC_DETUNE, 25}, {CC_GLIDE, 36}}},
    {"BONGO", PLAY_PLUCK, {{CC_FOLD, 28}, {CC_FM, 34}, {CC_CUTOFF, 70}, {CC_DECAY, 62}, {CC_RELEASE, 62}, {CC_GATE, 90}, {CC_RATIO, 40}, {CC_LEVEL, 127}}},
    {"GLASS PLUCK", PLAY_PLUCK, {{CC_FM, 52}, {CC_CUTOFF, 100}, {CC_DECAY, 84}, {CC_RELEASE, 80}, {CC_RATIO, 104}, {CC_LEVEL, 127}}},
    {"REED KEYS", PLAY_KEYS, {{CC_FOLD, 38}, {CC_FM, 45}, {CC_SYMMETRY, 60}, {CC_CUTOFF, 82}, {CC_RESONANCE, 15}, {CC_LEVEL, 108}}},
    {"BELL KEYS", PLAY_PLUCK, {{CC_FM, 48}, {CC_FINE, 45}, {CC_CUTOFF, 115}, {CC_DECAY, 104}, {CC_RELEASE, 98}, {CC_RATIO, 120}, {CC_LEVEL, 112}}},
    {"SOFT ORGAN", PLAY_ORGAN, {{CC_WAVE, 1}, {CC_FOLD, 22}, {CC_CUTOFF, 85}, {CC_DRIFT, 30}, {CC_ATTACK, 25}, {CC_RELEASE, 50}}},
    {"WARM PAD", PLAY_PAD, {{CC_WAVE, 3}, {CC_CUTOFF, 58}, {CC_RESONANCE, 20}, {CC_DRIFT, 65}, {CC_SLOPES, 25}, {CC_LEVEL, 127}}},
    {"FOLD PAD", PLAY_PAD, {{CC_FOLD, 38}, {CC_FOLDMOVE, 55}, {CC_CUTOFF, 82}, {CC_DRIFT, 55}, {CC_SLOPES, 30}, {CC_PACE, 70}, {CC_LEVEL, 127}}},
    {"BRASS SWELL", PLAY_BRASS, {{CC_WAVE, 3}, {CC_CUTOFF, 55}, {CC_RESONANCE, 28}, {CC_DRIFT, 35}, {CC_DRIVE, 30}, {CC_LEVEL, 115}}},
};
static int plain(int how_, int bank, int cc)
{
    static const uint8_t PAN[NVOICE] = {53, 93, 19, 121};
    int i;
    if (bank)
        return cc == CC_WAVE || cc == CC_NOTE || cc == CC_FILTER ? 0 : 64;
    for (i = 0; i < NHOW; i++)
        if (how_cc[i] == cc)
            return how[how_].set[i];
    if (cc == CC_SELF || cc == CC_SCALE)
        return 0;
    if (cc == CC_RANGE || cc == CC_LENGTH)
        return cc == CC_RANGE ? 42 : 89;
    if (cc >= CC_LEVEL)
        return (cc - CC_LEVEL) % 4 == 0 ? 95 : (cc - CC_LEVEL) % 4 == 1 ? 24 : (cc - CC_LEVEL) % 4 == 2 ? 64 : PAN[(cc - CC_LEVEL) / 4];
    return cc == CC_CUTOFF ? 127 : cc == CC_GATE ? 64 : cc == CC_DETUNE || cc == CC_PACE ? 44 : cc == CC_DRIFT ? 15 : 0;
}
void sounds_starters(void)
{
    char p[460];
    Set k[MAXSET];
    const int n = sounds_keys(k);
    unsigned s;
    int j, i;
    for (s = 0; s < sizeof START / sizeof START[0]; s++) {
        FILE *f;
        path(p, sizeof p, START[s].name);
        if (nsound == MAXSOUND || find(START[s].name) >= 0 || !(f = fopen(p, "w")))
            continue;
        fprintf(f, "quartet sound 1\npart\n");
        for (j = 0; j < n; j++) {
            int v = plain(START[s].how, k[j].bank, k[j].cc);
            /* (LEVEL and RATIO are every voice's; a 0 at the end is no setting) */
            const int cc = k[j].cc >= CC_LEVEL && k[j].cc < CC_LENGTH ? CC_LEVEL + (k[j].cc - CC_LEVEL) % 4 : k[j].cc;
            for (i = 0; i < 11 && !k[j].bank; i++)
                if (START[s].set[i][0] == cc && cc)
                    v = START[s].set[i][1];
            if (cc != CC_ROOT)    /* (the root is the player's) */
                fprintf(f, "%d %d %d\n", k[j].bank, k[j].cc, v);
        }
        if (fclose(f)) {
            unlink(p);
            continue;
        }
        strcpy(sound[nsound].name, START[s].name);
        sound[nsound++].parts = 1;
    }
    qsort(sound, (size_t)nsound, sizeof sound[0], by_name);
}

int sounds_rename(int i, const char *to)
{
    char a[460], b[460], nm[NAMELEN], was[NAMELEN];
    int n = (int)strlen(to), u;
    while (n > 0 && to[n - 1] == ' ')
        n--;
    if (n >= NAMELEN || i < 0 || i >= nsound)
        return -1;
    memcpy(nm, to, (size_t)n);
    nm[n] = 0;
    if (!strcmp(nm, sound[i].name))
        return i;
    if (!good_name(nm) || find(nm) >= 0)
        return -1;
    path(a, sizeof a, sound[i].name);
    path(b, sizeof b, nm);
    if (rename(a, b))
        return -1;
    strcpy(was, sound[i].name);
    strcpy(sound[i].name, nm);
    for (u = 0; u < NU; u++)
        if (!strcmp(label[u].name, was))
            strcpy(label[u].name, nm);
    qsort(sound, (size_t)nsound, sizeof sound[0], by_name);
    return find(nm);
}

int sounds_delete(int i)
{
    char p[460];
    if (i < 0 || i >= nsound)
        return 0;
    path(p, sizeof p, sound[i].name);
    if (unlink(p))
        return 0;
    memmove(sound + i, sound + i + 1, (size_t)(--nsound - i) * sizeof sound[0]);
    return 1;
}

void sounds_tick(void)
{
    int u;
    for (u = 0; u < NU; u++) {
        int left = 24;            /* (a unit takes 128 in 10 ms; a hub shares) */
        if (!units_here(u))       /* (gone in the middle: it comes back as it is) */
            wait_[u].n = wait_[u].at = 0;
        while (left && units_ready(u) && wait_[u].at < wait_[u].n) {
            Set s = wait_[u].s[wait_[u].at++];
            if (units_get(u, s.bank, s.cc) == s.val)
                continue;
            units_set(u, s.bank, s.cc, s.val);
            left--;
        }
    }
}
void sounds_swap(int a, int b)
{
    Wait w = wait_[a];
    Label l = label[a];
    wait_[a] = wait_[b];
    wait_[b] = w;
    label[a] = label[b];
    label[b] = l;
}
int sounds_busy(int u) { return units_here(u) && wait_[u].at < wait_[u].n; }

const char *sounds_label(int u)
{
    int p = units_get(u, 0, CC_PATCH);
    if (p < 0)
        return "";
    if (label[u].id == unit[u].id && label[u].patch == p && label[u].name[0])
        return label[u].name;
    label[u].name[0] = 0;
    if (p >= 8) {
        static char s[NU][NAMELEN];
        const char *n = sounds_slot_label(u, p - 8);
        snprintf(s[u], sizeof s[u], "SLOT %u", (unsigned)(p - 7) % 10u);
        return n[0] ? n : s[u];
    }
    return patch_name[p];
}

/* what the Brick put in the SP-1s' slots: the SP-1 keeps the sound, not its name */
static int slot_at(uint32_t id, int slot)
{
    int i;
    for (i = 0; i < nslotname; i++)
        if (slotname[i].id == id && slotname[i].slot == slot)
            return i;
    return -1;
}
static void slot_name(uint32_t id, int slot, const char *name)
{
    int i = slot_at(id, slot);
    if (i < 0) {
        if (nslotname == NSLOTNAME)
            memmove(slotname, slotname + 1, (size_t)--nslotname * sizeof slotname[0]);
        i = nslotname++;
    }
    slotname[i].id = id;
    slotname[i].slot = slot;
    snprintf(slotname[i].name, NAMELEN, "%s", name);
}
void sounds_kept(int u, int slot)
{
    char n[NAMELEN];
    snprintf(n, sizeof n, "%s", sounds_label(u));
    slot_name(unit[u].id, slot, n);
}
const char *sounds_slot_label(int u, int slot)
{
    int i = slot_at(unit[u].id, slot);
    return i < 0 ? "" : slotname[i].name;
}
void sounds_slot_forget(int u, int slot)
{
    int s;
    for (s = 0; s < 4; s++)
        if (slot < 0 || s == slot)
            if (slot_at(unit[u].id, s) >= 0)
                slot_name(unit[u].id, s, "");
}
void sounds_slots_save(FILE *f)
{
    int i;
    for (i = 0; i < nslotname; i++)
        if (slotname[i].name[0])
            fprintf(f, "slot %08x %d %s\n", (unsigned)slotname[i].id, slotname[i].slot, slotname[i].name);
}
void sounds_slots_load(const char *rest)
{
    unsigned id;
    int slot, at = 0;
    char n[64];
    if (sscanf(rest, "%x %d %n", &id, &slot, &at) >= 2 && at && slot >= 0 && slot < 4) {
        snprintf(n, sizeof n, "%s", rest + at);
        n[strcspn(n, "\r\n")] = 0;
        if (good_name(n))
            slot_name(id, slot, n);
    }
}
