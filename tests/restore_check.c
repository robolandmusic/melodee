/* SPDX-License-Identifier: GPL-3.0-only
 * Part of a fork of Melodee: free software under the GNU General Public License, version 3 only (see LICENSE). */
/* Restores a real editor backup into the simulated flash of backup_test.c, as the web editor does (fm1backup.js
 * restoreBackup), and reports what the firmware then holds. Built twice, from stock v1.6.1 and from this fork, with
 * the same tables: the two reports show whether the fork loads a backup as stock does, but for the retired drum kits.
 * A backup is private: the program runs on its owner's PC, and CI tries it on --demo's made-up one only.
 *
 *   restore_check OBJECTS OUT           restore, then report the current state, every saved project and user preset
 *   restore_check OBJECTS OUT audio N   play N (0 the current state, 1..32 a saved project) for 12 s, drums muted
 *   restore_check --demo OBJECTS        a made-up backup: OBJECTS from this build's own LIST / GET
 *
 * OBJECTS: "MBK1", the number of objects, then for each its id, size, CRC-32 (u32, little endian) and bytes: the
 * backup's JSON without its base64. OUT: a folder for each state's image (its full project record), to look into a
 * difference. In the report, lines with "=" must be the same in both builds; lines with "-" are for information.
 * Before an image, a DRUM track of a retired kit gets the values the fork gives it (eng_drum.c drum_to_sid), and every
 * DRUM track preset 0 (the fork has two presets, not six), so that the images differ only where something else does.
 * A DRUM track on the SID kit already keeps its own values: those must be the same.
 *
 * Build it with tests/restore_check.sh: the host build of project.c mirrors four project slots (never the firmware:
 * FM1_IRQ_TARGET), and writing slots 5..32 past them would wipe this program's own data. The script gives its copies
 * of both sources room for 32. What the backup holds is counted before anything is restored, and compared after. */
#define BACKUP_TEST_NO_MAIN
#include "backup_test.c"

#define RC_MAGIC 0x314B424Du                      /* "MBK1" */
#define RC_MAX 57u
#define RC_SECONDS 12u
static struct { uint32_t id, size, crc; uint8_t *data; } obj_in[RC_MAX];
static uint32_t obj_n;

static uint32_t rd32(FILE *f)
{
    uint8_t b[4] = {0, 0, 0, 0};
    if (fread(b, 1, 4, f) != 4u) return 0xFFFFFFFFu;
    return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
static void wr32(FILE *f, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    fwrite(b, 1, 4, f);
}
static int read_objects(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f || rd32(f) != RC_MAGIC) return 1;
    obj_n = rd32(f);
    if (obj_n < 2u || obj_n > RC_MAX) return 1;
    for (uint32_t i = 0; i < obj_n; i++) {
        obj_in[i].id = rd32(f); obj_in[i].size = rd32(f); obj_in[i].crc = rd32(f);
        if (obj_in[i].id > 127u || obj_in[i].size > ED_BK_MAX) return 1;
        obj_in[i].data = malloc(obj_in[i].size + 1u);
        if (!obj_in[i].data || fread(obj_in[i].data, 1, obj_in[i].size, f) != obj_in[i].size) return 1;
        if (st_crc32(obj_in[i].data, obj_in[i].size) != obj_in[i].crc) return 1;
    }
    fclose(f);
    return obj_in[0].id != 0u || obj_in[1].id != 1u;   /* (the editor's order: the current state, the settings, ..) */
}

/* what was read: its objects with data, the projects among them, a CRC of all of it. main keeps the first on its stack,
 * away from the data a stray write would reach */
typedef struct { uint32_t objects, projects, crc; } contents_t;
static contents_t contents(void)
{
    contents_t c = {0, 0, 0xFFFFFFFFu};
    for (uint32_t i = 0; i < obj_n; i++) {
        uint32_t h[3] = {obj_in[i].id, obj_in[i].size, obj_in[i].crc};
        c.crc = st_crc32_update(c.crc, h, sizeof h);
        c.crc = st_crc32_update(c.crc, obj_in[i].data, obj_in[i].size);
        if (obj_in[i].size) {
            c.objects++;
            c.projects += obj_in[i].id > 1u && ed_bk_project(obj_in[i].id);
        }
    }
    return c;
}
static int intact(contents_t want)
{
    contents_t now = contents();
    return now.objects == want.objects && now.projects == want.projects && now.crc == want.crc;
}

