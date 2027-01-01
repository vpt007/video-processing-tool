#define VE_WITH_LIBAV

#include "ve/ve.h"
#include "ve/ve_dsl.c"
#include "ve/ve_exec.c"
#include "ve/ve_ops.c"
#include "ve/ve_plan.c"
#include "vendor/subprocess.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef enum {
	EXP_OK = 0,
	EXP_ERR_CANCELED,
	EXP_ERR_INVALID_INPUT,
	EXP_ERR_DISK_FULL,
	EXP_ERR_PLAN,
	EXP_ERR_EXEC,
	EXP_ERR_RENAME,
	EXP_ERR_OOM,
	EXP_ERR_THREAD
} ExportErrCode;

typedef struct {
	char input[VE_PATH_MAX];
	char output[VE_PATH_MAX];
	VideoConfig cfg;
	float trim_start;
	float trim_end;
	float duration;
	int has_trim;
	int crop_enabled;
	int crop_x, crop_y, crop_w, crop_h;
	int scale_enabled, scale_w, scale_h, scale_keep_aspect;
	char thumbnail[VE_PATH_MAX];
	char subtitle[VE_PATH_MAX];
	char subtitle_lang[16];
	int remove_sub_enabled, remove_sub_index;
	int drop_audio_index[16];
	int n_drop_audio;
	/* Phase 4 encoding controls (empty/0 = defaults) */
	char format[16];
	char vcodec[32];
	char acodec[32];
	char preset[16];
	int  crf;
	int  video_bitrate_kbps;
	int  audio_bitrate_kbps;
	int  force_transcode;
} ExportRequest;

typedef struct {
	pthread_t thread;
	int running;
	atomic_int cancel;
	atomic_int done;
	_Atomic double fraction;
	_Atomic double start_time;
	_Atomic double elapsed;
	_Atomic double eta_rate;       /* smoothed progress/sec from post-warmup window */
	_Atomic double eta_speed_x;    /* real-time media speed multiplier (e.g. 2.7x) */
	_Atomic double eta_win_frac;
	_Atomic double eta_win_t;
	_Atomic double eta_total_dur;
	_Atomic int    eta_warmed;
	int rc;
	ExportErrCode code;
	char err[512];
	char hint[256];
	char output[VE_PATH_MAX];
	char temp_output[VE_PATH_MAX];
	ExportRequest req;
} ExportJob;

static ExportJob g_export = {0};
static ExportRequest g_last_req = {0};
static char g_last_input[VE_PATH_MAX] = {0};
static char g_last_outdir[VE_PATH_MAX] = {0};
static int g_has_last_req = 0;

static char g_ui_last_output[VE_PATH_MAX] = {0};
static char g_ui_last_err[512] = {0};
static char g_ui_last_hint[256] = {0};
static ExportErrCode g_ui_last_code = EXP_OK;

