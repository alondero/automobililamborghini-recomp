/* gfx_frameq.h: the frame queue (included by gfx_soft.c). Triangle draws are recorded, each with the state
 * raster_tri reads (RastState), and drawn by both cores at once, each core its own rows.
 *
 * The rows are cut into strips of FQ_STRIP. A thread that owns a band of strips runs the whole queue over it, every
 * triangle clipped to its rows (tlRowLo / tlRowHi). A triangle's rows do not depend on each other (SplitJob's comment),
 * the draws of a band run in their order, and the bands are disjoint in colour, depth and the deferred backgrounds'
 * marks: every pixel is the one the draws made one after another give.
 *
 * The worker starts while the game thread still walks the display list: it owns a share at the bottom and follows the
 * queue as it grows. When something needs the picture (fq_drain, called by def_resolve_all: 2D, a phase switch, a
 * readback, the frame's end), the queue closes, and both threads take strips until none is left, the game thread from
 * the top and the worker from the bottom. sFqShare, the worker's first share, follows how the last frames ended.
 *
 * What a recorded draw points at must not change before the drain: texels (the arena only grows; texman_clear and
 * gfx_soft_blend_textures drain first), alpha_rows entries (alpha_rows drains before it replaces one) and shaders (made
 * once; the full table's last slot drains). Its texture's SoftTex is a copy.
 *
 * Deferred backgrounds (def_record) work a band at a time: a background marks its pixels, opaque draws clear marks, and
 * what is left is drawn before a blended draw reads it or at the band's end.
 *
 * Only one of the two pipelines holds draws at a time: a draw the queue refuses drains it first (fq_record), and a draw
 * it takes first resolves what def_record held. The detail grain (sGrain) is not in RastState: a change of it drains.
 *
 * LAMBO_FQREFUSE=<n> (tests): every n-th draw is refused, so the two pipelines take turns within a frame.
 * LAMBO_FRAMEQ=0: each draw at once, big batches shared (batch_raster), as before. */
#if defined(MIYOO)
#define FQ_STRIP 8
#define FQ_BATCHES 768
#define FQ_TRIS 4096
#define FQ_BANDS 34            /* the worker's bands: every strip of 240 rows, and its first share */
#define FQ_START_PX 1500       /* the worker is woken for at least this much recorded work (pixels, estimated) */

typedef struct {
    RastState st;
    SoftTex tex;
    const AlphaRows *arows;
    int tri0, ntris;
    int16_t y0, y1;            /* the rows its triangles can touch */
    uint8_t bg;                /* a deferred background's id (1..DEF_MAX), 0 for others */
} FqBatch;
typedef struct {
    int y0, y1, next;          /* its rows; the first batch not drawn on them yet */
    unsigned bg;               /* backgrounds marked in it: bit id - 1 */
} FqBand;
typedef struct {               /* a thread's side of a drain */
    SplitJob job;              /* tlSplit: alpha_rows' result and the skipped spans' counts */
    RastState rs;
    uint32_t px, mark_px, draw_px;
} FqThread;

static FqBatch sFq[FQ_BATCHES] SAVESTATE_EXCLUDE;
static SoftVtx sFqVtx[FQ_TRIS * 3] SAVESTATE_EXCLUDE;
static int16_t sFqRow[FQ_TRIS][2] SAVESTATE_EXCLUDE;   /* each triangle's rows [0], [1) */
static int sFqTris SAVESTATE_EXCLUDE, sFqBgs SAVESTATE_EXCLUDE, sFqWork SAVESTATE_EXCLUDE;
static int sFqBg[DEF_MAX] SAVESTATE_EXCLUDE;           /* a background id's batch */
static int sFqN SAVESTATE_EXCLUDE;                     /* batches recorded; released to the worker once whole */
static int sFqClosed SAVESTATE_EXCLUDE;
static unsigned sFqStrips SAVESTATE_EXCLUDE;           /* unclaimed strips [low half, high half) */
static bool sFqRunning SAVESTATE_EXCLUDE;              /* the worker follows this queue */
static int sFqShare SAVESTATE_EXCLUDE = 12, sFqExtra SAVESTATE_EXCLUDE;
static FqThread sFqMain SAVESTATE_EXCLUDE, sFqWorker SAVESTATE_EXCLUDE;
static int sFqOn SAVESTATE_EXCLUDE = -1;
static unsigned sFqRefuse SAVESTATE_EXCLUDE, sFqAsked SAVESTATE_EXCLUDE; /* LAMBO_FQREFUSE */
unsigned gfx_soft_fq_drains SAVESTATE_EXCLUDE, gfx_soft_fq_batches SAVESTATE_EXCLUDE; /* tests */