/* object id as GET sends it (a saved project's flash sectors are not next to each other): its length, or -1 */
static int object_bytes(uint32_t id, uint8_t *out)
{
    uint32_t len;
    const uint8_t *p = ed_bk_object(id, &len);
    if (!p || len > ED_BK_MAX)
        return -1;
    if (st_obj_ok(ed_bk_source_obj))
        return st_read_range(ed_bk_source_obj, ed_bk_source_copy, 0, out, len) ? -1 : (int)len;
    memcpy(out, p, len);
    return (int)len;
}

/* every object as the editor puts it: each one's size first, then the objects, the settings and the current state last.
 * say: report each. *done: the objects with data that are stored as they were; returns the failures */
static int restore(int say, uint32_t *done)
{
    static uint8_t now[ED_BK_MAX];
    int bad = 0;
    *done = 0;
    reset();
    up_boot();
    for (uint32_t i = 0; i < obj_n; i++)
        if (obj_in[i].size) {
            uint32_t rc = put_begin(obj_in[i].id, obj_in[i].size, obj_in[i].crc);
            put_end(obj_in[i].id, 3);
            if (rc) {
                if (say) printf("= object %u refused before anything is written: rc %u\n", obj_in[i].id, rc);
                bad++;
            }
        }
    for (uint32_t k = 0; k < obj_n; k++) {
        uint32_t i = k + 2u < obj_n ? k + 2u : k + 2u == obj_n ? 1u : 0u, rc;
        const char *back = "-";
        int same = 1;
        rc = put_all(obj_in[i].id, obj_in[i].data, obj_in[i].size, obj_in[i].crc);
        if (obj_in[i].id > 1u) {                      /* what is stored now, as a new backup would have it */
            int len = object_bytes(obj_in[i].id, now);
            same = len == (int)obj_in[i].size && !memcmp(now, obj_in[i].data, (uint32_t)len);
            back = same ? "unchanged" : "CHANGED";
        }
        if (say && (obj_in[i].size || rc))
            printf("= object %u, %u bytes: rc %u, stored %s\n", obj_in[i].id, obj_in[i].size, rc, back);
        bad += rc || !same;
        *done += obj_in[i].size && !rc && same;
    }
    if (say) {
        persist_t ps;
        memset(&ps, 0, sizeof ps);
        settings_export(&ps);
        printf("- settings record %08x, template %s\n", st_crc32(&ps, sizeof ps), template_used() ? "yes" : "no");
    }
    return bad;
}

static void drums_to_sid(void)
{
    for (uint32_t k = 0; k < NTRK; k++)
        if (trk[k].eng_req == ENGI_DRUM) {
            trk[k].preset = 0;
            if (trk[k].p[P_E0] != 6) {
                trk[k].p[P_E0] = 6; trk[k].p[P_E2] = 80; trk[k].p[P_E6] = 0; trk[k].p[P_E7] = 0;
            }
        }
}

/* the state as it is: its tracks, then its full project record with the drums as above; 0 ok */
static int report(const char *out, const char *label)
{
    static union { uint32_t align; uint8_t raw[BANK_STORE_SIZE]; } img;
    char path[512];
    FILE *f;
    for (uint32_t k = 0; k < NTRK; k++) {
        const track_t *t = &trk[k];
        if (t->eng_req == ENGI_DRUM)
            printf("- %s track %u: DRUM preset %u KIT %d\n", label, k + 1u, t->preset, t->p[P_E0]);
        if (t->p[P_CHRD] == 10 || t->p[P_CHRD] == 11)
            printf("- %s track %u: CHRD AUTO (%d)\n", label, k + 1u, t->p[P_CHRD]);
    }
    for (uint32_t r = 0; r < CHAIN_ROWS && r < chain_config.count; r++)
        if (chain_config.row[r].repeat > 1u)
            printf("- %s song section %u: repeat %u\n", label, r + 1u, chain_config.row[r].repeat);
    drums_to_sid();
    for (uint32_t k = 0; k < NTRK; k++)
        printf("= %s track %u: engine %u, preset %u, values %08x\n", label, k + 1u, trk[k].eng_req, trk[k].preset,
               st_crc32(trk[k].p, sizeof trk[k].p));
    project_capture(&proj_scratch);
    if (!bank_pack(img.raw, &proj_scratch, 1)) {
        printf("= %s: record CANNOT be packed\n", label);
        return 1;
    }
    printf("= %s: globals %08x, whole record %08x\n", label, st_crc32(song.g, sizeof song.g),
           st_crc32(img.raw, sizeof img.raw));
    snprintf(path, sizeof path, "%s/%s.bin", out, label);
    if ((f = fopen(path, "wb"))) {
        fwrite(img.raw, 1, sizeof img.raw, f);
        fclose(f);
    }
    return 0;
}