static double export_now_sec(void)
{
#ifdef _WIN32
	static LARGE_INTEGER freq = {0};
	if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
	LARGE_INTEGER cur;
	QueryPerformanceCounter(&cur);
	return (freq.QuadPart > 0) ? (double)cur.QuadPart / (double)freq.QuadPart : 0.0;
#else
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

static const char *export_code_hint(ExportErrCode code)
{
	switch (code) {
	case EXP_ERR_CANCELED:
		return "Temporary output was discarded cleanly.";
	case EXP_ERR_INVALID_INPUT:
		return "Make sure the source video still exists and is readable.";
	case EXP_ERR_DISK_FULL:
		return "Free up disk space or choose a different output folder.";
	case EXP_ERR_PLAN:
		return "Check trim, crop, and filter settings and try again.";
	case EXP_ERR_EXEC:
		return "Verify the file isn't corrupted and check vpt_log.txt for details.";
	case EXP_ERR_RENAME:
		return "Check write permissions and make sure the output file isn't open elsewhere.";
	case EXP_ERR_OOM:
		return "Close unused apps to free memory and retry.";
	case EXP_ERR_THREAD:
		return "Restart the application and try exporting again.";
	default:
		return "";
	}
}

static int export_progress(void *user, double frac, double cur, double total)
{
	ExportJob *j = (ExportJob *)user;
	(void)cur;
	if (total > 0.0)
		atomic_store(&j->eta_total_dur, total);
	if (frac < 0.0) frac = 0.0;
	if (frac > 1.0) frac = 1.0;

	double now = export_now_sec();
	double prev_f = atomic_load(&j->fraction);
	if (frac > prev_f)
		atomic_store(&j->fraction, frac);
	else
		frac = prev_f;

	double st = atomic_load(&j->start_time);
	double el = (st > 0.0) ? (now - st) : 0.0;
	if (st > 0.0)
		atomic_store(&j->elapsed, el);

	/* Ignore the initial encoder lookahead burst (first ~3s): measuring speed
	   during buffer fill makes ETA wildly optimistic and then climb upward.
	   Once warmed up, compute throughput over ~5s sliding windows (EMA). */
	if (!atomic_load(&j->eta_warmed)) {
		if (el >= 3.0) {
			atomic_store(&j->eta_win_frac, frac);
			atomic_store(&j->eta_win_t, now);
			atomic_store(&j->eta_warmed, 1);
		}
		return atomic_load(&j->cancel);
	}

	double wf = atomic_load(&j->eta_win_frac);
	double wt = atomic_load(&j->eta_win_t);
	double df = frac - wf;
	double dt = now - wt;
	if (dt >= 4.0 && df > 0.0) {
		double win_rate = df / dt;
		double ema = atomic_load(&j->eta_rate);
		if (ema <= 0.0)
			ema = win_rate;
		else
			ema = ema * 0.55 + win_rate * 0.45;
		atomic_store(&j->eta_rate, ema);
		if (total > 0.0)
			atomic_store(&j->eta_speed_x, ema * total);
		atomic_store(&j->eta_win_frac, frac);
		atomic_store(&j->eta_win_t, now);
	}
	return atomic_load(&j->cancel);
}

static bool export_push_op(VeScript *s, VeOpKind kind, const VeOp *src)
{
	if (s->n_ops >= s->cap_ops) {
		int nc = s->cap_ops ? s->cap_ops * 2 : 16;
		VeOp *np = (VeOp *)realloc(s->ops, (size_t)nc * sizeof(VeOp));
		if (!np) return false;
		s->ops = np;
		s->cap_ops = nc;
	}
	VeOp op = *src;
	op.kind = kind;
	op.line = s->n_ops + 1;
	s->ops[s->n_ops++] = op;
	return true;
}

/* Builds a structured VeScript directly from ExportRequest — avoids any text
   serialization, snprintf truncation, or quote/newline/comment injection. */
static bool export_build_script_struct(const ExportRequest *r, const char *out_path,
				       VeScript *s, char *err, int errlen)
{
	memset(s, 0, sizeof(*s));
	ve_copy(s->input, sizeof(s->input), r->input);
	ve_copy(s->output, sizeof(s->output), out_path);

	VeOp op;
	if (r->has_trim && r->duration > 0.0f) {
		float ts = r->trim_start;
		float te = r->trim_end;
		if (ts < 0.0f) ts = 0.0f;
		if (te <= ts) te = r->duration;
		if (ts > 0.0f || te < r->duration) {
			memset(&op, 0, sizeof(op));
			op.u.trim.start = ts;
			op.u.trim.end = te;
			if (!export_push_op(s, VE_TRIM, &op)) goto oom;
		}
	}

	if (r->crop_enabled && r->crop_w >= 2 && r->crop_h >= 2) {
		memset(&op, 0, sizeof(op));
		op.u.crop.w = r->crop_w & ~1;
		op.u.crop.h = r->crop_h & ~1;
		op.u.crop.x = r->crop_x < 0 ? 0 : r->crop_x;
		op.u.crop.y = r->crop_y < 0 ? 0 : r->crop_y;
		if (!export_push_op(s, VE_CROP, &op)) goto oom;
	}

	int rot = ((r->cfg.rotate % 360) + 360) % 360;
	if (rot != 0) {
		memset(&op, 0, sizeof(op));
		op.u.rotate.deg = (double)rot;
		op.u.rotate.ccw = false;
		if (!export_push_op(s, VE_ROTATE, &op)) goto oom;
	}

	if (r->cfg.flip_h) {
		memset(&op, 0, sizeof(op));
		op.u.flip.axis = 'h';
		if (!export_push_op(s, VE_FLIP, &op)) goto oom;
	}
	if (r->cfg.flip_v) {
		memset(&op, 0, sizeof(op));
		op.u.flip.axis = 'v';
		if (!export_push_op(s, VE_FLIP, &op)) goto oom;
	}

	if (r->scale_enabled && r->scale_w >= 2) {
		memset(&op, 0, sizeof(op));
		op.u.scale.w = r->scale_w & ~1;
		op.u.scale.h = r->scale_keep_aspect ? -1 : (r->scale_h >= 2 ? (r->scale_h & ~1) : -1);
		if (!export_push_op(s, VE_SCALE, &op)) goto oom;
	}

	if (r->cfg.aspect_ratio.x > 0.0f && r->cfg.aspect_ratio.y > 0.0f) {
		memset(&op, 0, sizeof(op));
		op.u.aspect.num = (int)r->cfg.aspect_ratio.x;
		op.u.aspect.den = (int)r->cfg.aspect_ratio.y;
		if (!export_push_op(s, VE_ASPECT, &op)) goto oom;
	}

	if (r->remove_sub_enabled) {
		memset(&op, 0, sizeof(op));
		op.u.remove_sub.index = r->remove_sub_index;
		if (!export_push_op(s, VE_REMOVE_SUBTITLE, &op)) goto oom;
	}
	for (int i = 0; i < r->n_drop_audio && i < 16; i++) {
		memset(&op, 0, sizeof(op));
		op.u.remove_audio.index = r->drop_audio_index[i];
		if (!export_push_op(s, VE_REMOVE_AUDIO, &op)) goto oom;
	}
	if (r->subtitle[0]) {
		memset(&op, 0, sizeof(op));
		ve_copy(op.u.subtitle.path, sizeof(op.u.subtitle.path), r->subtitle);
		ve_copy(op.u.subtitle.lang, sizeof(op.u.subtitle.lang),
			r->subtitle_lang[0] ? r->subtitle_lang : "und");
		if (!export_push_op(s, VE_ADD_SUBTITLE, &op)) goto oom;
	}
	if (r->thumbnail[0]) {
		memset(&op, 0, sizeof(op));
		ve_copy(op.u.thumbnail.path, sizeof(op.u.thumbnail.path), r->thumbnail);
		if (!export_push_op(s, VE_ADD_THUMBNAIL, &op)) goto oom;
	}

	if (r->cfg.mute) {
		memset(&op, 0, sizeof(op));
		if (!export_push_op(s, VE_MUTE, &op)) goto oom;
	} else {
		if (r->cfg.scale_volume != 0) {
			float v = 1.0f + (float)r->cfg.scale_volume / 100.0f;
			if (v < 0.0f) v = 0.0f;
			memset(&op, 0, sizeof(op));
			op.u.volume.factor = (double)v;
			if (!export_push_op(s, VE_VOLUME, &op)) goto oom;
		}
		if (r->cfg.sterio_to_mono) {
			memset(&op, 0, sizeof(op));
			if (!export_push_op(s, VE_MONO, &op)) goto oom;
		}
	}

	return true;

oom:
	ve_script_free(s);
	snprintf(err, (size_t)errlen, "Out of memory while building export plan.");
	return false;
}

/* Unified output filename builder — properly handles os_path_ext() including
   the leading dot and auto-suffixes "(1)", "(2)", ... to avoid overwriting. */
static void export_build_output_path(const char *input_path, const char *output_dir,
				     char *dst, int cap, int *out_renamed)
{
	if (out_renamed) *out_renamed = 0;
	if (!dst || cap <= 0) return;
	dst[0] = '\0';
	if (!input_path || !input_path[0]) return;

	const char *base = os_path_basename(input_path);
	if (!base) base = input_path;
	const char *ext = os_path_ext(base); /* includes leading '.' or "" */
	size_t stem_len = (ext && ext[0]) ? (size_t)(ext - base) : strlen(base);

	char stem[OS_PATHMAX];
	if (stem_len >= sizeof(stem) - 64)
		stem_len = sizeof(stem) - 64;
	memcpy(stem, base, stem_len);
	stem[stem_len] = '\0';

	char folder[OS_PATHMAX];
	if (output_dir && output_dir[0])
		ve_copy(folder, sizeof(folder), output_dir);
	else
		os_path_dirname(folder, sizeof(folder), input_path);

	const char *ext_str = (ext && ext[0]) ? ext : ".mp4";
	char fname[OS_PATHMAX];
	snprintf(fname, sizeof(fname), "%s_Processed%s", stem, ext_str);
	os_path_join(dst, cap, folder, fname);

	if (os_exists(dst)) {
		if (out_renamed) *out_renamed = 1;
		for (int idx = 1; idx < 1000; idx++) {
			char cand[OS_PATHMAX];
			snprintf(fname, sizeof(fname), "%s_Processed (%d)%s", stem, idx, ext_str);
			os_path_join(cand, sizeof(cand), folder, fname);
			if (!os_exists(cand)) {
				ve_copy(dst, (unsigned long)cap, cand);
				break;
			}
		}
	}
}

/* Public helper for UI filename preview */
void export_preview_output_path(const char *input_path, const char *output_dir,
				char *dst, int cap, int *out_auto_numbered)
{
	export_build_output_path(input_path, output_dir, dst, cap, out_auto_numbered);
}

static void *export_worker(void *arg)
{
	ExportJob *j = (ExportJob *)arg;
	VeScript s;
	memset(&s, 0, sizeof(s));
	VePlan *p = (VePlan *)calloc(1, sizeof(VePlan));
	if (!p) {
		j->code = EXP_ERR_OOM;
		snprintf(j->err, sizeof(j->err), "Out of memory allocating export plan.");
		ve_copy(j->hint, sizeof(j->hint), export_code_hint(j->code));
		j->rc = -1;
		atomic_store(&j->done, 1);
		return NULL;
	}
	if (!export_build_script_struct(&j->req, j->temp_output, &s, j->err, (int)sizeof(j->err))) {
		free(p);
		j->code = EXP_ERR_OOM;
		ve_copy(j->hint, sizeof(j->hint), export_code_hint(j->code));
		j->rc = -1;
		atomic_store(&j->done, 1);
		return NULL;
	}
	if (!ve_plan(&s, p, j->err, (int)sizeof(j->err))) {
		j->code = EXP_ERR_PLAN;
		ve_copy(j->hint, sizeof(j->hint), export_code_hint(j->code));
		j->rc = -1;
		ve_script_free(&s);
		free(p);
		atomic_store(&j->done, 1);
		return NULL;
	}

	/* Apply Phase 4 encoding options directly onto the VePlan */
	if (j->req.format[0])
		ve_copy(p->format, sizeof(p->format), j->req.format);
	if (j->req.vcodec[0])
		ve_copy(p->vcodec, sizeof(p->vcodec), j->req.vcodec);
	if (j->req.acodec[0])
		ve_copy(p->acodec, sizeof(p->acodec), j->req.acodec);
	if (j->req.preset[0])
		ve_copy(p->preset, sizeof(p->preset), j->req.preset);
	p->crf = j->req.crf;
	p->video_bitrate_kbps = j->req.video_bitrate_kbps;
	p->audio_bitrate_kbps = j->req.audio_bitrate_kbps;
	if (j->req.force_transcode) {
		p->force_transcode = true;
		p->lossless = false;
		if (p->video == VE_COPY) p->video = VE_TRANSCODE;
		if (p->audio == VE_COPY && !p->drop_all_audio) p->audio = VE_TRANSCODE;
	}

	j->rc = ve_execute(p, export_progress, j, j->err, (int)sizeof(j->err));
	ve_script_free(&s);
	free(p);

	if (j->rc == VE_ECANCELED || atomic_load(&j->cancel)) {
		remove(j->temp_output);
		j->rc = VE_ECANCELED;
		j->code = EXP_ERR_CANCELED;
		ve_copy(j->err, sizeof(j->err), "Export was cancelled.");
		ve_copy(j->hint, sizeof(j->hint), export_code_hint(j->code));
	} else if (j->rc != 0) {
		remove(j->temp_output);
		j->code = EXP_ERR_EXEC;
		ve_copy(j->hint, sizeof(j->hint), export_code_hint(j->code));
	} else {
		if (os_atomic_rename(j->temp_output, j->output) != 0) {
			remove(j->temp_output);
			j->rc = -1;
			j->code = EXP_ERR_RENAME;
			snprintf(j->err, sizeof(j->err),
				 "Finished encoding but could not move output to:\n%s", j->output);
			ve_copy(j->hint, sizeof(j->hint), export_code_hint(j->code));
		} else {
			j->code = EXP_OK;
			j->hint[0] = '\0';
			atomic_store(&j->fraction, 1.0);
		}
	}
	double st = atomic_load(&j->start_time);
	if (st > 0.0)
		atomic_store(&j->elapsed, export_now_sec() - st);
	atomic_store(&j->done, 1);
	return NULL;
}

void export_start(const char *input_path, const char *output_dir,
		  const ExportRequest *src)
{
	if (!input_path || !input_path[0] || !src) return;
	if (g_export.running && !atomic_load(&g_export.done))
		return;
	if (g_export.running) {
		pthread_join(g_export.thread, NULL);
		g_export.running = 0;
	}

	g_last_req = *src;
	ve_copy(g_last_input, sizeof(g_last_input), input_path);
	ve_copy(g_last_outdir, sizeof(g_last_outdir), output_dir ? output_dir : "");
	g_has_last_req = 1;

	memset(&g_export, 0, sizeof(g_export));
	g_export.req = *src;
	ve_copy(g_export.req.input, sizeof(g_export.req.input), input_path);

	if (!os_exists(input_path)) {
		g_ui_last_code = EXP_ERR_INVALID_INPUT;
		ve_copy(g_ui_last_err, sizeof(g_ui_last_err), "Input file could not be found.");
		ve_copy(g_ui_last_hint, sizeof(g_ui_last_hint), export_code_hint(g_ui_last_code));
		error_title = "Export failed";
		error_message = g_ui_last_err;
		return;
	}

	int renamed = 0;
	export_build_output_path(input_path, output_dir, g_export.output,
				 (int)sizeof(g_export.output), &renamed);
	ve_copy(g_export.req.output, sizeof(g_export.req.output), g_export.output);

	/* Pre-export disk space check (require at least max(50% of input, 16 MB)) */
	char target_dir[OS_PATHMAX];
	os_path_dirname(target_dir, sizeof(target_dir), g_export.output);
	long long free_b = os_free_disk_bytes(target_dir);
	long long in_b = os_filesize(input_path);
	long long min_need = 16LL * 1024LL * 1024LL;
	if (in_b > 0 && in_b / 2 > min_need)
		min_need = in_b / 2;
	if (free_b >= 0 && free_b < min_need) {
		char fbuf[32], nbuf[32];
		os_human_size(free_b, fbuf, sizeof(fbuf));
		os_human_size(min_need, nbuf, sizeof(nbuf));
		g_ui_last_code = EXP_ERR_DISK_FULL;
		snprintf(g_ui_last_err, sizeof(g_ui_last_err),
			 "Not enough disk space in output folder (free: %s, estimated need: %s).",
			 fbuf, nbuf);
		ve_copy(g_ui_last_hint, sizeof(g_ui_last_hint), export_code_hint(g_ui_last_code));
		error_title = "Insufficient disk space";
		error_message = g_ui_last_err;
		return;
	}

	/* Atomic temp output path preserving container extension so FFmpeg picks
	   the exact right muxer: e.g. video_Processed.mp4 -> video_Processed.part.mp4 */
	const char *ext = os_path_ext(g_export.output);
	if (ext && ext[0]) {
		size_t base_len = (size_t)(ext - g_export.output);
		if (base_len + 6 + strlen(ext) < sizeof(g_export.temp_output)) {
			memcpy(g_export.temp_output, g_export.output, base_len);
			snprintf(g_export.temp_output + base_len,
				 sizeof(g_export.temp_output) - base_len,
				 ".part%s", ext);
		} else {
			snprintf(g_export.temp_output, sizeof(g_export.temp_output),
				 "%s", g_export.output);
		}
	} else {
		snprintf(g_export.temp_output, sizeof(g_export.temp_output),
			 "%s.part", g_export.output);
	}

	atomic_store(&g_export.cancel, 0);
	atomic_store(&g_export.done, 0);
	atomic_store(&g_export.fraction, 0.0);
	atomic_store(&g_export.start_time, export_now_sec());
	atomic_store(&g_export.elapsed, 0.0);
	atomic_store(&g_export.eta_rate, 0.0);
	atomic_store(&g_export.eta_speed_x, 0.0);
	atomic_store(&g_export.eta_win_frac, 0.0);
	atomic_store(&g_export.eta_win_t, 0.0);
	atomic_store(&g_export.eta_total_dur, 0.0);
	atomic_store(&g_export.eta_warmed, 0);
	g_export.rc = 0;
	g_export.code = EXP_OK;
	g_export.running = 1;
	error_title = NULL;
	error_message = NULL;

	if (pthread_create(&g_export.thread, NULL, export_worker, &g_export) != 0) {
		g_export.running = 0;
		g_ui_last_code = EXP_ERR_THREAD;
		ve_copy(g_ui_last_err, sizeof(g_ui_last_err), "Failed to start export worker thread.");
		ve_copy(g_ui_last_hint, sizeof(g_ui_last_hint), export_code_hint(g_ui_last_code));
		error_title = "Export failed";
		error_message = g_ui_last_err;
	}
}

int export_active(void)
{
	return g_export.running && !atomic_load(&g_export.done);
}

void export_retry_last(void)
{
	if (g_has_last_req)
		export_start(g_last_input, g_last_outdir, &g_last_req);
}

int export_can_retry(void)
{
	return g_has_last_req && !export_active();
}

double export_fraction(void)
{
	double f = atomic_load(&g_export.fraction);
	if (f < 0.0) return 0.0;
	if (f > 1.0) return 1.0;
	return f;
}

double export_elapsed_sec(void)
{
	double el = atomic_load(&g_export.elapsed);
	if (export_active()) {
		double st = atomic_load(&g_export.start_time);
		if (st > 0.0) el = export_now_sec() - st;
	}
	return el < 0.0 ? 0.0 : el;
}

double export_eta_sec(void)
{
	double f = export_fraction();
	if (f >= 1.0) return 0.0;
	double rate = atomic_load(&g_export.eta_rate);
	if (rate <= 1e-8) {
		/* Before the first post-warmup 4s window completes, also allow an
		   early live reading once we have moved past the warmup anchor. */
		if (!atomic_load(&g_export.eta_warmed)) return -1.0;
		double dt = export_now_sec() - atomic_load(&g_export.eta_win_t);
		double df = f - atomic_load(&g_export.eta_win_frac);
		if (dt < 2.0 || df < 0.0005) return -1.0;
		rate = df / dt;
	}
	double rem = (1.0 - f) / rate;
	return (rem < 0.0) ? 0.0 : rem;
}

double export_speed_x(void)
{
	double sp = atomic_load(&g_export.eta_speed_x);
	return (sp > 0.0) ? sp : 0.0;
}

const char *export_last_output(void) { return g_ui_last_output; }
const char *export_active_output(void) { return export_active() ? g_export.output : g_ui_last_output; }
const char *export_last_hint(void) { return g_ui_last_hint; }
ExportErrCode export_last_code(void) { return g_ui_last_code; }

void export_request_cancel(void) { atomic_store(&g_export.cancel, 1); }

void export_shutdown(void)
{
	if (g_export.running) {
		atomic_store(&g_export.cancel, 1);
		pthread_join(g_export.thread, NULL);
		g_export.running = 0;
		if (g_export.temp_output[0] && g_export.rc != 0)
			remove(g_export.temp_output);
	}
}

static int export_has_encoder(const char *name)
{
	return avcodec_find_encoder_by_name(name) != NULL;
}

static void export_probe_encoders(char *out, size_t cap)
{
	const char *cands[] = {
		"libx264", "libx265", "libvpx-vp9",
		"h264_nvenc", "hevc_nvenc", "h264_qsv", "h264_amf",
		NULL
	};
	size_t n = 0;
	out[0] = '\0';
	for (int i = 0; cands[i]; i++) {
		if (export_has_encoder(cands[i])) {
			int w = snprintf(out + n, cap - n, "%s%s", n ? ", " : "", cands[i]);
			if (w < 0 || (size_t)w >= cap - n) break;
			n += (size_t)w;
		}
	}
	if (!out[0]) snprintf(out, cap, "none detected");
}

static int export_analyze_media(const char *path, char *report, size_t cap)
{
	if (!path || !path[0] || !report || cap == 0) return -1;
	AVFormatContext *fmt = NULL;
	int rc = avformat_open_input(&fmt, path, NULL, NULL);
	if (rc < 0) {
		char eb[128] = {0};
		av_strerror(rc, eb, sizeof(eb));
		snprintf(report, cap,
			 "FAILED to open container:\n%s\n\n"
			 "Likely cause: missing moov atom, truncated header, or unreadable file.",
			 eb);
		return -1;
	}
	int info_rc = avformat_find_stream_info(fmt, NULL);
	size_t n = 0;
	n += (size_t)snprintf(report + n, cap - n,
			      "Container: %s\nStreams: %u\nDuration: %.2f s\nBitrate: %lld kbps\n",
			      fmt->iformat ? fmt->iformat->long_name : "unknown",
			      fmt->nb_streams,
			      fmt->duration > 0 ? (double)fmt->duration / AV_TIME_BASE : 0.0,
			      (long long)(fmt->bit_rate / 1000));
	if (info_rc < 0 && n < cap) {
		char eb[128] = {0};
		av_strerror(info_rc, eb, sizeof(eb));
		n += (size_t)snprintf(report + n, cap - n, "\nStream warning: %s\n", eb);
	}
	for (unsigned i = 0; i < fmt->nb_streams && n + 80 < cap; i++) {
		AVStream *st = fmt->streams[i];
		const char *type = av_get_media_type_string(st->codecpar->codec_type);
		const char *cname = avcodec_get_name(st->codecpar->codec_id);
		if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
			n += (size_t)snprintf(report + n, cap - n,
					      "  #%u [%s] %s  %dx%d\n",
					      i, type ? type : "?", cname,
					      st->codecpar->width, st->codecpar->height);
		} else if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
			n += (size_t)snprintf(report + n, cap - n,
					      "  #%u [%s] %s  %d Hz\n",
					      i, type ? type : "?", cname,
					      st->codecpar->sample_rate);
		} else {
			n += (size_t)snprintf(report + n, cap - n,
					      "  #%u [%s] %s\n",
					      i, type ? type : "?", cname);
		}
	}
	avformat_close_input(&fmt);
	return 0;
}