/* n strips from the top (or the bottom) as rows; false: none left */
static bool fq_claim(int n, bool top, int h, FqBand *band) {
    unsigned cur = __atomic_load_n(&sFqStrips, __ATOMIC_ACQUIRE), next;
    int lo, hi, a, b;
    do {
        lo = (int)(cur & 0xffffu); hi = (int)(cur >> 16);
        if (lo >= hi) return false;
        if (n > hi - lo) n = hi - lo;
        a = top ? lo : hi - n; b = a + n;
        next = top ? (unsigned)b | (unsigned)hi << 16 : (unsigned)lo | (unsigned)a << 16;
    } while (!__atomic_compare_exchange_n(&sFqStrips, &cur, next, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    band->y0 = a * FQ_STRIP;
    band->y1 = b * FQ_STRIP < h ? b * FQ_STRIP : h;
    band->next = 0; band->bg = 0;
    return true;
}
/* a batch's triangles on rows [y0, y1), with this thread's state */
static uint32_t fq_tris(FqThread *t, const FqBatch *q, int y0, int y1) {
    uint32_t px = 0;
    tlRowLo = y0; tlRowHi = y1;
    t->job.arows = q->arows;
    for (int i = q->tri0, e = q->tri0 + q->ntris; i < e; i++) {
        if (sFqRow[i][0] >= y1 || sFqRow[i][1] <= y0) continue;
        const SoftVtx *v = &sFqVtx[i * 3];
        const int n = raster_tri(&v[0], &v[1], &v[2], true);
        if (n > 0) px += (uint32_t)n;
        /* a long drain lets the audio thread run, as a long batch does (the game thread only) */
        if (t == &sFqMain && (sPollWork += (uint32_t)(n > 0 ? n : 0) + 64u) >= 8192u && hh_rsp_poll != NULL) {
            sPollWork = 0;
            hh_rsp_poll();
        }
    }
    return px;
}
/* what is still marked for background id in rows [y0, y1): def_raster's two passes, on this thread */
static void fq_bg_raster(FqThread *t, int id, int y0, int y1) {
    const FqBatch *q = &sFq[sFqBg[id - 1]];
    const int w = q->st.w;
    uint32_t *const fb = q->st.fb;
    const uint8_t bit = (uint8_t)(1u << (id - 1));
    bool clean = false, dirty = false;
    for (int y = y0; y < y1; y++) { if (sCovRow[y]) dirty = true; else clean = true; }
    t->rs = q->st;
    t->rs.def_id = (uint8_t)id;
    uint32_t px = 0;
    if (clean) { t->rs.def_op = DEF_OP_DIRECT; px += fq_tris(t, q, y0, y1); }
    if (dirty) { t->rs.def_op = DEF_OP_RESOLVE; t->rs.fb = sDefScratch; px += fq_tris(t, q, y0, y1); }
    t->px += px; t->draw_px += px;
    for (int y = y0; y < y1; y++) {
        if (!(sPendRow[y] & bit)) continue;
        if (sCovRow[y]) def_copy_marked(fb + y * w, sDefScratch + y * w, sPend + y * w, w, (uint8_t)id);
        sPendRow[y] &= (uint8_t)~bit;
    }
}
/* every background's marked pixels in rows [y0, y1), in runs of rows (def_resolve_rows) */
static void fq_bg_resolve(FqThread *t, const FqBand *band, int y0, int y1) {
    if (y0 < band->y0) y0 = band->y0;
    if (y1 > band->y1) y1 = band->y1;
    for (int id = 1; id <= DEF_MAX; id++) {
        if (!(band->bg & (1u << (id - 1)))) continue;
        const uint8_t bit = (uint8_t)(1u << (id - 1));
        const int w = sFq[sFqBg[id - 1]].st.w;
        int run = -1;
        for (int y = y0; y <= y1; y++) {
            bool need = false;
            if (y < y1 && (sPendRow[y] & bit)) {
                need = !sCovRow[y] || memchr(sPend + y * w, id, (size_t)w) != NULL;
                if (!need) sPendRow[y] &= (uint8_t)~bit;
            }
            if (need) { if (run < 0) run = y; }
            else if (run >= 0) { fq_bg_raster(t, id, run, y); run = -1; }
        }
    }
}
/* the band's batches up to n */
static void fq_band_run(FqThread *t, FqBand *band, int n) {
    for (; band->next < n; band->next++) {
        const FqBatch *q = &sFq[band->next];
        if (q->y0 >= band->y1 || q->y1 <= band->y0) continue;
        int op = DEF_OP_NONE;
        if (q->bg) { op = DEF_OP_MARK; band->bg |= 1u << (q->bg - 1); }
        else if (band->bg && !q->st.use_alpha) op = DEF_OP_COVER; /* opaque: writes every pixel of its rows */
        else if (band->bg) {                                      /* blended: reads the colour under it */
            for (int i = q->tri0; i < q->tri0 + q->ntris; i++) fq_bg_resolve(t, band, sFqRow[i][0], sFqRow[i][1]);
        }
        t->rs = q->st;
        t->rs.def_op = op; t->rs.def_id = q->bg;
        const uint32_t px = fq_tris(t, q, band->y0, band->y1);
        if (!q->bg) t->px += px;
    }
}
static void fq_band_finish(FqThread *t, FqBand *band) {
    if (!band->bg) return;
    fq_bg_resolve(t, band, band->y0, band->y1);
    memset(sCovRow + band->y0, 0, (size_t)(band->y1 - band->y0));
}
static void fq_thread_begin(FqThread *t) {
    memset(&t->job, 0, sizeof(t->job));
    t->px = t->mark_px = t->draw_px = 0;
    tlSplit = &t->job; tlRs = &t->rs; tlMarkPx = 0;
}
static void fq_thread_end(FqThread *t) {
    t->mark_px = tlMarkPx;
    tlSplit = NULL; tlRs = &sRsNow; tlRowLo = 0; tlRowHi = 0x7fffffff;
}
static void fq_follow(void *unused) {
    FqBand band[FQ_BANDS];
    int nb = 0;
    (void)unused;
    fq_thread_begin(&sFqWorker);
    const int h = sFq[0].st.h;
    if (fq_claim(sFqShare, false, h, &band[0])) nb = 1;
    for (;;) {
        const int closed = __atomic_load_n(&sFqClosed, __ATOMIC_ACQUIRE); /* read first: once closed, n is final */
        const int n = __atomic_load_n(&sFqN, __ATOMIC_ACQUIRE);
        bool ran = false;
        for (int i = 0; i < nb; i++) if (band[i].next < n) { fq_band_run(&sFqWorker, &band[i], n); ran = true; }
        if (!closed) { if (!ran) split_relax(); continue; }
        for (int i = 0; i < nb; i++) fq_band_finish(&sFqWorker, &band[i]);
        nb = 0;
        if (!fq_claim(1, false, h, &band[0])) break;
        nb = 1;
        sFqExtra++;
    }
    fq_thread_end(&sFqWorker);
}
/* every recorded draw into the target; the queue is empty after it (game thread) */
static void fq_drain(void) {
    if (sFqN == 0 || tlSplit) return;
    const int n = sFqN, h = sFq[0].st.h;
    FqBand band;
    fq_thread_begin(&sFqMain);
    if (!sFqRunning) {
        band.y0 = 0; band.y1 = h; band.next = 0; band.bg = 0;
        fq_band_run(&sFqMain, &band, n);
        fq_band_finish(&sFqMain, &band);
        fq_thread_end(&sFqMain);
    } else {
        __atomic_store_n(&sFqClosed, 1, __ATOMIC_RELEASE);
        for (;;) {
            const unsigned left = __atomic_load_n(&sFqStrips, __ATOMIC_ACQUIRE);
            const int k = ((int)(left >> 16) - (int)(left & 0xffffu)) / 3;
            if (!fq_claim(k > 1 ? k : 1, true, h, &band)) break;
            fq_band_run(&sFqMain, &band, n);
            fq_band_finish(&sFqMain, &band);
        }
        fq_thread_end(&sFqMain);
        const uint32_t t0 = port_time_us();
        miyoo_worker_wait();
        const uint32_t waited = port_time_us() - t0;
        gfx_soft_t_wait += waited;
        /* the share: more while the worker still took strips after the queue closed, less when it kept this thread
         * waiting without */
        if (sFqExtra > 1 && sFqShare < h / FQ_STRIP - 4) sFqShare++;
        else if (sFqExtra == 0 && waited > 300 && sFqShare > 2) sFqShare--;
        gfx_soft_spanskip_spans += sFqWorker.job.skip_spans; gfx_soft_spanskip_px += sFqWorker.job.skip_px;
        gfx_soft_split_wpx += sFqWorker.px;
        gfx_soft_span_px += sFqWorker.px;
        sDefMarkPx += sFqWorker.mark_px; sDefDrawPx += sFqWorker.draw_px;
        gfx_soft_defer_px += sFqWorker.draw_px;
        gfx_soft_batch_splits++;
    }
    gfx_soft_spanskip_spans += sFqMain.job.skip_spans; gfx_soft_spanskip_px += sFqMain.job.skip_px;
    gfx_soft_span_px += sFqMain.px;
    sDefMarkPx += sFqMain.mark_px; sDefDrawPx += sFqMain.draw_px;
    gfx_soft_defer_px += sFqMain.draw_px;
    gfx_soft_tris += (uint32_t)sFqTris;
    gfx_soft_fq_drains++; gfx_soft_fq_batches += (unsigned)n;
    sFqN = sFqTris = sFqBgs = sFqWork = sFqExtra = 0;
    sFqClosed = 0; sFqRunning = false;
}
/* Record a draw; false: not one for the queue (which is then empty) and the caller draws it now. The caller has the
 * target ready (target_ready). */
static bool fq_record(const SoftVtx *v, size_t ntris) {
    if (sFqOn < 0) { const char *e = getenv("LAMBO_FRAMEQ"); sFqOn = !(e && e[0] == '0');
                     e = getenv("LAMBO_FQREFUSE"); sFqRefuse = e ? (unsigned)atoi(e) : 0; }
    if (sFqRefuse && ++sFqAsked % sFqRefuse == 0) { fq_drain(); return false; }
    if (!sFqOn || !sUnified || sSkyPass || sPickX >= 0 || gfx_trace_frames > 0 || sGrain.id != 0 ||
        gfx_soft_census_on > 0 || !miyoo_worker_ready() || ntris == 0 || ntris > FQ_TRIS || (sH + FQ_STRIP - 1) / FQ_STRIP > FQ_BANDS - 1) {
        fq_drain();
        return false;
    }
    if (sDefN) def_resolve_all(); /* def_record's backgrounds, from a draw the queue refused: under this one, same marks */
    if (sFqN == FQ_BATCHES || sFqTris + (int)ntris > FQ_TRIS) fq_drain();
    const bool writes_depth = sDepthTest && sDepthMask;
    const bool textured = sCurShader && (sCurShader->cc.used_textures[0] || sCurShader->cc.used_textures[1]);
    SoftTex *const tex = &sTex[sBoundTex[0]];
    if (textured && !tex->valid) { fq_drain(); return false; } /* raster_tri reports it, on the game thread only */
    if (textured) tex_pad(tex);
    const AlphaRows *const arows = textured && tex->valid && sUseAlpha ? alpha_rows(sBoundTex[0], tex) : NULL; /* (may drain) */
    const bool bg = gfx_soft_defer && sPhase3D && !sUseAlpha && !sDepthTest && !sDepthMask && sDefRest == 0 && !gfx_soft_depth_written &&
                    sFqBgs < DEF_MAX && def_buffers();
    FqBatch *const q = &sFq[sFqN];
    rs_save(&q->st);
    q->tex = *tex;
    q->st.tex = &q->tex; q->st.tex_id = sBoundTex[0];
    q->st.fb = sFB; q->st.zb = sZB; q->st.w = sW; q->st.h = sH;
    q->st.def_op = DEF_OP_NONE; q->st.def_id = 0;
    q->arows = arows;
    q->tri0 = sFqTris; q->ntris = (int)ntris;
    memcpy(&sFqVtx[sFqTris * 3], v, ntris * 3 * sizeof(SoftVtx));
    int y0 = sH, y1 = 0;
    float work = 0.0f;
    for (size_t i = 0; i < ntris; i++) {
        const SoftVtx *a = &v[i * 3], *b = a + 1, *c = a + 2;
        const float lo = fmin3(a->y, b->y, c->y), hi = fmax3(a->y, b->y, c->y);
        int r0 = 0, r1 = sH;       /* (NaN: every row) */
        if (lo > 0.0f) r0 = lo < (float)sH ? (int)lo : sH;
        if (hi < (float)sH) r1 = hi > 0.0f ? iceilf(hi) : 0;
        sFqRow[sFqTris + (int)i][0] = (int16_t)r0; sFqRow[sFqTris + (int)i][1] = (int16_t)r1;
        if (r0 < y0) y0 = r0;
        if (r1 > y1) y1 = r1;
        if (!sFqRunning) {
            const float cr = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
            work += (cr < 0.0f ? -cr : cr) * 0.5f + 12.0f;
        }
    }
    q->y0 = (int16_t)y0; q->y1 = (int16_t)y1;
    q->bg = 0;
    if (bg) { sFqBg[sFqBgs] = sFqN; q->bg = (uint8_t)(++sFqBgs); }
    sFqTris += (int)ntris;
    tj_mark_batch(v, ntris); /* LAMBO_TJFILL */
    if (writes_depth) gfx_soft_depth_written = true;
    __atomic_store_n(&sFqN, sFqN + 1, __ATOMIC_RELEASE);
    if (!sFqRunning) {
        sFqWork += work < 65536.0f ? (int)work : 65536;
        if (sFqWork >= FQ_START_PX) {
            split_stop(); /* no poller holds the worker */
            __atomic_store_n(&sFqStrips, (unsigned)((sH + FQ_STRIP - 1) / FQ_STRIP) << 16, __ATOMIC_RELEASE);
            sFqRunning = true;
            miyoo_worker_run(fq_follow, NULL);
        }
    }
    return true;
}
#else
static void fq_drain(void) {}
static bool fq_record(const SoftVtx *v, size_t ntris) { (void)v; (void)ntris; return false; }
#endif