static int saved(uint32_t slot)
{
    for (uint32_t i = 0; i < obj_n; i++)
        if (obj_in[i].id > 1u && ed_bk_project(obj_in[i].id) && ed_bk_slot(obj_in[i].id) == slot)
            return obj_in[i].size != 0u;
    return 0;
}
/* a saved project as after power-on, from flash alone; 0 ok */
static int cold_load(uint32_t slot)
{
    pattern_init();
    memset(&motion, 0, sizeof motion);
    memset(proj_meta, 0, sizeof proj_meta);
    memset(proj_slot, 0, sizeof proj_slot);
    proj_cur = PROJ_NO_SLOT;
    proj_fetch(slot);
    project_load(slot);
    return proj_cur != slot;
}

/* every user preset on track 1; returns the failures */
static int presets(void)
{
    static union { uint32_t align; uint8_t raw[BANK_STORE_SIZE]; } img;
    int bad = 0;
    uint32_t n = 0;
    for (uint32_t k = 0; k < UP_SLOTS; k++) {
        if (!up_used(k))
            continue;
        n++;
        if (up_load_to(k, 0)) {
            printf("= user preset %u: NOT loaded\n", k + 1u);
            bad++;
            continue;
        }
        if (trk[0].eng_req == ENGI_DRUM)
            printf("- user preset %u: DRUM KIT %d\n", k + 1u, trk[0].p[P_E0]);
        drums_to_sid();
        project_capture(&proj_scratch);
        if (bank_pack(img.raw, &proj_scratch, 1))
            printf("= user preset %u: engine %u, record %08x\n", k + 1u, trk[0].eng_req, st_crc32(img.raw, sizeof img.raw));
        else {
            printf("= user preset %u: engine %u, record CANNOT be packed\n", k + 1u, trk[0].eng_req);
            bad++;
        }
    }
    printf("= %u user presets\n", n);
    return bad;
}

/* state n (0 the current one, else project n) played in pattern mode with every DRUM track muted. A process of its
 * own, so that nothing is left from another state (phases, noise, dither) */
static int play(uint32_t n)
{
    static int32_t o[2 * CTL];
    uint32_t hash = 0, peak = 0;
    if (n && (!saved(n - 1u) || cold_load(n - 1u))) {
        printf("= audio %u: NOT loaded\n", n);
        return 1;
    }
    for (uint32_t b = 0; b < RC_SECONDS * FS / CTL; b++) {
        for (uint32_t k = 0; k < NTRK; k++)
            if (trk[k].eng_req == ENGI_DRUM || trk[k].engine == ENGI_DRUM)
                trk[k].p[P_MUTE] = 1;                 /* (a pattern's own sound can be a DRUM sound too) */
        if (b == 64u)
            transport_req = 1;
        mix_block(o, CTL);
        hash = st_crc32_update(hash, o, sizeof o);
        for (uint32_t j = 0; j < 2u * CTL; j++)
            peak = (uint32_t)abs(o[j]) > peak ? (uint32_t)abs(o[j]) : peak;
    }
    printf("= audio %u, %u s without the drums: %08x (peak %u, %s)\n", n, (uint32_t)RC_SECONDS, hash, peak,
           song.playing ? "playing" : "NOT playing");
    return 0;
}

/* a made-up backup of stock: project 1 with a drum pattern on the 808 and its DRUM sound as user preset 1, project 2 on
 * the SID kit (stock's preset 2) with a TONE of its own */