typedef struct {
	pthread_t thread;
	int running;
	atomic_int done;
	int rc;
	char input[OS_PATHMAX];
	char sample[OS_PATHMAX];
	char out_dir[OS_PATHMAX];
	char out_path[OS_PATHMAX];
	char report[2048];
} RepairJob;

static RepairJob g_repair = {0};

static void *repair_worker(void *arg)
{
	RepairJob *j = (RepairJob *)arg;
	(void)j->sample; /* Reserved for future deep atom-grafting repair */

	int renamed = 0;
	export_build_output_path(j->input, j->out_dir, j->out_path, (int)sizeof(j->out_path), &renamed);

	/* Prefer bundled ffmpeg.exe (next to exe, ../deps, or deps), fallback to PATH */
	char ff_bin[OS_PATHMAX];
	ve_copy(ff_bin, sizeof(ff_bin), "ffmpeg");
#ifdef _WIN32
	char exe_dir[OS_PATHMAX] = {0};
	if (GetModuleFileNameA(NULL, exe_dir, (DWORD)sizeof(exe_dir)) > 0) {
		char *sl = strrchr(exe_dir, '\\');
		if (sl) *sl = '\0';
		char cand[OS_PATHMAX];
		snprintf(cand, sizeof(cand), "%s\\ffmpeg.exe", exe_dir);
		if (os_exists(cand)) {
			ve_copy(ff_bin, sizeof(ff_bin), cand);
		} else {
			snprintf(cand, sizeof(cand), "%s\\..\\deps\\ffmpeg\\bin\\ffmpeg.exe", exe_dir);
			if (os_exists(cand))
				ve_copy(ff_bin, sizeof(ff_bin), cand);
		}
	}
#endif
	if (strcmp(ff_bin, "ffmpeg") == 0) {
		if (os_exists("..\\deps\\ffmpeg\\bin\\ffmpeg.exe"))
			ve_copy(ff_bin, sizeof(ff_bin), "..\\deps\\ffmpeg\\bin\\ffmpeg.exe");
		else if (os_exists("deps\\ffmpeg\\bin\\ffmpeg.exe"))
			ve_copy(ff_bin, sizeof(ff_bin), "deps\\ffmpeg\\bin\\ffmpeg.exe");
	}

	const char *cmd[] = {
		ff_bin, "-y",
		"-err_detect", "ignore_err",
		"-fflags", "+genpts+igndts",
		"-i", j->input,
		"-c", "copy",
		"-movflags", "+faststart",
		j->out_path,
		NULL
	};
	struct subprocess_s proc;
	if (subprocess_create(cmd, subprocess_option_search_user_path | subprocess_option_no_window, &proc) != 0) {
		snprintf(j->report, sizeof(j->report),
			 "Failed to launch FFmpeg repair process (%s).", ff_bin);
		j->rc = -1;
		atomic_store(&j->done, 1);
		return NULL;
	}
	int exit_code = -1;
	subprocess_join(&proc, &exit_code);
	subprocess_destroy(&proc);
	if (exit_code == 0 && os_exists(j->out_path)) {
		snprintf(j->report, sizeof(j->report),
			 "Repair remux completed!\nSaved to:\n%s", j->out_path);
		j->rc = 0;
	} else {
		snprintf(j->report, sizeof(j->report),
			 "Repair remux exited with code %d.\n"
			 "The file may be too damaged for stream-copy recovery.",
			 exit_code);
		j->rc = -1;
	}
	atomic_store(&j->done, 1);
	return NULL;
}

static int export_repair_active(void)
{
	return g_repair.running && !atomic_load(&g_repair.done);
}

static int export_repair_start(const char *input_path, const char *sample_path,
			       const char *out_dir, char *out_report, size_t cap)
{
	if (export_repair_active()) {
		snprintf(out_report, cap, "A repair job is already running...");
		return -1;
	}
	if (!input_path || !input_path[0] || !os_exists(input_path)) {
		snprintf(out_report, cap, "Select an existing corrupted input file first.");
		return -1;
	}
	memset(&g_repair, 0, sizeof(g_repair));
	ve_copy(g_repair.input, sizeof(g_repair.input), input_path);
	if (sample_path) ve_copy(g_repair.sample, sizeof(g_repair.sample), sample_path);
	if (out_dir) ve_copy(g_repair.out_dir, sizeof(g_repair.out_dir), out_dir);
	atomic_store(&g_repair.done, 0);
	g_repair.running = 1;
	if (pthread_create(&g_repair.thread, NULL, repair_worker, &g_repair) != 0) {
		g_repair.running = 0;
		snprintf(out_report, cap, "Failed to start repair worker thread.");
		return -1;
	}
	snprintf(out_report, cap, "Repairing video in the background...");
	return 0;
}

static int export_repair_poll(char *out_report, size_t cap, int *out_rc)
{
	if (!g_repair.running || !atomic_load(&g_repair.done))
		return 0;
	pthread_join(g_repair.thread, NULL);
	g_repair.running = 0;
	if (g_repair.rc == 0 && g_repair.out_path[0])
		ve_copy(g_ui_last_output, sizeof(g_ui_last_output), g_repair.out_path);
	if (out_report && cap > 0)
		ve_copy(out_report, cap, g_repair.report);
	if (out_rc)
		*out_rc = g_repair.rc;
	return 1;
}