static int demo_failed(const char *what, uint32_t id)
{
    printf("demo: %s (%u)\n", what, id);
    return 1;
}
static int demo(const char *path)
{
    static uint8_t listed[RC_MAX * 11u], now[ED_BK_MAX];
    FILE *f = fopen(path, "wb");
    if (!f) return demo_failed("cannot write the file", 0);
    reset();
    up_boot();
    host_preset(&trk[0], ENGI_PROPHET, 3);
    host_preset(&trk[1], ENGI_FM6, 4);
    host_preset(&trk[2], ENGI_CZ, 5);
    for (uint32_t i = 0; i < 16u; i += 4u) {
        for (uint32_t k = 0; k < 3u; k++)
            trk[k].step[i + k] = (step_t){{(uint8_t)(48u + 7u * k + i)}, 1, ST_NOTE, 0, 100, 0, 0};
        trk[3].step[i].hit = 1;
    }
    host_preset(&trk[3], ENGI_DRUM, 2);
    trk[3].p[P_E2] = 33;
    if (trk[3].p[P_E0] != 6) return demo_failed("preset 2 is not on the SID kit", (uint32_t)trk[3].p[P_E0]);
    if (project_save_as(1, "DEMO SID")) return demo_failed("project 2 is not saved", 0);
    host_preset(&trk[3], ENGI_DRUM, 0);
    if (trk[3].p[P_E0] != 4)                          /* (stock alone: its preset 0 is the 808) */
        return demo_failed("preset 0 is not on the 808: not stock", (uint32_t)trk[3].p[P_E0]);
    song.sel = 3;
    if (up_store(0, "DEMO DRUM")) return demo_failed("the user preset is not saved", 0);
    if (project_save_as(0, "DEMO")) return demo_failed("project 1 is not saved", 0);
    call(ED_BACKUP_LIST, 0, 0);
    if (rep[1] || rep[2] != ED_BK_N) return demo_failed("LIST failed", rep[1]);
    memcpy(listed, rep + 3, ED_BK_N * 11u);
    wr32(f, RC_MAGIC);
    wr32(f, ED_BK_N);
    for (uint32_t i = 0; i < ED_BK_N; i++) {
        const uint8_t *e = listed + i * 11u;
        uint32_t len = ed_bk_r32(e + 1), crc = ed_bk_r32(e + 6);
        if (object_bytes(e[0], now) != (int)len) return demo_failed("an object cannot be read", e[0]);
        if (st_crc32(now, len) != crc) return demo_failed("an object's CRC is not its listed one", e[0]);
        wr32(f, e[0]);
        wr32(f, len);
        wr32(f, crc);
        fwrite(now, 1, len, f);
    }
    return fclose(f) != 0;
}

int main(int argc, char **argv)
{
    int bad;
    if (argc == 3 && !strcmp(argv[1], "--demo")) {
        bad = demo(argv[2]);
        printf("demo backup %s\n", bad ? "FAILED" : "written");
        return bad;
    }
    if ((argc != 3 && argc != 5) || (argc == 5 && strcmp(argv[3], "audio"))) {
        printf("restore_check OBJECTS OUT [audio N] | restore_check --demo OBJECTS\n");
        return 2;
    }
    if (read_objects(argv[1])) {
        printf("cannot read %s, or an object's size or CRC is wrong\n", argv[1]);
        return 2;
    }
    const contents_t want = contents();
    uint32_t done = 0, loaded = 0;
    if (argc == 5) {
        uint32_t n = (uint32_t)atoi(argv[4]);
        if (n > PROJ_SLOTS || restore(0, &done) || done != want.objects || !intact(want)) {
            printf("= audio %u: the backup was NOT restored\n", n);
            return 1;
        }
        bad = play(n);
        if (!intact(want)) {
            printf("= audio %u: the backup in memory is DAMAGED\n", n);
            return 1;
        }
        return bad;
    }
    bad = restore(1, &done);
    bad += report(argv[2], "current");
    bad += presets();
    for (uint32_t s = 0; s < PROJ_SLOTS; s++)
        if (saved(s)) {
            char label[16];
            snprintf(label, sizeof label, "project%u", s + 1u);
            if (cold_load(s)) {
                printf("= %s: NOT loaded\n", label);
                bad++;
            } else {
                loaded++;
                bad += report(argv[2], label);
            }
        }
    bad += done != want.objects || loaded != want.projects || !want.objects || !intact(want);
    printf("= restore check: %u of %u objects restored, %u of %u projects loaded, the backup in memory %s: %s\n", done,
           want.objects, loaded, want.projects, intact(want) ? "intact" : "DAMAGED", bad ? "FAILED" : "ok");
    return bad != 0;
}