static void export_repair_shutdown(void)
{
	if (g_repair.running) {
		pthread_join(g_repair.thread, NULL);
		g_repair.running = 0;
	}
}

void export_poll(void)
{
	if (!g_export.running || !atomic_load(&g_export.done))
		return;
	pthread_join(g_export.thread, NULL);
	g_export.running = 0;
	g_ui_last_code = g_export.code;
	ve_copy(g_ui_last_output, sizeof(g_ui_last_output), g_export.output);
	ve_copy(g_ui_last_err, sizeof(g_ui_last_err), g_export.err);
	ve_copy(g_ui_last_hint, sizeof(g_ui_last_hint), g_export.hint);

	if (g_export.rc == 0) {
		log_info(&logger, "Export complete: %s", g_export.output);
		snprintf(g_ui_last_err, sizeof(g_ui_last_err), "Saved to:\n%s", g_export.output);
		error_title = "Export complete";
		error_message = g_ui_last_err;
	} else if (g_export.rc == VE_ECANCELED) {
		log_info(&logger, "Export cancelled");
		error_title = "Export cancelled";
		error_message = g_ui_last_err;
	} else {
		log_error(&logger, "Export failed (code %d): %s", (int)g_export.code, g_export.err);
		error_title = "Export failed";
		error_message = g_ui_last_err;
	}
}

#include "ve_queue.h"
