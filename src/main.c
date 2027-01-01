#include <math.h>
#include <float.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"
#include "cimgui_impl.h"
#define GLAD_GL_IMPLEMENTATION
#include "gl.h"
#include <GLFW/glfw3.h>


#if defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <windows.h>
#include <dwmapi.h>
#endif

#define _CRT_SECURE_NO_WARNINGS
#define STB_IMAGE_IMPLEMENTATION
#include "vendor/stb_image.h"

#include "vendor/tinyfiledialogs.c"


#include "logger.h"
#include "vp_engine.c"
#include "config.h"
#include "icon_moon.h"
#include "icon_font.h"
#include "os.c"
#include "app_paths.h"
#include "ui/ui_theme.h"
#include "ui/ui_prefs.h"
#include "ui/ui_keybinds.h"
#include "vp_thumb.c"
#include "thumb_strip.c"

static UIPrefs g_prefs;
static bool g_confirm_remove_popup = false;
static bool g_export_trigger = false;
static float g_trim_start = 0.0f;
static float g_trim_end = 0.0f;

static void open_video_dialog(void);
static void render_remove_video_popup(void);
static void render_modal_open(void);
static void undo_push_state(void);
static void undo_step(void);
static void redo_step(void);
static bool undo_can(void);
static bool redo_can(void);
static void format_mmss(double sec, char *out, size_t cap);

const char *export_last_output(void);
const char *export_active_output(void);
const char *export_last_hint(void);
double export_speed_x(void);
int export_can_retry(void);
void export_retry_last(void);

#define JRGB(R,G,B) (ImVec4){(float)R/255,(float)G/255,(float)B/255,1.0f}
#ifdef IMGUI_HAS_IMSTR
#define igBegin igBegin_Str
#define igSliderFloat igSliderFloat_Str
#define igCheckbox igCheckbox_Str
#define igColorEdit3 igColorEdit3_Str
#define igButton igButton_Str
#endif
#define igGetIO igGetIO_Nil
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define ARR_LEN(x) (sizeof((x)) / sizeof((x)[0]))
#define IM_COL32(R, G, B, A)                                                   \
	(((ImU32)(A) << 24) | ((ImU32)(B) << 16) | ((ImU32)(G) << 8) |         \
	 ((ImU32)(R)))

#define JH_BUFFER_MAX (1 << 10)
typedef struct {
	VPEngine *eng;
	char ui_vf[JH_BUFFER_MAX];
	char ui_af[JH_BUFFER_MAX];
	int ui_seek_active;
	float ui_seek_val;
	float ui_seek_last_sent;
	double ui_last_seek_t;
} VPWidget;

void drop_callback(GLFWwindow *window, int count, const char **paths);
void reset_edit_state(void);

VPWidget *vp = NULL;
GLFWwindow *window;
ImFont *icon_font;
ImFont *icon_font_big;

static inline float icon_fit_px(ImVec2 btn_size)
{
	float h = btn_size.y * 0.66f;
	float w = btn_size.x * 0.72f;
	float px = h < w ? h : w;
	if (px < 18.0f) px = 18.0f;
	return px;
}

/* Actual on-screen rectangle of the video image inside the preview box, in
   screen coordinates. Written by vp_render every frame; consumed by the crop
   overlay so it can sit exactly over the image. When crop is active the frame
   is drawn rotated in screen space: img_min/max is then the UN-rotated source
   rect (centred in the box) and g_preview_angle is the rotation the overlay
   must apply so its handles track the rotated image. g_preview_box_* is the
   full preview box, used to clip the overlay. */
ImVec2 g_preview_img_min = {0, 0};
ImVec2 g_preview_img_max = {0, 0};
ImVec2 g_preview_box_min = {0, 0};
ImVec2 g_preview_box_max = {0, 0};
float  g_preview_angle   = 0.0f;
int    g_preview_has_img = 0;

#define tool_tip_size 16
#define small_icon_size 55
#define big_icon_size 105
#define BIN_FOLDER "bin"
#define THUMBNAIL_SIZE 400
#define tooltip(x)                                                             \
	do {                                                                   \
		if (igIsItemHovered(ImGuiHoveredFlags_DelayShort)) {           \
			igSetTooltip("%s", (x));                               \
		}                                                              \
	} while (0)


/* Video Player  widget */


typedef struct {
	ImVec2 aspect_ratio;
	ImVec2 scale;
	int rotate;
	int scale_volume;
	bool flip_h;
	bool flip_v;
	bool mute;
	bool sterio_to_mono;
	char vf[JH_BUFFER_MAX];
	char af[JH_BUFFER_MAX];
} VideoConfig;

/* Defined further down with the rest of the edit state, but vp_render (above
   them) needs them for the in-preview crop overlay. */
extern VideoConfig video_config;
extern int crop_enabled;

VPWidget *vp_create(const char *path, float scale)
{
	VPWidget *vp = calloc(1, sizeof(*vp));
	if (!vp)
		return NULL;
	vp->eng = vp_engine_create(path,0.3);
	if (!vp->eng) {
		free(vp);
		return NULL;
	}
	return vp;
}
void vp_destroy(VPWidget *vp)
{
	if (!vp)
		return;
	vp_engine_destroy(vp->eng);
	free(vp);
}
void vp_set_scale(VPWidget *vp, float scale)
{
	vp_engine_set_scale(vp->eng, scale);
}
void vp_set_vf(VPWidget *vp, const char *vf) { vp_engine_set_vf(vp->eng, vf); }
void vp_set_af(VPWidget *vp, const char *af) { vp_engine_set_af(vp->eng, af); }
void vp_set_video_track(VPWidget *vp, int idx)
{
	vp_engine_set_video_track(vp->eng, idx);
}
void vp_set_audio_track(VPWidget *vp, int idx)
{
	vp_engine_set_audio_track(vp->eng, idx);
}
int vp_get_video_tracks(VPWidget *vp, VPStreamInfo *out, int max)
{
	return vp_engine_video_tracks(vp->eng, out, max);
}
int vp_get_audio_tracks(VPWidget *vp, VPStreamInfo *out, int max)
{
	return vp_engine_audio_tracks(vp->eng, out, max);
}
unsigned int vp_get_texture(VPWidget *vp, int *w, int *h)
{
	return vp_engine_texture(vp->eng, w, h);
}

char current_video_path[OS_PATHMAX]         = {0};
void vp_render(VPWidget *ctx, float w, float h)
{
	if(!ctx){
		g_preview_has_img = 0;
		ImVec2 p0 = igGetCursorScreenPos();
		ImDrawList *dl_empty = igGetWindowDrawList();
		ImDrawList_AddRectFilled(dl_empty, p0, (ImVec2){p0.x + w, p0.y + h},
					 g_theme.tl_header_bg, 8.0f, 0);
		ImDrawList_AddRect(dl_empty, p0, (ImVec2){p0.x + w, p0.y + h},
				   g_theme.border_col, 8.0f, 1.5f, 0);
		const char *headline = "Choose a video to start editing";
		const char *subline  = "Drop a video here, or use Open Video below";
		ImVec2 hs = igCalcTextSize(headline, NULL, false, -1.0f);
		ImVec2 ss = igCalcTextSize(subline, NULL, false, -1.0f);
		float cy = p0.y + h * 0.5f - 36.0f;
		igSetCursorScreenPos((ImVec2){p0.x + (w - hs.x) * 0.5f, cy});
		igTextUnformatted(headline, NULL);
		igSetCursorScreenPos((ImVec2){p0.x + (w - ss.x) * 0.5f, cy + 26.0f});
		igTextColored(g_theme.text_muted, "%s", subline);
		const char *open_lbl = i_folder_open "  Open Video (Ctrl+O)";
		ImVec2 osz = igCalcTextSize(open_lbl, NULL, false, -1.0f);
		float bw = osz.x + 52.0f;
		if (bw < 240.0f) bw = 240.0f;
		float bh = osz.y + 18.0f;
		igSetCursorScreenPos((ImVec2){p0.x + (w - bw) * 0.5f, cy + 56.0f});
		igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.accent);
		igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.accent_hover);
		if (igButton(open_lbl, (ImVec2){bw, bh}))
			open_video_dialog();
		igPopStyleColor(2);
		igSetCursorScreenPos(p0);
		igDummy((ImVec2){w, h});
		return;
	}
	VPEngine *e = ctx->eng;
	igPushID_Ptr(ctx);
	vp_engine_update(e);
	int texture_width = 0, texture_height = 0;
	unsigned int tex =
	    vp_engine_texture(e, &texture_width, &texture_height);
	float box_w = w;
	float box_h = h;
	if (box_h < 1)
		box_h = 1;
	ImVec2_c box_origin = igGetCursorScreenPos();
	ImDrawList *dl = igGetWindowDrawList();
	g_preview_box_min = (ImVec2){box_origin.x, box_origin.y};
	g_preview_box_max = (ImVec2){box_origin.x + box_w, box_origin.y + box_h};
	if (tex && texture_width > 0 && texture_height > 0) {
		float tex_aspect_ratio =
		    (float)texture_width / (float)texture_height;
		float display_width = box_w,
		      display_height = display_width / tex_aspect_ratio;
		if (display_height > box_h) {
			display_height = box_h;
			display_width = display_height * tex_aspect_ratio;
		}
		float ox = (box_w - display_width) * 0.5f;
		float oy = (box_h - display_height) * 0.5f;
		ImVec2 p0 = {box_origin.x + ox, box_origin.y + oy};
		ImVec2 p1 = {p0.x + display_width, p0.y + display_height};
		ImTextureRef tex_ref = {0};
		tex_ref._TexID = (ImTextureID)(uintptr_t)tex;
		ImDrawList_AddImage(dl, tex_ref, p0, p1, (ImVec2){0, 0},
				    (ImVec2){1, 1}, 0xFFFFFFFF);
		g_preview_img_min = p0;
		g_preview_img_max = p1;
		g_preview_has_img = 1;
	} else {
		g_preview_has_img = 0;
	}
	ImVec2 border_p0 = {box_origin.x, box_origin.y};
	ImVec2 border_p1 = {box_origin.x + box_w, box_origin.y + box_h};
	ImDrawList_AddRect(dl, border_p0, border_p1, 0xFF888888, 0.0f, 1.0f, 0);
	igSetNextItemAllowOverlap();
	if (igInvisibleButton("##video_surface", (ImVec2_c){box_w, box_h}, 0) && !crop_enabled)
		vp_engine_toggle(e);
	if (igIsItemHovered(0) && !crop_enabled)
		igSetMouseCursor(ImGuiMouseCursor_Hand);


	double cur = vp_engine_position(e);
	double dur_d = vp_engine_duration(e);
	float dur = (float)(dur_d > 0.0 ? dur_d : 1.0);

	float sval = vp->ui_seek_active ? vp->ui_seek_val : (float)cur;

	/* ── Sleek Modern Player Transport Bar ── */
	bool is_pl = vp_engine_is_playing(e);
	ImVec2 pb_sz = {38.0f, 34.0f};
	igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){0.0f, 0.0f});
	igPushStyleVar_Float(ImGuiStyleVar_FrameRounding, 8.0f);
	igPushStyleColor_Vec4(ImGuiCol_Button, is_pl ? g_theme.accent : ui_rgba(52, 58, 70, 1.0f));
	igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.accent_hover);
	if (igButton(is_pl ? i_pause "##vp" : i_play3 "##vp", pb_sz)) {
		if (is_pl) vp_engine_pause(e);
		else       vp_engine_play(e);
	}
	igPopStyleColor(2);
	igPopStyleVar(2);

	char cur_s[24], dur_s[24];
	format_mmss(sval, cur_s, sizeof(cur_s));
	format_mmss(dur, dur_s, sizeof(dur_s));
	float time_w = igCalcTextSize("0:00:00", NULL, false, -1.0f).x + 6.0f;
	float gap_pb = 10.0f;
	float rail_w = w - pb_sz.x - gap_pb * 3.0f - time_w * 2.0f;
	if (rail_w < 80.0f) rail_w = 80.0f;

	igSameLine(0.0f, gap_pb);
	ImVec2 t_pos = igGetCursorScreenPos();
	igSetCursorScreenPos((ImVec2){t_pos.x, t_pos.y + (pb_sz.y - igGetTextLineHeight()) * 0.5f});
	igTextUnformatted(cur_s, NULL);
	igSetCursorScreenPos((ImVec2){t_pos.x + time_w + gap_pb, t_pos.y});

	/* Custom slim scrubber with blue progress fill & crisp circular knob */
	ImVec2 sp0 = igGetCursorScreenPos();
	float sh = pb_sz.y;
	igInvisibleButton("##seek_rail", (ImVec2){rail_w, sh}, 0);
	bool rail_hovered = igIsItemHovered(0);
	bool rail_active  = igIsItemActive();
	ImVec2 mouse = igGetMousePos();
	float mx_frac = (mouse.x - sp0.x) / rail_w;
	if (mx_frac < 0.0f) mx_frac = 0.0f;
	if (mx_frac > 1.0f) mx_frac = 1.0f;

	if (rail_active) {
		if (!vp->ui_seek_active) {
			vp->ui_seek_active = 1;
			vp_engine_scrub_begin(e);
			vp_engine_pause(e);
			vp->ui_seek_last_sent = -1.0f;
			vp->ui_last_seek_t = -1.0;
		}
		vp->ui_seek_val = mx_frac * dur;
		sval = vp->ui_seek_val;
	}
	if (vp->ui_seek_active) {
		double now = glfwGetTime();
		if (vp->ui_seek_val != vp->ui_seek_last_sent &&
		    (vp->ui_last_seek_t < 0.0 ||
		     now - vp->ui_last_seek_t >= 0.04)) {
			vp_engine_seek(e, vp->ui_seek_val, false);
			vp->ui_seek_last_sent = vp->ui_seek_val;
			vp->ui_last_seek_t = now;
		}
	}
	if (vp->ui_seek_active && !rail_active) { /* drag/click released */
		vp->ui_seek_active = 0;
		vp_engine_scrub_end(e);
		vp_engine_seek(e, vp->ui_seek_val, false);
		vp_engine_play(e);
	}

	float frac = (dur > 0.0f) ? (sval / dur) : 0.0f;
	if (frac < 0.0f) frac = 0.0f;
	if (frac > 1.0f) frac = 1.0f;
	float cy = sp0.y + sh * 0.5f;
	float rh = (rail_hovered || rail_active) ? 4.0f : 3.0f;
	float kx = sp0.x + frac * rail_w;
	float kr = rail_active ? 8.0f : (rail_hovered ? 7.5f : 6.0f);

	ImDrawList_AddRectFilled(dl, (ImVec2){sp0.x, cy - rh}, (ImVec2){sp0.x + rail_w, cy + rh},
				 IM_COL32(58, 64, 78, 255), rh, 0);
	if (kx > sp0.x + 1.0f)
		ImDrawList_AddRectFilled(dl, (ImVec2){sp0.x, cy - rh}, (ImVec2){kx, cy + rh},
					 IM_COL32(66, 138, 245, 255), rh, 0);
	if (rail_hovered && !rail_active) {
		ImDrawList_AddLine(dl, (ImVec2){sp0.x + mx_frac * rail_w, cy - rh - 3.0f},
				   (ImVec2){sp0.x + mx_frac * rail_w, cy + rh + 3.0f},
				   IM_COL32(255, 255, 255, 110), 1.0f);
		char hbuf[24];
		format_mmss(mx_frac * dur, hbuf, sizeof(hbuf));
		igSetTooltip("%s", hbuf);
		igSetMouseCursor(ImGuiMouseCursor_Hand);
	}
	ImDrawList_AddCircleFilled(dl, (ImVec2){kx, cy}, kr, IM_COL32(66, 138, 245, 255), 16);
	ImDrawList_AddCircle(dl, (ImVec2){kx, cy}, kr, IM_COL32(255, 255, 255, 220), 16, 1.5f);

	igSetCursorScreenPos((ImVec2){sp0.x + rail_w + gap_pb, t_pos.y + (pb_sz.y - igGetTextLineHeight()) * 0.5f});
	igTextColored(g_theme.text_muted, "%s", dur_s);
	igSetCursorScreenPos((ImVec2){box_origin.x, t_pos.y + pb_sz.y + igGetStyle()->ItemSpacing.y});


	igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.danger);
	igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.danger_hover);
	if (igButton(i_fire " Remove Video", (ImVec2){0, 0})) {
		g_confirm_remove_popup = true;
	}
	igPopStyleColor(2);
	igSameLine(0.0f, 12.0f);
	const char *vname = os_path_basename(current_video_path);
	const char *vdisp = vname ? vname : current_video_path;
	ImVec2 vn_pos = igGetCursorScreenPos();
	float vn_max_x = box_origin.x + box_w;
	ImDrawList_PushClipRect(dl, (ImVec2){vn_pos.x, vn_pos.y},
				(ImVec2){vn_max_x, vn_pos.y + 28.0f}, true);
	igTextUnformatted(vdisp, NULL);
	ImDrawList_PopClipRect(dl);
	if (igIsItemHovered(0) && vn_pos.x + igCalcTextSize(vdisp, NULL, false, -1.0f).x > vn_max_x)
		igSetTooltip("%s", vdisp);
	igPopID();
}


/* Video Player widget end*/

VideoConfig video_config                    = {0};


int src_width                               = 0;
int src_height                              = 0;
double src_duration                         = 0.0;
int has_audio_src                           = 0;

VPStreamInfo audio_tracks[32];
int audio_track_count                       = 0;
bool audio_removed[32]                      = {0};

int crop_enabled                            = 0;
float crop_l                                = 0.0f;
float crop_t                                = 0.0f;
float crop_r                                = 1.0f;
float crop_b                                = 1.0f;

bool should_trim                            = false;
int preview_dirty                           = 1;

int scale_enabled                           = 0;
int scale_w                                 = 1280;
int scale_h                                 = 720;
int scale_keep_aspect                       = 1;

char add_thumbnail_path[OS_PATHMAX]         = {0};

char add_subtitle_path[OS_PATHMAX]          = {0};
char add_subtitle_lang[16]                  = "und";

int remove_sub_enabled                      = 0;
int remove_sub_index                        = 0;

int app_reset_seq                           = 0;

char original_aspect_ratio[1 << 8];
char original_aspect_ratio_reverse[1 << 8];

GLuint thumbnail_texture                    = 0;
int texture_width                           = 0;
int texture_height                          = 0;

char tmp_buffer[1 << 12];

const char *error_message                   = NULL;
const char *error_title                     = NULL;

bool show_crop                              = false;

Logger logger ;

ImVec2 rotate_point(ImVec2 p, float deg)
{
	float r = deg * (float)M_PI / 180.0f;
	return (ImVec2){p.x * cosf(r) - p.y * sinf(r),
			p.x * sinf(r) + p.y * cosf(r)};
}
static inline void os_human_size(long long bytes, char *out, int size) {
    const char *u[] = { "B", "KB", "MB", "GB", "TB", "PB", "EB" };
    double n = (double)bytes;
    int i = 0;

    while (n >= 1024.0 && i < 6) {
        n /= 1024.0;
        i++;
    }

    if (i == 0)
        snprintf(out, size, "%lld %s", bytes, u[i]);
    else
        snprintf(out, size, "%.2f %s", n, u[i]);
}



void jh_generate_log()
{

	char human_readable_size[32];
	long long file_size = os_filesize(current_video_path);
	os_human_size(file_size,human_readable_size,sizeof(human_readable_size));

	log_info(&logger, "Input File     :%s", current_video_path);
	log_info(&logger, "Input File Size:%s",human_readable_size);
	log_info(&logger, "Input File:         %s",current_video_path);
	log_info(&logger, "Input File:         %s",current_video_path);
	log_info(&logger, "Input File:         %s",current_video_path);
}


// https://github.com/ocornut/imgui/wiki/Image-Loading-and-Displaying-Examples#example-for-opengl-users
bool load_texture_from_mem(const void *data, size_t data_size,
			   GLuint *out_texture, int *out_width, int *out_height)
{
	// Load from file
	int image_width = 0;
	int image_height = 0;
	unsigned char *image_data =
	    stbi_load_from_memory((const unsigned char *)data, (int)data_size,
				  &image_width, &image_height, NULL, 4);
	if (image_data == NULL)
		return false;
	// Create a OpenGL texture identifier
	GLuint image_texture;
	glGenTextures(1, &image_texture);
	glBindTexture(GL_TEXTURE_2D, image_texture);
	// Setup filtering parameters for display
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	// Upload pixels into texture
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image_width, image_height, 0,
		     GL_RGBA, GL_UNSIGNED_BYTE, image_data);
	stbi_image_free(image_data);
	*out_texture = image_texture;
	*out_width = image_width;
	*out_height = image_height;
	return true;
}

bool load_texture_from_file(const char *file_name, GLuint *out_texture,
			    int *out_width, int *out_height)
{
	if (!file_name || !out_texture) return false;
	FILE *f = fopen(file_name, "rb");
	if (f == NULL)
		return false;
	if (fseek(f, 0, SEEK_END) != 0) {
		fclose(f);
		return false;
	}
	long pos = ftell(f);
	if (pos <= 0) {
		fclose(f);
		return false;
	}
	size_t file_size = (size_t)pos;
	fseek(f, 0, SEEK_SET);
	void *file_data = malloc(file_size);
	if (!file_data) {
		fclose(f);
		return false;
	}
	size_t got = fread(file_data, 1, file_size, f);
	fclose(f);
	if (got != file_size) {
		free(file_data);
		return false;
	}
	bool ret = load_texture_from_mem(file_data, file_size, out_texture,
					 out_width, out_height);
	free(file_data);
	return ret;
}

void error_dialog_render()
{
	if (!error_message)
		return;
	if (!error_title)
		error_title = "Error";
	igOpenPopup_Str(error_title, 0);
	ImGuiViewport *mv = igGetMainViewport();
	ImVec2 center = {mv->WorkPos.x + mv->WorkSize.x * 0.5f,
			 mv->WorkPos.y + mv->WorkSize.y * 0.5f};
	igSetNextWindowPos(center, ImGuiCond_Always, (ImVec2){0.5f, 0.5f});
	igSetNextWindowSizeConstraints((ImVec2){360.0f, 0.0f}, (ImVec2){640.0f, 420.0f}, NULL, NULL);
	if (igBeginPopupModal(error_title, NULL,
			      ImGuiWindowFlags_AlwaysAutoResize)) {
		igPushTextWrapPos(igGetCursorPosX() + 480.0f);
		igTextUnformatted(error_message, NULL);
		const char *hint = export_last_hint();
		if (hint && hint[0]) {
			igSpacing();
			igTextColored(g_theme.text_muted, "%s", hint);
		}
		igPopTextWrapPos();
		igSpacing();

		bool is_ok = (strcmp(error_title, "Export complete") == 0);
		bool is_fail = (strcmp(error_title, "Export failed") == 0 ||
				strcmp(error_title, "Insufficient disk space") == 0);
		if (is_ok && export_last_output()[0]) {
			if (igButton(i_folder_open " Open Folder", (ImVec2){140, 0})) {
				os_open_folder_for_file(export_last_output());
			}
			igSameLine(0, 8);
		}
		if (is_fail) {
			if (igButton("Copy Error", (ImVec2){110, 0})) {
				igSetClipboardText(error_message);
			}
			igSameLine(0, 8);
			if (export_can_retry()) {
				if (igButton("Retry", (ImVec2){90, 0})) {
					igCloseCurrentPopup();
					error_title = NULL;
					error_message = NULL;
					export_retry_last();
					igEndPopup();
					return;
				}
				igSameLine(0, 8);
			}
		}
		if (igButton("OK", (ImVec2){100, 0})) {
			igCloseCurrentPopup();
			error_title = NULL;
			error_message = NULL;
		}
		igEndPopup();
	}
}

int gcd(int a, int b)
{ 
	return (b == 0) ? a : gcd(b, a % b); 
}

ImVec2 get_aspect_ratio(ImVec2 dimension)
{
	int hcf = gcd(dimension.x, dimension.y);
	return (ImVec2){dimension.x / hcf, dimension.y / hcf};
}

ImVec2 fit_image(int square_size, ImVec2 input)
{
	ImVec2 res = get_aspect_ratio(input);
	float ratio = res.x / res.y;
	float width = square_size;
	float height = width / ratio;
	if (height > square_size) {
		height = square_size;
		width = height * ratio;
	}
	return (ImVec2){width, height};
}

#define A(x, y) #x ":" #y
#define AR(x, y) #y ":" #x
void rebuild_preview_filters(void)
{
	if (!vp)
		return;
	VPEngine *e = vp->eng;
	char vf[JH_BUFFER_MAX];
	int n = 0;
	vf[0] = 0;

	/* Crop is never baked into the preview: it is an interactive overlay
	   drawn on the displayed (rotated/flipped) frame, just like a real
	   editor. Rotate/flip/scale stay applied so the preview reflects them
	   while cropping. Only the aspect-ratio pad/scale is suppressed during
	   crop, so the user crops the pre-aspect frame (export crops before it
	   applies the aspect filter too). */
	int rot = ((video_config.rotate % 360) + 360) % 360;
	if (rot == 90)
		n += snprintf(vf + n, sizeof(vf) - n, "%stranspose=1",
			      n ? "," : "");
	else if (rot == 180)
		n += snprintf(vf + n, sizeof(vf) - n,
			      "%stranspose=1,transpose=1", n ? "," : "");
	else if (rot == 270)
		n += snprintf(vf + n, sizeof(vf) - n, "%stranspose=2",
			      n ? "," : "");
	else if (rot != 0)
		n += snprintf(
		    vf + n, sizeof(vf) - n,
		    "%srotate=%d*PI/180:ow=rotw(%d*PI/180):oh=roth(%d*PI/180)",
		    n ? "," : "", rot, rot, rot);

	if (video_config.flip_h)
		n += snprintf(vf + n, sizeof(vf) - n, "%shflip", n ? "," : "");
	if (video_config.flip_v)
		n += snprintf(vf + n, sizeof(vf) - n, "%svflip", n ? "," : "");

	if (scale_enabled && scale_w >= 2) {
		if (scale_keep_aspect)
			n += snprintf(vf + n, sizeof(vf) - n, "%sscale=%d:-2",
				      n ? "," : "", scale_w & ~1);
		else if (scale_h >= 2)
			n += snprintf(vf + n, sizeof(vf) - n, "%sscale=%d:%d",
				      n ? "," : "", scale_w & ~1, scale_h & ~1);
	}

	if (!crop_enabled && video_config.aspect_ratio.x > 0.0f &&
	    video_config.aspect_ratio.y > 0.0f)
		n += snprintf(vf + n, sizeof(vf) - n,
			      "%sscale=trunc(ih*%d/%d/2)*2:ih,setsar=1",
			      n ? "," : "", (int)video_config.aspect_ratio.x,
			      (int)video_config.aspect_ratio.y);

	vp_engine_set_vf(e, vf[0] ? vf : NULL);

	/* Apply mute, volume, and stereo-to-mono directly in the live audio callback
	   (zero filtergraph rebuild, zero ring flush, zero clock jump / 2x burst).
	   Export still uses video_config.scale_volume & sterio_to_mono via FFmpeg. */
	vp_engine_set_muted(e, video_config.mute != 0);
	float live_vol = 1.0f + (float)video_config.scale_volume / 100.0f;
	if (live_vol < 0.0f) live_vol = 0.0f;
	if (live_vol > 4.0f) live_vol = 4.0f;
	vp_engine_set_volume(e, live_vol);
	vp_engine_set_mono(e, video_config.sterio_to_mono != 0);
	vp_engine_set_af(e, NULL);
}

void set_rotation(int angle) { video_config.rotate = angle; }

/* The crop overlay sits on the DISPLAYED frame (source after rotate+flip).
   The export pipeline crops the SOURCE first (before it rotates/flips), so the
   displayed-frame crop fractions have to be mapped back into source-frame
   fractions. Exact for rotations that are multiples of 90 degrees; arbitrary
   custom angles are snapped to the nearest quarter-turn for this mapping. */
static void crop_disp_to_src(float dl, float dt, float dr, float db, int rotate,
			     bool fh, bool fv, float *sl, float *st, float *sr,
			     float *sb)
{
	int R = ((rotate % 360) + 360) % 360;
	int q = ((R + 45) / 90) % 4; /* 0->0, 1->90, 2->180, 3->270 (CW) */
	float cx[4] = {dl, dr, dr, dl};
	float cy[4] = {dt, dt, db, db};
	float mnx = 1e9f, mny = 1e9f, mxx = -1e9f, mxy = -1e9f;
	for (int i = 0; i < 4; i++) {
		float u = cx[i], v = cy[i];
		/* export applies flip AFTER rotate, so undo flip first */
		if (fh)
			u = 1.0f - u;
		if (fv)
			v = 1.0f - v;
		float su, sv;
		switch (q) {
		case 1: su = v;        sv = 1.0f - u; break; /* undo 90 CW  */
		case 2: su = 1.0f - u; sv = 1.0f - v; break; /* undo 180    */
		case 3: su = 1.0f - v; sv = u;        break; /* undo 270 CW */
		default: su = u;       sv = v;        break; /* 0           */
		}
		if (su < mnx) mnx = su;
		if (su > mxx) mxx = su;
		if (sv < mny) mny = sv;
		if (sv > mxy) mxy = sv;
	}
	if (mnx < 0.0f) mnx = 0.0f;
	if (mny < 0.0f) mny = 0.0f;
	if (mxx > 1.0f) mxx = 1.0f;
	if (mxy > 1.0f) mxy = 1.0f;
	*sl = mnx;
	*st = mny;
	*sr = mxx;
	*sb = mxy;
}

typedef struct {
	char *label;
	char *tooltip;
	void (*on_click)(void *);
} BtnItem;

typedef struct {
	char *label;
	bool *status;
	char *tooltip;
	void (*on_click)(void *);
} ChkBtnItem;

typedef struct {
	char *label;
	int id;
	char *tooltip;
	void (*on_click)(void *);
	void *user_data;
} RadioBtnItem;


bool jh_chk_button(const char *label, bool *status, ImVec2 size)
{
	if (*status) {
		if (vp)
			igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.accent);
		else
			igPushStyleColor_Vec4(ImGuiCol_Button, (ImVec4){0.35f, 0.37f, 0.42f, 1.0f});
	}
	bool clicked = igButton(label, size);
	if (*status) {
		igPopStyleColor(1);
	}
	if (clicked) {
		*status = !(*status);
	}
	return *status;
}

bool jh_radio_button(const char *label, int *v, int id, ImVec2 size)
{
	bool is_selected = (*v == id);
	if (is_selected) {
		igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.accent);
	}
	bool clicked = igButton(label, size);
	if (is_selected) {
		igPopStyleColor(1);
	}
	if (clicked) {
		if (is_selected) {
			*v = -1;
			return false;
		}
		*v = id;
		return true;
	}
	return false;
}

/* Filmstrip texture cache for the trim track. The worker (thumb_strip.c)
   produces RGB24 cells; we upload each to a GL texture once, on the UI thread,
   and free them all on every new file load via ts_tex_reset(). */
static unsigned int g_ts_tex[TS_CELLS];
static int          g_ts_tex_built[TS_CELLS];
static int          g_ts_tex_w[TS_CELLS], g_ts_tex_h[TS_CELLS];

static unsigned int ts_upload_tex(const uint8_t *rgb, int w, int h)
{
	if (!rgb || w <= 0 || h <= 0)
		return 0;
	unsigned int tex = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB,
		     GL_UNSIGNED_BYTE, rgb);
	glBindTexture(GL_TEXTURE_2D, 0);
	return tex;
}

/* Must run on the main/GL thread. Called from reset_edit_state on load. */
void ts_tex_reset(void)
{
	for (int i = 0; i < TS_CELLS; i++) {
		if (g_ts_tex_built[i] && g_ts_tex[i])
			glDeleteTextures(1, &g_ts_tex[i]);
		g_ts_tex[i] = 0;
		g_ts_tex_built[i] = 0;
		g_ts_tex_w[i] = g_ts_tex_h[i] = 0;
	}
}

#define TL_HEADER_W 132.0f


void TimelineTrimWidget(const char *label, float *trim_start, float *trim_end,
			float duration, ImVec2 size, int *out_dragging,
			float *out_scrub, bool show_trim)
{
	static int dragging = 0;
	static float drag_offset = 0.0f;
	static float scrub_t = 0.0f;
	ImDrawList *dl = igGetWindowDrawList();
	ImVec2 pos = igGetCursorScreenPos();
	ImVec2 mouse = igGetMousePos();
	float w = size.x;
	float h = size.y;
	float hw = 12.0f;
	float y0 = pos.y;
	float y1 = pos.y + h;

	float tx0 = pos.x + TL_HEADER_W;
	float tw = w - TL_HEADER_W;
	if (tw < 10.0f)
		tw = 10.0f;

	float sx = tx0 + (*trim_start / duration) * tw;
	float ex = tx0 + (*trim_end / duration) * tw;
	float min_px = hw * 2 + 4.0f;
	bool in_track = mouse.x >= tx0 && mouse.x <= tx0 + tw &&
			mouse.y >= y0 && mouse.y <= y1;
	bool hit_left = show_trim && mouse.x >= sx - hw && mouse.x <= sx + hw &&
			mouse.y >= y0 && mouse.y <= y1;
	bool hit_right = show_trim && mouse.x >= ex - hw && mouse.x <= ex + hw &&
			 mouse.y >= y0 && mouse.y <= y1;
	bool hit_body = show_trim && !hit_left && !hit_right && mouse.x > sx + hw &&
			mouse.x < ex - hw && mouse.y >= y0 && mouse.y <= y1;
	igSetCursorScreenPos(pos);
	igSetNextItemAllowOverlap();
	igDummy(size);
	ImVec2 after = igGetCursorScreenPos();
	if (igIsMouseClicked_Bool(0, false)) {
		if (hit_right) {
			dragging = 2;
		} else if (hit_left) {
			dragging = 1;
		} else if (hit_body) {
			dragging = 3;
			drag_offset = mouse.x - sx;
		} else if (in_track && vp) {
			dragging = 4; /* direct timeline playhead scrub/seek */
			scrub_t = fmaxf(0.0f, fminf(duration, (mouse.x - tx0) / tw * duration));
		}
	}
	if (igIsMouseReleased_Nil(0))
		dragging = 0;
	if (igIsMouseDown_Nil(0) && dragging > 0) {
		if (dragging == 1) {
			float t = (mouse.x - tx0) / tw * duration;
			float min_start = (hw / tw) * duration;
			float max_start = *trim_end - (min_px / tw * duration);
			t = fmaxf(min_start, fminf(t, max_start));
			*trim_start = t;
			igSetMouseCursor(ImGuiMouseCursor_ResizeEW);
		} else if (dragging == 2) {
			float t = (mouse.x - tx0) / tw * duration;
			float min_end = *trim_start + (min_px / tw * duration);
			float max_end = duration - (hw / tw) * duration;
			t = fminf(max_end, fmaxf(t, min_end));
			*trim_end = t;
			igSetMouseCursor(ImGuiMouseCursor_ResizeEW);
		} else if (dragging == 3) {
			float len = *trim_end - *trim_start;
			float new_sx = mouse.x - drag_offset;
			float t = (new_sx - tx0) / tw * duration;
			float t_min = (hw / tw) * duration;
			float t_max = duration - len - (hw / tw) * duration;
			t = fmaxf(t_min, fminf(t, t_max));
			*trim_start = t;
			*trim_end = t + len;
			igSetMouseCursor(ImGuiMouseCursor_ResizeAll);
		} else if (dragging == 4) {
			scrub_t = fmaxf(0.0f, fminf(duration, (mouse.x - tx0) / tw * duration));
			igSetMouseCursor(ImGuiMouseCursor_Hand);
		}
	} else if (dragging == 0) {
		if (hit_left || hit_right)
			igSetMouseCursor(ImGuiMouseCursor_ResizeEW);
		else if (hit_body)
			igSetMouseCursor(ImGuiMouseCursor_ResizeAll);
		else if (in_track && vp)
			igSetMouseCursor(ImGuiMouseCursor_Hand);
	}
	sx = tx0 + (*trim_start / duration) * tw;
	ex = tx0 + (*trim_end / duration) * tw;
	ImDrawList_PushClipRect(dl, (ImVec2){pos.x, y0},
				(ImVec2){pos.x + w, y1}, true);

	ImDrawList_AddRectFilled(dl, (ImVec2){pos.x, y0}, (ImVec2){tx0, y1},
				 IM_COL32(18, 18, 22, 255), 0, 0);

	int tsn = ts_count();
	if (tsn > 0) {
		float cellw = tw / (float)tsn;
		for (int ci = 0; ci < tsn; ci++) {
			float cx0 = tx0 + ci * cellw;
			float cx1 = cx0 + cellw;
			if (!g_ts_tex_built[ci] && ts_cell_ready(ci) == 1) {
				int tw2 = 0, thh = 0;
				const uint8_t *rgb =
				    ts_cell_rgb(ci, &tw2, &thh);
				if (rgb) {
					g_ts_tex[ci] =
					    ts_upload_tex(rgb, tw2, thh);
					g_ts_tex_w[ci] = tw2;
					g_ts_tex_h[ci] = thh;
					g_ts_tex_built[ci] = 1;
				}
			}
			if (g_ts_tex_built[ci] && g_ts_tex[ci]) {
				float cellAR = (cx1 - cx0) / (y1 - y0);
				float texAR = (float)g_ts_tex_w[ci] /
					      (float)g_ts_tex_h[ci];
				float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
				if (texAR > cellAR) {
					float uvw = cellAR / texAR;
					u0 = (1.0f - uvw) * 0.5f;
					u1 = 1.0f - u0;
				} else {
					float uvh = texAR / cellAR;
					v0 = (1.0f - uvh) * 0.5f;
					v1 = 1.0f - v0;
				}
				ImTextureRef ref = {0};
				ref._TexID =
				    (ImTextureID)(uintptr_t)g_ts_tex[ci];
				ImDrawList_AddImage(
				    dl, ref, (ImVec2){cx0, y0},
				    (ImVec2){cx1, y1}, (ImVec2){u0, v0},
				    (ImVec2){u1, v1}, 0xFFFFFFFF);
			} else {
				ImDrawList_AddRectFilled(
				    dl, (ImVec2){cx0, y0}, (ImVec2){cx1, y1},
				    IM_COL32(28, 28, 32, 255), 0, 0);
			}
		}
	} else {
		ImDrawList_AddRectFilled(dl, (ImVec2){tx0, y0},
					 (ImVec2){tx0 + tw, y1}, 0xFF555555,
					 0.0f, 0);
	}

	if (show_trim) {
		ImDrawList_AddRectFilled(dl, (ImVec2){tx0, y0}, (ImVec2){sx, y1},
					 IM_COL32(0, 0, 0, 150), 0, 0);
		ImDrawList_AddRectFilled(dl, (ImVec2){ex, y0}, (ImVec2){tx0 + tw, y1},
					 IM_COL32(0, 0, 0, 150), 0, 0);
		ImDrawList_AddRectFilled(dl, (ImVec2){sx, y0}, (ImVec2){ex, y1},
					 IM_COL32(34, 136, 255, 64), 0, 0);
		ImDrawList_AddRect(dl, (ImVec2){sx, y0}, (ImVec2){ex, y1},
				   IM_COL32(34, 136, 255, 255), 0.0f, 2.0f, 0);
		ImDrawList_AddRectFilled(dl, (ImVec2){sx - hw, y0},
					 (ImVec2){sx + hw, y1}, 0xFFCCCCCC, 4.0f, 0);
		ImDrawList_AddRect(dl, (ImVec2){sx - hw, y0}, (ImVec2){sx + hw, y1},
				   0xFF000000, 4.0f, 1.5f, 0);
		for (int i = 0; i < 3; i++)
			ImDrawList_AddCircleFilled(
			    dl, (ImVec2){sx, y0 + h * 0.5f + (i - 1) * 5.0f}, 2.0f,
			    0xFF333333, 8);
		ImDrawList_AddRectFilled(dl, (ImVec2){ex - hw, y0},
					 (ImVec2){ex + hw, y1}, 0xFFCCCCCC, 4.0f, 0);
		ImDrawList_AddRect(dl, (ImVec2){ex - hw, y0}, (ImVec2){ex + hw, y1},
				   0xFF000000, 4.0f, 1.5f, 0);
		for (int i = 0; i < 3; i++)
			ImDrawList_AddCircleFilled(
			    dl, (ImVec2){ex, y0 + h * 0.5f + (i - 1) * 5.0f}, 2.0f,
			    0xFF333333, 8);
	}
	/* Time ruler ticks along top of filmstrip */
	if (vp && duration > 0.0f && tw > 240.0f) {
		int ticks = 4;
		for (int ti = 0; ti <= ticks; ti++) {
			float frac = (float)ti / (float)ticks;
			float tx = tx0 + frac * tw;
			char lbl[24];
			format_mmss(frac * duration, lbl, sizeof(lbl));
			ImVec2 lsz = igCalcTextSize(lbl, NULL, false, -1.0f);
			float lx = tx - (ti == ticks ? lsz.x + 2.0f : (ti == 0 ? -2.0f : lsz.x * 0.5f));
			ImDrawList_AddRectFilled(dl, (ImVec2){lx - 2.0f, y0},
						 (ImVec2){lx + lsz.x + 2.0f, y0 + lsz.y + 1.0f},
						 IM_COL32(0, 0, 0, 140), 2.0f, 0);
			ImDrawList_AddText_Vec2(dl, (ImVec2){lx, y0}, IM_COL32(235, 235, 240, 230), lbl, NULL);
		}
	}

	/* Live playhead indicator across filmstrip */
	if (vp && duration > 0.0f) {
		float cur_t = (dragging == 4) ? scrub_t : (float)vp_engine_position(vp->eng);
		float xp = tx0 + fmaxf(0.0f, fminf(1.0f, cur_t / duration)) * tw;
		ImDrawList_AddLine(dl, (ImVec2){xp, y0}, (ImVec2){xp, y1},
				   IM_COL32(255, 255, 255, 240), 2.0f);
		ImDrawList_AddTriangleFilled(dl, (ImVec2){xp - 5.0f, y0},
					     (ImVec2){xp + 5.0f, y0},
					     (ImVec2){xp, y0 + 7.0f},
					     IM_COL32(66, 138, 245, 255));
	}
	ImDrawList_PopClipRect(dl);

	if (in_track && vp && dragging == 0) {
		float ht = fmaxf(0.0f, fminf(duration, (mouse.x - tx0) / tw * duration));
		char hbuf[24];
		format_mmss(ht, hbuf, sizeof(hbuf));
		igSetTooltip("%s (click to seek)", hbuf);
	}

	igSetCursorScreenPos((ImVec2){pos.x + 8.0f,
				      y0 + (h - igGetTextLineHeight()) * 0.5f});
	igText("%s Video", i_vpu_icon_thumbnail);
	igSetCursorScreenPos(after);

	if (out_dragging)
		*out_dragging = dragging;
	if (out_scrub) {
		if (dragging == 4) *out_scrub = scrub_t;
		else *out_scrub = (dragging == 2) ? *trim_end : *trim_start;
	}
}
#include "test.c"
#include "ve_export.c"
#include "audio_wave.c"

/* Waveform texture cache (UI layer keeps the GL bits; audio_wave.c stays pure
   CPU). Each track's envelope is rasterized into one alpha texture the first
   time it becomes ready, then blitted (and tinted) every frame instead of
   re-emitting hundreds of line segments. Freed on every new file load. */
#define WAVE_TEX_W 1024
#define WAVE_TEX_H 64
static unsigned int g_wave_tex[32];
static int          g_wave_tex_built[32];
static unsigned int build_wave_texture(const float *pk, int npk)
{
	if (!pk || npk <= 0)
		return 0;
	unsigned char *px = calloc((size_t)WAVE_TEX_W * WAVE_TEX_H * 4, 1);
	if (!px)
		return 0;
	for (int x = 0; x < WAVE_TEX_W; x++) {
		int b = (int)((long long)x * npk / WAVE_TEX_W);
		if (b < 0)
			b = 0;
		else if (b >= npk)
			b = npk - 1;
		float a = pk[b];
		if (a < 0.0f)
			a = 0.0f;
		else if (a > 1.0f)
			a = 1.0f;
		int bar = (int)(a * (WAVE_TEX_H - 1) + 0.5f);
		if (bar < 1 && a > 1e-4f)
			bar = 1;
		for (int dy = 0; dy <= bar; dy++) {
			int y = WAVE_TEX_H - 1 - dy;
			if (y < 0 || y >= WAVE_TEX_H)
				continue;
			unsigned char *p =
			    px + ((size_t)y * WAVE_TEX_W + x) * 4;
			p[0] = p[1] = p[2] = p[3] = 255;
		}
	}
	unsigned int tex = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, WAVE_TEX_W, WAVE_TEX_H, 0,
		     GL_RGBA, GL_UNSIGNED_BYTE, px);
	glBindTexture(GL_TEXTURE_2D, 0);
	free(px);
	return tex;
}
static unsigned int build_wave_texture1(const float *pk, int npk)
{
	if (!pk || npk <= 0)
		return 0;
	unsigned char *px = calloc((size_t)WAVE_TEX_W * WAVE_TEX_H * 4, 1);
	if (!px)
		return 0;
	int half = WAVE_TEX_H / 2;
	for (int x = 0; x < WAVE_TEX_W; x++) {
		int b = (int)((long long)x * npk / WAVE_TEX_W);
		if (b < 0)
			b = 0;
		else if (b >= npk)
			b = npk - 1;
		float a = pk[b];
		if (a < 0.0f)
			a = 0.0f;
		else if (a > 1.0f)
			a = 1.0f;
		int bar = (int)(a * (half - 1) + 0.5f);
		if (bar < 1 && a > 1e-4f)
			bar = 1;
		for (int dy = -bar; dy <= bar; dy++) {
			int y = half + dy;
			if (y < 0 || y >= WAVE_TEX_H)
				continue;
			unsigned char *p =
			    px + ((size_t)y * WAVE_TEX_W + x) * 4;
			p[0] = p[1] = p[2] = p[3] = 255; /* white, opaque */
		}
	}
	unsigned int tex = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, WAVE_TEX_W, WAVE_TEX_H, 0,
		     GL_RGBA, GL_UNSIGNED_BYTE, px);
	glBindTexture(GL_TEXTURE_2D, 0);
	free(px);
	return tex;
}

/* Must run on the main/GL thread. Called from reset_edit_state on load. */
void wave_tex_reset(void)
{
	for (int i = 0; i < 32; i++) {
		if (g_wave_tex_built[i] && g_wave_tex[i])
			glDeleteTextures(1, &g_wave_tex[i]);
		g_wave_tex[i] = 0;
		g_wave_tex_built[i] = 0;
	}
}

#define AUDIO_TL_ROW_H 38.0f
#define AUDIO_TL_MAX_VISIBLE_ROWS 3

static void AudioTracksTimeline(float width, float trim_start, float trim_end,
				float dur)
{
	const float H = AUDIO_TL_ROW_H, pad = 6.0f, btn = 24.0f;
	if (dur <= 0.0f)
		dur = 1.0f;
	if (!vp || audio_track_count <= 0) {
		igTextDisabled("No audio tracks");
		return;
	}

	float sp = igGetStyle()->ItemSpacing.y;
	float stride = H + sp;
	int vis = audio_track_count < AUDIO_TL_MAX_VISIBLE_ROWS
		      ? audio_track_count
		      : AUDIO_TL_MAX_VISIBLE_ROWS;
	float child_h = vis * stride + sp;

	igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding, (ImVec2){0, 0});
	igPushStyleVar_Vec2(ImGuiStyleVar_ItemSpacing,(ImVec2){0, 0});
	igBeginChild_Str("##audio_tracks_scroll", (ImVec2){width, child_h}, 0,
			 0);
	ImDrawList *dl = igGetWindowDrawList();
	double pos = vp_engine_position(vp->eng);

	for (int i = 0; i < audio_track_count; i++) {
		igPushID_Int(i);
		ImVec2 o = igGetCursorScreenPos();
		float x0 = o.x + TL_HEADER_W, x1 = o.x + width, ww = x1 - x0;
		if (ww < 10.0f)
			ww = 10.0f;
		bool removed = audio_removed[i];
		int state = aw_ready(i);

		/* Standard NLE audio clip look (slate-teal clip + crisp centered waveform bars) */
		ImU32 bg = removed ? IM_COL32(30, 32, 38, 255)
				   : IM_COL32(18, 44, 48, 255);
		ImU32 border = removed ? IM_COL32(60, 64, 72, 160)
				       : IM_COL32(46, 128, 122, 185);
		ImDrawList_AddRectFilled(dl, (ImVec2){x0, o.y},
					 (ImVec2){x1, o.y + H}, bg, 3.0f, 0);
		ImDrawList_AddRect(dl, (ImVec2){x0, o.y},
				   (ImVec2){x1, o.y + H}, border, 3.0f, 1.0f, 0);
		ImDrawList_AddRectFilled(dl, o, (ImVec2){o.x + TL_HEADER_W,
							 o.y + H},
					 IM_COL32(18, 18, 22, 255), 0, 0);

		ImDrawList_PushClipRect(dl, (ImVec2){x0, o.y},
					(ImVec2){x1, o.y + H}, true);

		float mid_y = o.y + H * 0.5f;
		ImDrawList_AddLine(dl, (ImVec2){x0, mid_y}, (ImVec2){x1, mid_y},
				   IM_COL32(255, 255, 255, 28), 1.0f);

		if (state == 1) {
			int npk = 0;
			const float *pk = aw_peaks(i, &npk);
			if (pk && npk > 0) {
				const float bar_step = 3.0f;
				const float bar_w = 2.0f;
				int nbars = (int)(ww / bar_step);
				if (nbars < 1) nbars = 1;
				float max_amp = H * 0.44f;
				ImU32 wcol = removed
						 ? IM_COL32(105, 112, 124, 150)
						 : IM_COL32(58, 204, 168, 235);
				for (int bi = 0; bi < nbars; bi++) {
					int k0 = (int)((long long)bi * npk / nbars);
					int k1 = (int)((long long)(bi + 1) * npk / nbars);
					if (k1 <= k0) k1 = k0 + 1;
					if (k1 > npk) k1 = npk;
					float v = 0.0f;
					for (int k = k0; k < k1; k++) {
						if (pk[k] > v) v = pk[k];
					}
					if (v < 0.0f) v = 0.0f;
					if (v > 1.0f) v = 1.0f;
					float h_half = v * max_amp;
					if (h_half < 1.0f) h_half = 1.0f;
					float bx = x0 + bi * bar_step + 0.5f;
					ImDrawList_AddRectFilled(
					    dl,
					    (ImVec2){bx, mid_y - h_half},
					    (ImVec2){bx + bar_w, mid_y + h_half},
					    wcol, 0.5f, 0);
				}
			}
		} else if (state == 0) {
			const char *ld = "Loading audio waveform...";
			ImVec2 ls = igCalcTextSize(ld, NULL, false, -1.0f);
			ImDrawList_AddText_Vec2(dl, (ImVec2){x0 + 12.0f, o.y + (H - ls.y) * 0.5f},
						IM_COL32(150, 175, 172, 180), ld, NULL);
		}

		if (trim_start > 0.0f) {
			float xs = x0 + (trim_start / dur) * ww;
			ImDrawList_AddRectFilled(dl, (ImVec2){x0, o.y},
						 (ImVec2){xs, o.y + H},
						 IM_COL32(0, 0, 0, 130), 0, 0);
		}
		if (trim_end > 0.0f && trim_end < dur) {
			float xe = x0 + (trim_end / dur) * ww;
			ImDrawList_AddRectFilled(dl, (ImVec2){xe, o.y},
						 (ImVec2){x1, o.y + H},
						 IM_COL32(0, 0, 0, 130), 0, 0);
		}
		{
			float xp = x0 + ((float)pos / dur) * ww;
			if (xp >= x0 && xp <= x1)
				ImDrawList_AddLine(
				    dl, (ImVec2){xp, o.y},
				    (ImVec2){xp, o.y + H},
				    IM_COL32(255, 255, 255, 235), 2.0f);
		}
		ImDrawList_PopClipRect(dl);

		igSetCursorScreenPos(
		    (ImVec2){o.x + pad, o.y + (H - btn) * 0.5f});
		const char *blab =
		    removed ? i_volume_mute2 "##rm" : i_volume_medium "##rm";
		igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){0, 0});
		if (igButton(blab, (ImVec2){btn, btn}))
			audio_removed[i] = !audio_removed[i];
		igPopStyleVar(1);
		tooltip(removed ? "Restore this audio track"
				: "Remove / mute this audio track");

		igSetCursorScreenPos(
		    (ImVec2){o.x + pad + btn + 8,
			     o.y + (H - igGetTextLineHeight()) * 0.5f});
		if (audio_track_count > 1)
			igTextColored(removed ? g_theme.text_muted : (ImVec4){1, 1, 1, 1},
				      "Audio #%d", i + 1);
		else
			igTextColored(removed ? g_theme.text_muted : (ImVec4){1, 1, 1, 1},
				      "Audio");
		const char *lang = (audio_tracks[i].lang[0] && strcmp(audio_tracks[i].lang, "und") != 0)
				       ? audio_tracks[i].lang
				       : "unknown";
		char atip[128];
		snprintf(atip, sizeof(atip), "Audio track #%d (stream %d, language: %s)%s",
			 i + 1, audio_tracks[i].index, lang, removed ? " [removed]" : "");
		if (igIsItemHovered(0))
			igSetTooltip("%s", atip);

		igSetCursorScreenPos((ImVec2){x0, o.y});
		if (igInvisibleButton("wave", (ImVec2){ww, H}, 0) && !removed)
			vp_engine_set_audio_track(vp->eng,
						  audio_tracks[i].index);
		if (igIsItemHovered(0) && audio_track_count > 1)
			igSetTooltip("Click to monitor Audio #%d", i + 1);

		igSetCursorScreenPos(o);
		igDummy((ImVec2){width, H});

		igPopID();
	}
	igEndChild();
	igPopStyleVar(2);
}

void handle_add_thumbnail(void *ud)
{
	(void)ud;
	const char *f = tinyfd_openFileDialog("Select thumbnail image", "", 0,
					      NULL, NULL, 0);
	if (f)
		ve_copy(add_thumbnail_path, sizeof(add_thumbnail_path), f);
}
void handle_add_subtitle(void *ud)
{
	(void)ud;
	const char *f =
	    tinyfd_openFileDialog("Select subtitle file", "", 0, NULL, NULL, 0);
	if (f)
		ve_copy(add_subtitle_path, sizeof(add_subtitle_path), f);
}
static bool open_remove_sub_popup = false;
void handle_remove_subtitle(void *ud)
{
	(void)ud;
	open_remove_sub_popup = true;
}
void handle_trim_noop(void *ud) { (void)ud; }

void render_remove_sub_popup(void)
{
	if (open_remove_sub_popup) {
		igOpenPopup_Str("Remove subtitle", 0);
		open_remove_sub_popup = false;
	}
	ImGuiViewport *mv = igGetMainViewport();
	ImVec2 center = {mv->WorkPos.x + mv->WorkSize.x * 0.5f,
			 mv->WorkPos.y + mv->WorkSize.y * 0.5f};
	igSetNextWindowPos(center, ImGuiCond_Always, (ImVec2){0.5f, 0.5f});
	if (igBeginPopupModal("Remove subtitle", NULL,
			      ImGuiWindowFlags_AlwaysAutoResize)) {
		igText("Subtitle stream index to remove:");
		igSetNextItemWidth(160);
		igInputInt("##rmsub_idx", &remove_sub_index, 1, 1, 0);
		if (remove_sub_index < 0)
			remove_sub_index = 0;
		igSpacing();
		if (igButton("Remove", (ImVec2){120, 0})) {
			remove_sub_enabled = 1;
			igCloseCurrentPopup();
		}
		igSameLine(0, 8);
		if (igButton("Cancel", (ImVec2){120, 0})) {
			remove_sub_enabled = 0;
			igCloseCurrentPopup();
		}
		igEndPopup();
	}
}

#define TOOLS_LABEL_H 20.0f

static float vpt_tools_row_h(float work_h)
{
	float h = work_h * 0.080f;
	if (h < 52.0f) h = 52.0f;
	if (h > 80.0f) h = 80.0f;
	return h;
}

static void draw_tool_label(const char *label, bool active)
{
	ImVec2 rmin = igGetItemRectMin();
	ImVec2 rmax = igGetItemRectMax();
	ImVec2 tsz = igCalcTextSize(label, NULL, false, -1.0f);
	float tx = rmin.x + ((rmax.x - rmin.x) - tsz.x) * 0.5f;
	float ty = rmax.y + 3.0f;
	ImU32 col = active ? IM_COL32(96, 165, 250, 255)
			   : (g_prefs.dark_mode ? IM_COL32(196, 202, 214, 235)
						: IM_COL32(55, 65, 81, 240));
	ImDrawList_AddText_Vec2(igGetWindowDrawList(), (ImVec2){tx, ty}, col, label, NULL);
}

void render_tools()
{
	igBeginGroup();
	int n = 7; /* total items */
	float avail_w = igGetContentRegionAvail().x;
	float gap = 8.0f;
	float cell_w = (avail_w - gap * (n - 1)) / (float)n;
	if (cell_w < 48.0f) cell_w = 48.0f;
	ImGuiViewport *mv = igGetMainViewport();
	float cell_h = vpt_tools_row_h(mv->WorkSize.y);
	ImVec2 btn_size = {cell_w, cell_h};
	igPushStyleVar_Vec2(ImGuiStyleVar_ItemSpacing, (ImVec2){gap, 0});
	igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){0.0f, 0.0f});
	const float icon_size = icon_fit_px(btn_size);
	igPushFont(icon_font_big, icon_size);
	if (igButton(i_vpu_icon_thumbnail, btn_size))
		handle_add_thumbnail(NULL);
	igPopFont();
	draw_tool_label("Add Thumbnail", add_thumbnail_path[0] != '\0');
	tooltip("Add a cover thumbnail");
	igSameLine(0.0f, -1.0f);


	igPushFont(icon_font_big, icon_size);
	if (igButton(i_VPU_Icon_Vector_Remove_Thumbnail_2, btn_size))
		add_thumbnail_path[0] = '\0';
	igPopFont();
	draw_tool_label("Remove Thumb", false);
	tooltip("Remove thumbnail");
	igSameLine(0.0f, -1.0f);


	igPushFont(icon_font_big, icon_size);
	if (igButton(i_VPU_Icon_Vector_Select_Frame_as_Thumbnail, btn_size)) {
		char cov_path[OS_PATHMAX];
		vpt_data_path(cov_path, sizeof(cov_path), "vpt_cover_frame.bmp");
		if (vp && vp_thumb_save_current_frame(vp->eng, cov_path)) {
			ve_copy(add_thumbnail_path, sizeof(add_thumbnail_path), cov_path);
		} else {
			error_title = "Thumbnail capture failed";
			error_message = "No video frame is available yet. Play or seek to a frame first.";
		}
	}
	igPopFont();
	draw_tool_label("Frame Cover", false);
	tooltip("Select cover frame as thumbnail");
	igSameLine(0.0f, -1.0f);



	igPushFont(icon_font_big, icon_size);
	bool crop_tmp = crop_enabled != 0;
	jh_chk_button(i_vpu_icon_crop, &crop_tmp, btn_size);
	crop_enabled = crop_tmp ? 1 : 0;
	igPopFont();
	draw_tool_label("Crop", crop_enabled != 0);
	tooltip("Toggle Crop (Esc to exit)");
	igSameLine(0.0f, -1.0f);

	igPushFont(icon_font_big, icon_size);
	jh_chk_button(i_vpu_icon_trim, &should_trim, btn_size);
	igPopFont();
	draw_tool_label("Trim", should_trim);
	tooltip("Toggle Trim (I = start, O = end)");
	igSameLine(0.0f, -1.0f);

	igPushFont(icon_font_big, icon_size);
	if (igButton(i_vpu_icon_add_subs, btn_size))
		handle_add_subtitle(NULL);
	igPopFont();
	draw_tool_label("Add Subtitle", add_subtitle_path[0] != '\0');
	tooltip("Add subtitle");
	igSameLine(0.0f, -1.0f);

	igPushFont(icon_font_big, icon_size);
	if (igButton(i_vpu_icon_delete_sub, btn_size))
		handle_remove_subtitle(NULL);
	igPopFont();
	draw_tool_label("Remove Sub", remove_sub_enabled != 0);
	tooltip("Remove subtitle");


	igPopStyleVar(2);
	igDummy((ImVec2){1.0f, TOOLS_LABEL_H});
	igEndGroup();

	render_remove_sub_popup();
	if (add_thumbnail_path[0] || add_subtitle_path[0] ||
	    remove_sub_enabled) {
		igSpacing();
		if (add_thumbnail_path[0]) {
			igText("%s %s", i_vpu_icon_thumbnail,
			       add_thumbnail_path);
			igSameLine(0, 6);
			if (igButton("x##thumb", (ImVec2){0, 0}))
				add_thumbnail_path[0] = 0;
		}
		if (add_subtitle_path[0]) {
			igText("%s %s", i_vpu_icon_add_subs, add_subtitle_path);
			igSameLine(0, 6);
			igSetNextItemWidth(80);
			igInputText("lang##sub", add_subtitle_lang,
				    sizeof(add_subtitle_lang), 0, NULL, NULL);
			igSameLine(0, 6);
			if (igButton("x##sub", (ImVec2){0, 0}))
				add_subtitle_path[0] = 0;
		}
		if (remove_sub_enabled) {
			igText("%s remove subtitle #%d", i_vpu_icon_delete_sub,
			       remove_sub_index);
			igSameLine(0, 6);
			if (igButton("x##rmsub", (ImVec2){0, 0}))
				remove_sub_enabled = 0;
		}
	}
}

void render_single_click_items(ImVec2 size)
{
	VideoConfig cfg_before = video_config;
	int crop_before = crop_enabled;
	float cl0 = crop_l, ct0 = crop_t, cr0 = crop_r, cb0 = crop_b;
	enum RotateOption {
		ROTATE_90,
		ROTATE_180,
		ROTATE_270,
		ROTATE_CUSTOM,
		ROTATE_END,
		ROTATE_NONE = -1,
	};
	static int selected_rotation_button = ROTATE_NONE;
	static int local_reset_seq = -1;
	int do_reset = (local_reset_seq != app_reset_seq);
	local_reset_seq = app_reset_seq;
	if (do_reset)
		selected_rotation_button = ROTATE_NONE;
	igBeginChild_Str("##singleclick", size, ImGuiChildFlags_None, 0);
	static int custom_rotate_angle = 0;
	static RadioBtnItem items[ROTATE_END];
	items[ROTATE_90] = (RadioBtnItem){i_vpu_icon_rotate_90, ROTATE_90,
					  "Rotate 90 clockwise", NULL};
	items[ROTATE_180] = (RadioBtnItem){i_vpu_icon_rotate_180, ROTATE_180,
					   "Rotate 180", NULL};
	items[ROTATE_270] =
	    (RadioBtnItem){i_vpu_icon_rotate_270, ROTATE_270,
			   "Rotate 90 counter-clockwise", NULL};
	items[ROTATE_CUSTOM] = (RadioBtnItem){
	    i_vpu_icon_rotate_custom, ROTATE_CUSTOM, "Rotate by a custom angle",
	    NULL, &custom_rotate_angle};
	int n = ROTATE_END;
	float total_width = igGetContentRegionAvail().x;
	float spacing = igGetStyle()->ItemSpacing.x;
	float vgap = igGetStyle()->ItemSpacing.y;
	/* Distribute sidebar height proportionally so the panel stays flush with
	   the video preview at every window size (laptop through 4K fullscreen). */
	float custom_row_h = (selected_rotation_button == ROTATE_CUSTOM) ? 32.0f : 0.0f;
	float aspect_row_h = 34.0f;
	float btn_budget = size.y - custom_row_h - aspect_row_h - vgap * 5.0f;
	if (btn_budget < 220.0f) btn_budget = 220.0f;
	float row_h4 = btn_budget * 0.21f;
	float row_h2 = btn_budget * 0.29f;
	if (row_h4 > 86.0f) row_h4 = 86.0f;
	if (row_h2 > 118.0f) row_h2 = 118.0f;

	float cell = (total_width - (n - 1) * spacing) / n;
	ImVec2 btn_size = {cell, row_h4};
	igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){0.0f, 0.0f});
	for (int i = 0; i < n; i++) {
		igPushFont(icon_font_big, icon_fit_px(btn_size));
		jh_radio_button(items[i].label, &selected_rotation_button,
				items[i].id, btn_size);
		igPopFont();
		tooltip(items[i].tooltip);
		if (i < (n - 1))
			igSameLine(0.0f, -1.0f);
	}
	igPopStyleVar(1);
	switch (selected_rotation_button) {
	case ROTATE_90:
		video_config.rotate = 90;
		break;
	case ROTATE_180:
		video_config.rotate = 180;
		break;
	case ROTATE_270:
		video_config.rotate = 270;
		break;
	case ROTATE_CUSTOM:
		break;
	default:
		video_config.rotate = 0;
		break;
	}
	/* Reserve a fixed-height row for the custom-angle slider so
	   showing/hiding it never reflows everything below it. */
	{
		ImVec2 cur = igGetCursorScreenPos();
		if (selected_rotation_button == ROTATE_CUSTOM) {
			static float angle_deg = 0.0f;
			static float angle_rad = 0.0f;
			angle_rad = angle_deg * (3.14159265f / 180.0f);
			igSetNextItemWidth(total_width);
			if (igSliderAngle("##custom_angle", &angle_rad, -180.0f,
					  180.0f, "%.0f deg", 0))
				angle_deg = angle_rad * (180.0f / 3.14159265f);
			video_config.rotate = (int)angle_deg;
		} else {
			/* igDummy((ImVec2){total_width, row_h}); */
		}
		(void)cur;
	}

	static ChkBtnItem items2[] = {{i_vpu_icon_fliph, &video_config.flip_h,
				       "Flip horizontally", NULL},
				      {i_vpu_icon_flipv, &video_config.flip_v,
				       "Flip vertically", NULL}};
	n = ARR_LEN(items2);
	cell = (total_width - (n - 1) * spacing) / n;
	btn_size = (ImVec2){cell, row_h2};
	igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){0.0f, 0.0f});
	for (int i = 0; i < n; i++) {
		igPushFont(icon_font_big, icon_fit_px(btn_size));
		jh_chk_button(items2[i].label, items2[i].status, btn_size);
		igPopFont();
		tooltip(items2[i].tooltip);
		if (i < (n - 1))
			igSameLine(0.0f, -1.0f);
	}
	igPopStyleVar(1);
	enum VolumeOption {
		VOLUME_NONE = -1,
		VOLUME_25_UP,
		VOLUME_25_DOWN,
		VOLUME_50_UP,
		VOLUME_50_DOWN
	};
	static RadioBtnItem items3[] = {
	    {i_vpu_icon_volume_50_up, VOLUME_50_UP, "Increase volume by 50%",NULL},
	    {i_vpu_icon_volume_25_Up, VOLUME_25_UP, "Increase volume by 25%",NULL},
	    {i_vpu_icon_volume_50_down, VOLUME_50_DOWN, "Reduce volume by 50%",NULL},
	    {i_vpu_icon_volume_25_down, VOLUME_25_DOWN, "Reduce volume by 25%",NULL},
	};
	n = ARR_LEN(items3);
	cell = (total_width - (n - 1) * spacing) / n;
	btn_size = (ImVec2){cell, row_h4};
	static int selected_volume_btn = VOLUME_NONE;
	if (do_reset)
		selected_volume_btn = VOLUME_NONE;
	igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){0.0f, 0.0f});
	for (int i = 0; i < n; i++) {
		igPushFont(icon_font_big, icon_fit_px(btn_size));
		jh_radio_button(items3[i].label, &selected_volume_btn,
				items3[i].id, btn_size);
		igPopFont();
		tooltip(items3[i].tooltip);
		if (i < (n - 1))
			igSameLine(0.0f, -1.0f);
	}
	igPopStyleVar(1);
	switch (selected_volume_btn) {
	case VOLUME_25_UP:
		video_config.scale_volume = 25;
		break;
	case VOLUME_25_DOWN:
		video_config.scale_volume = -25;
		break;
	case VOLUME_50_UP:
		video_config.scale_volume = 50;
		break;
	case VOLUME_50_DOWN:
		video_config.scale_volume = -50;
		break;
	default:
		video_config.scale_volume = 0;
		break;
	}
	static ChkBtnItem items4[] = {
	    {i_vpu_icon_volume_mute, &video_config.mute, "Strip all audio",NULL},
	    {i_vpu_icon_stero2mono, &video_config.sterio_to_mono,
	     "Downmix stereo to mono", NULL},
	};
	n = ARR_LEN(items4);
	cell = (total_width - (n - 1) * spacing) / n;
	btn_size = (ImVec2){cell, row_h2};
	igPushStyleVar_Vec2(ImGuiStyleVar_FramePadding, (ImVec2){0.0f, 0.0f});
	for (int i = 0; i < n; i++) {
		igPushFont(icon_font_big, icon_fit_px(btn_size));
		jh_chk_button(items4[i].label, items4[i].status, btn_size);
		igPopFont();
		tooltip(items4[i].tooltip);
		if (i < (n - 1))
			igSameLine(0.0f, -1.0f);
	}
	igPopStyleVar(1);
	static const char *items_aspect_ratio[] = {A(16, 9),
						   A(4, 3),
						   A(3, 2),
						   A(21, 9),
						   A(5, 4),
						   A(1, 1),
						   A(18, 9),
						   A(32, 9),
						   A(16, 10),
						   A(2, 1),
						   A(4, 1),
						   A(3, 1),
						   original_aspect_ratio};
	static const char *items_aspect_ratio_reverse[] = {
	    AR(16, 9),
	    AR(4, 3),
	    AR(3, 2),
	    AR(21, 9),
	    AR(5, 4),
	    AR(1, 1),
	    AR(18, 9),
	    AR(32, 9),
	    AR(16, 10),
	    AR(2, 1),
	    AR(4, 1),
	    AR(3, 1),
	    original_aspect_ratio_reverse};
	static const char **combo_box_item[] = {items_aspect_ratio,
						items_aspect_ratio_reverse};
	static int idx = 0;
	n = 2;
	cell = (total_width - (n - 1) * spacing) / n;
	igSetNextItemWidth(cell);
	static int aspect_ratio_selected = ARR_LEN(items_aspect_ratio) - 1;
	if (do_reset) {
		idx = 0;
		aspect_ratio_selected = ARR_LEN(items_aspect_ratio) - 1;
	}
	bool ratio_state_changed = igCombo_Str_arr(
	    "##ratio", &aspect_ratio_selected, combo_box_item[idx],
	    ARR_LEN(items_aspect_ratio), 0);
	if (!original_aspect_ratio[0]) {
		snprintf(original_aspect_ratio, sizeof(original_aspect_ratio), "Original");
		snprintf(original_aspect_ratio_reverse, sizeof(original_aspect_ratio_reverse), "Original");
	}
	tooltip("Set the output aspect ratio");
	igSameLine(0.0f, -1.0f);
	btn_size = (ImVec2){cell, igGetItemRectSize().y};
	if (igButton("Flip ratio", btn_size)) {
		idx ^= 1;
		ratio_state_changed = true;
	}
	tooltip("Swap width:height of the chosen ratio");
	if (ratio_state_changed) {
		if (aspect_ratio_selected ==
		    (int)ARR_LEN(items_aspect_ratio) - 1 && idx == 0) {
			video_config.aspect_ratio = (ImVec2){0, 0};
		} else {
			ImVec2 ratio;
			sscanf(combo_box_item[idx][aspect_ratio_selected],
			       "%f:%f", &ratio.x, &ratio.y);
			video_config.aspect_ratio = ratio;
		}
	}
	igSpacing();
#if 0
	igCheckbox("Scale", (bool *)&scale_enabled);
	tooltip("Resize the video to a target resolution");
	if (scale_enabled) {
		igCheckbox("Keep aspect ratio", (bool *)&scale_keep_aspect);
		tooltip("Height is derived from width to preserve the original "
			"ratio");
		float half = (igGetContentRegionAvail().x - spacing) / 2.0f;
		igSetNextItemWidth(half);
		igInputInt("##scale_w", &scale_w, 0, 0, 0);
		tooltip("Output width in pixels");
		if (!scale_keep_aspect) {
			igSameLine(0.0f, -1.0f);
			igSetNextItemWidth(half);
			igInputInt("##scale_h", &scale_h, 0, 0, 0);
			tooltip("Output height in pixels");
		}
		if (scale_w < 2)
			scale_w = 2;
		if (scale_h < 2)
			scale_h = 2;
	}
#endif
	igEndChild();
	if (do_reset) {
		g_trim_start = 0.0f;
		g_trim_end = 0.0f;
	}
	float tl_dur = vp ? (float)vp_engine_duration(vp->eng) : 0.0f;
	if (tl_dur <= 0.0f)
		tl_dur = 1.0f;
	if (g_trim_end <= 0.0f || g_trim_end > tl_dur)
		g_trim_end = tl_dur;
	if (g_trim_start < 0.0f || g_trim_start >= g_trim_end)
		g_trim_start = 0.0f;
	int tl_drag = 0;
	float tl_scrub = 0.0f;
	TimelineTrimWidget("##tl", &g_trim_start, &g_trim_end, tl_dur,
			   (ImVec2){igGetContentRegionAvail().x, 46.0f},
			   &tl_drag, &tl_scrub, should_trim);
	if (vp) {
		static int tl_was_dragging = 0;
		static int tl_was_playing = 0;
		static double tl_last_seek_t = -1.0;
		static float tl_last_sent = -1.0f;
		if (tl_drag && !tl_was_dragging) {
			tl_was_playing = vp_engine_is_playing(vp->eng) ? 1 : 0;
			if (tl_was_playing)
				vp_engine_pause(vp->eng);
			vp_engine_scrub_begin(vp->eng);
			tl_last_seek_t = -1.0;
			tl_last_sent = -1.0f;
		}
		if (tl_drag) {
			double now = glfwGetTime();
			if (tl_scrub != tl_last_sent &&
			    (tl_last_seek_t < 0.0 ||
			     now - tl_last_seek_t >= 0.04)) {
				vp_engine_seek(vp->eng, tl_scrub, false);
				tl_last_sent = tl_scrub;
				tl_last_seek_t = now;
			}
		}
		if (!tl_drag && tl_was_dragging) {
			vp_engine_scrub_end(vp->eng);
			if (tl_last_sent >= 0.0f)
				vp_engine_seek(vp->eng, tl_last_sent, !tl_was_playing);
			if (tl_was_playing)
				vp_engine_play(vp->eng);
		}
		tl_was_dragging = tl_drag;
	}
#if 1
	igBeginGroup();
	{
		const float width = igGetContentRegionAvail().x;

	igBeginDisabled(video_config.mute);	
		if(should_trim)
			AudioTracksTimeline(width, g_trim_start, g_trim_end, tl_dur);
		else
			AudioTracksTimeline(width, 0.0f, tl_dur, tl_dur);
	}
	igEndDisabled();

	if (video_config.mute)
		memset(audio_removed, 1, sizeof(audio_removed));
	render_tools();
	igEndGroup();
#endif
	igBeginGroup();
	/* Quick Save / Browse / Output Folder now live inside the dedicated
	   Render / Export modal so the progress bar and Cancel button never clip. */
	/* Apply preview filters only when the user is NOT mid-interaction.
	   Dragging a crop/scale slider changes values every frame; rebuilding
	   the filtergraph and re-seeking on every one of those frames floods
	   the engine and freezes the preview (the "crop hangs the player" bug).
	   Compare against the LAST APPLIED state and commit once interaction
	   settles, so a slider applies on release. */
	static VideoConfig applied_cfg;
	static int applied_init = 0;
	if (do_reset)
		applied_init = 0;
	static int applied_crop_en = 0;
	static int a_sc_en = 0, a_sc_w = 0, a_sc_h = 0, a_sc_ka = 1;
	(void)cfg_before;
	(void)crop_before;
	(void)cl0;
	(void)ct0;
	(void)cr0;
	(void)cb0;
	if (!applied_init) {
		applied_cfg = video_config;
		applied_crop_en = crop_enabled;
		a_sc_en = scale_enabled;
		a_sc_w = scale_w;
		a_sc_h = scale_h;
		a_sc_ka = scale_keep_aspect;
		applied_init = 1;
	}
	int changed =
	    memcmp(&applied_cfg, &video_config, sizeof(VideoConfig)) != 0 ||
	    applied_crop_en != crop_enabled ||
	    a_sc_en != scale_enabled || a_sc_w != scale_w ||
	    a_sc_h != scale_h || a_sc_ka != scale_keep_aspect;
	if ((changed && !igIsAnyItemActive()) || preview_dirty) {
		preview_dirty = 0;
		if (changed) undo_push_state();
		applied_cfg = video_config;
		applied_crop_en = crop_enabled;
		a_sc_en = scale_enabled;
		a_sc_w = scale_w;
		a_sc_h = scale_h;
		a_sc_ka = scale_keep_aspect;
		rebuild_preview_filters();
	}

	if (g_export_trigger) {
		g_export_trigger = false;
		if (vp && current_video_path[0])
			render_modal_open();
	}

	if (export_active()) {
		double f = export_fraction();
		double el = export_elapsed_sec();
		double eta = export_eta_sec();
		char el_s[24], eta_s[24], pct_s[16], ov[96];
		format_mmss(el, el_s, sizeof(el_s));
		if (f < 0.10)
			snprintf(pct_s, sizeof(pct_s), "%.1f%%", f * 100.0);
		else
			snprintf(pct_s, sizeof(pct_s), "%d%%", (int)(f * 100.0 + 0.5));
		if (eta >= 0.0) {
			format_mmss(eta, eta_s, sizeof(eta_s));
			snprintf(ov, sizeof(ov), "%s  |  %s elapsed  |  ETA %s", pct_s, el_s, eta_s);
		} else {
			snprintf(ov, sizeof(ov), "%s  |  %s elapsed", pct_s, el_s);
		}
		float det_w = 96.0f;
		float cancel_w = 90.0f;
		float bar_w = igGetContentRegionAvail().x - det_w - cancel_w - spacing * 2.0f;
		if (bar_w < 120.0f) bar_w = 120.0f;
		igProgressBar((float)f, (ImVec2){bar_w, 34.0f}, ov);
		igSameLine(0.0f, spacing);
		if (igButton("Details", (ImVec2){det_w, 34.0f}))
			render_modal_open();
		igSameLine(0.0f, spacing);
		igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.danger);
		igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.danger_hover);
		if (igButton("Cancel", (ImVec2){cancel_w, 34.0f}))
			export_request_cancel();
		igPopStyleColor(2);
		tooltip("Cancel export and delete temporary output");
	} else {
		bool can_render = (vp != NULL && current_video_path[0] != '\0');
		igBeginDisabled(!can_render);
		igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.accent);
		igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.accent_hover);
		if (igButton("Export video...", (ImVec2){-FLT_MIN, 34.0f})) {
			render_modal_open();
		}
		igPopStyleColor(2);
		igEndDisabled();
		if (!can_render)
			tooltip("Load a video first to export");
		else
			tooltip("Configure resolution, location, codec & export (Ctrl+Enter)");
	}

	igEndGroup();
}
typedef enum { IMAGE, VIDEO, UNKNOWN } FileType;
FileType check_file_type(const char *path)
{
	unsigned char b[16];
	FILE *f = fopen(path, "rb");
	if (!f)
		return UNKNOWN;
	int n = fread(b, 1, 16, f);
	fclose(f);
	if (n < 4)
		return UNKNOWN;
	if (b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF)
		return IMAGE;
	if (b[0] == 0x89 && b[1] == 0x50 && b[2] == 0x4E && b[3] == 0x47)
		return IMAGE;
	if (b[0] == 0x47 && b[1] == 0x49 && b[2] == 0x46)
		return IMAGE;
	if (b[0] == 0x42 && b[1] == 0x4D)
		return IMAGE;
	if (n >= 12 && memcmp(b + 8, "WEBP", 4) == 0)
		return IMAGE;
	// MP4, MOV, M4V, 3GP, 3G2, F4V (ftyp box)
	if (n >= 8 && memcmp(b + 4, "ftyp", 4) == 0)
		return VIDEO;
	// MKV, WEBM (EBML)
	if (b[0] == 0x1A && b[1] == 0x45 && b[2] == 0xDF && b[3] == 0xA3)
		return VIDEO;
	// AVI, WAV (RIFF)
	if (b[0] == 0x52 && b[1] == 0x49 && b[2] == 0x46 && b[3] == 0x46)
		return VIDEO;
	// FLV
	if (b[0] == 0x46 && b[1] == 0x4C && b[2] == 0x56)
		return VIDEO;
	// MPEG-1, MPEG-2 (PS)
	if (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x01 && b[3] == 0xBA)
		return VIDEO;
	if (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x01 && b[3] == 0xB3)
		return VIDEO;
	// MPEG-TS
	if (b[0] == 0x47)
		return VIDEO;
	// WMV, ASF
	if (b[0] == 0x30 && b[1] == 0x26 && b[2] == 0xB2 && b[3] == 0x75 &&
	    b[4] == 0x8E && b[5] == 0x66 && b[6] == 0xCF && b[7] == 0x11)
		return VIDEO;
	// OGG (OGV, OGX)
	if (b[0] == 0x4F && b[1] == 0x67 && b[2] == 0x67 && b[3] == 0x53)
		return VIDEO;
	// RealMedia (.rm, .rmvb)
	if (b[0] == 0x2E && b[1] == 0x52 && b[2] == 0x4D && b[3] == 0x46)
		return VIDEO;
	// DivX/Xvid (VOB)
	if (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x01 && b[3] == 0xE0)
		return VIDEO;
	// Matroska segment
	if (b[0] == 0x1A && b[1] == 0x45 && b[2] == 0xDF && b[3] == 0xA3)
		return VIDEO;
	// MPEG-4 Part 2 (raw)
	if (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x00 && b[3] == 0x01)
		return VIDEO;
	// DPX
	if ((b[0] == 0x53 && b[1] == 0x44 && b[2] == 0x50 && b[3] == 0x58) ||
	    (b[0] == 0x58 && b[1] == 0x50 && b[2] == 0x44 && b[3] == 0x53))
		return VIDEO;
	// MXF
	if (b[0] == 0x06 && b[1] == 0x0E && b[2] == 0x2B && b[3] == 0x34 &&
	    b[4] == 0x02 && b[5] == 0x05 && b[6] == 0x01 && b[7] == 0x01)
		return VIDEO;
	// NUT
	if (b[0] == 0xF9 && b[1] == 0x52 && b[2] == 0x9A && b[3] == 0x01)
		return VIDEO;
	// GXF
	if (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x00 && b[3] == 0x00 &&
	    b[4] == 0x01 && b[5] == 0xBC)
		return VIDEO;
	// LXF
	if (b[0] == 0x4C && b[1] == 0x58 && b[2] == 0x46 && b[3] == 0x20)
		return VIDEO;
	// AIFF (used with video in some containers)
	if (b[0] == 0x46 && b[1] == 0x4F && b[2] == 0x52 && b[3] == 0x4D &&
	    b[8] == 0x41 && b[9] == 0x49 && b[10] == 0x46 && b[11] == 0x46)
		return VIDEO;
	// IVF (VP8/VP9 raw)
	if (b[0] == 0x44 && b[1] == 0x4B && b[2] == 0x49 && b[3] == 0x46)
		return VIDEO;
	// H.264/H.265 Annex B raw
	if (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x00 && b[3] == 0x01 &&
	    (b[4] == 0x67 || b[4] == 0x40))
		return VIDEO;
	return UNKNOWN;
}
void refresh_video_info(void)
{
	if (!vp)
		return;
	VPMediaInfo mi;
	vp_engine_get_info(vp->eng, &mi);
	src_width = mi.src_width;
	src_height = mi.src_height;
	src_duration = mi.duration;
	has_audio_src = mi.has_audio;
	audio_track_count = vp_engine_audio_tracks(vp->eng, audio_tracks, 32);
	aw_begin(current_video_path, audio_tracks, audio_track_count);
	ts_begin(current_video_path);
	if (src_width > 0 && src_height > 0) {
		ImVec2 ratio =
		    get_aspect_ratio((ImVec2){src_width, src_height});
		snprintf(original_aspect_ratio, sizeof(original_aspect_ratio),
			 "%d:%d", (int)ratio.x, (int)ratio.y);
		snprintf(original_aspect_ratio_reverse,
			 sizeof(original_aspect_ratio_reverse), "%d:%d",
			 (int)ratio.y, (int)ratio.x);
	}
}


void reset_edit_state(void)
{
	video_config = (VideoConfig){0};
	crop_enabled = 0;
	crop_l = crop_t = 0.0f;
	crop_r = crop_b = 1.0f;
	scale_enabled = 0;
	scale_w = 1280;
	scale_h = 720;
	scale_keep_aspect = 1;
	add_thumbnail_path[0] = 0;
	add_subtitle_path[0] = 0;
	ve_copy(add_subtitle_lang, sizeof(add_subtitle_lang), "und");
	remove_sub_enabled = 0;
	remove_sub_index = 0;
	memset(audio_removed, 0, sizeof(audio_removed));
	wave_tex_reset();
	ts_tex_reset();
	preview_dirty = 1;
	app_reset_seq++; /* tells render_single_click_items to reset its statics
			  */
}
void populate_user_thumbnail(const char *path) { (void)path; }


void drop_callback(GLFWwindow *window, int count, const char **paths)
{
	(void)window;
	if (count > 1) {
		int added = 0;
		const char *out_dir_use = g_prefs.quick_save ? "" : g_prefs.last_out_dir;
		ExportRequest req;
		memset(&req, 0, sizeof(req));
		req.crf = -1;
		ve_copy(req.vcodec, sizeof(req.vcodec),
			ve_hw_pick_video_codec(g_prefs.hw_accel, false));
		req.force_transcode = 0;
		for (int i = 0; i < count; i++) {
			if (paths[i] && os_isfile(paths[i]) && os_exists(paths[i]) &&
			    check_file_type(paths[i]) == VIDEO) {
				if (bq_add(paths[i], out_dir_use, &req) > 0)
					added++;
			}
		}
		static char qmsg[128];
		snprintf(qmsg, sizeof(qmsg),
			 "Added %d video(s) to the Batch Processing Queue.\nOpen the Convert tab to start the batch.",
			 added);
		error_title = "Batch Queue Updated";
		error_message = qmsg;
		return;
	}
	if (!os_isfile(paths[0]) || !os_exists(paths[0])) {
		goto cleanup;
	}
	switch (check_file_type(paths[0])) {
	case IMAGE: {
		populate_user_thumbnail(paths[0]);
		return;
	}
	case VIDEO: {
		if (export_active()) {
			error_title = "Export in progress";
			error_message = "Finish or cancel the current export "
					"before loading a new file.";
			return;
		}
		ve_copy(current_video_path, sizeof(current_video_path),
			paths[0]);
		if (vp)
			vp_destroy(vp);
		vp = vp_create(paths[0], 1);
		reset_edit_state();
		refresh_video_info();
		if (vp) {
			vp_engine_pause(vp->eng);
			vp_engine_seek(vp->eng, 0.0,
				       true); /* show first frame, paused */
		}
		return;
	}
	case UNKNOWN:
	default:
		break;
	}
cleanup:
	error_message = "File not supported";
}


static void format_mmss(double sec, char *out, size_t cap)
{
	if (sec < 0.0) sec = 0.0;
	int s = (int)(sec + 0.5);
	int h = s / 3600;
	int m = (s % 3600) / 60;
	int r = s % 60;
	if (h > 0)
		snprintf(out, cap, "%d:%02d:%02d", h, m, r);
	else
		snprintf(out, cap, "%02d:%02d", m, r);
}

static void open_video_dialog(void)
{
	const char *f = tinyfd_openFileDialog("Open Video File", "", 0, NULL, NULL, 0);
	if (f)
		drop_callback(window, 1, &f);
}

static void render_remove_video_popup(void)
{
	if (g_confirm_remove_popup) {
		igOpenPopup_Str("Remove Video?", 0);
		g_confirm_remove_popup = false;
	}
	ImGuiViewport *mv = igGetMainViewport();
	ImVec2 center = {mv->WorkPos.x + mv->WorkSize.x * 0.5f,
			 mv->WorkPos.y + mv->WorkSize.y * 0.5f};
	igSetNextWindowPos(center, ImGuiCond_Always, (ImVec2){0.5f, 0.5f});
	if (igBeginPopupModal("Remove Video?", NULL, ImGuiWindowFlags_AlwaysAutoResize)) {
		igTextUnformatted("Close the current video and discard unsaved edit settings?", NULL);
		igSpacing();
		igPushStyleColor_Vec4(ImGuiCol_Button, g_theme.danger);
		igPushStyleColor_Vec4(ImGuiCol_ButtonHovered, g_theme.danger_hover);
		if (igButton("Remove", (ImVec2){110, 0})) {
			if (vp) {
				vp_destroy(vp);
				vp = NULL;
			}
			current_video_path[0] = '\0';
			reset_edit_state();
			igCloseCurrentPopup();
		}
		igPopStyleColor(2);
		igSameLine(0, 8);
		if (igButton("Cancel", (ImVec2){110, 0})) {
			igCloseCurrentPopup();
		}
		igEndPopup();
	}
}

#include "ui/ui_undo.h"

void handle_shortcut()
{
	/* Don't fire app shortcuts while the user is actively rebinding a key. */
	if (g_kb_capturing >= 0) {
		kb_poll_capture();
		return;
	}

	if (kb_pressed(ACT_OPEN)) {
		open_video_dialog();
		return;
	}
	if (kb_pressed(ACT_UNDO)) {
		undo_step();
		return;
	}
	if (kb_pressed(ACT_REDO)) {
		redo_step();
		return;
	}
	if (kb_pressed(ACT_EXPORT)) {
		if (vp && !export_active()) g_export_trigger = true;
		return;
	}
	if (igIsKeyPressed_Bool(ImGuiKey_Escape, false)) {
		if (crop_enabled) crop_enabled = 0;
		return;
	}
	if (!vp) return;

	if (kb_pressed(ACT_PLAY_PAUSE)) {
		if (vp_engine_is_playing(vp->eng))
			vp_engine_pause(vp->eng);
		else
			vp_engine_play(vp->eng);
	} else if (kb_pressed(ACT_MUTE)) {
		video_config.mute = !video_config.mute;
	} else if (kb_pressed(ACT_STEP_BACK_SEC)) {
		double t = vp_engine_position(vp->eng) - 1.0;
		if (t < 0.0) t = 0.0;
		vp_engine_seek(vp->eng, t, true);
	} else if (kb_pressed(ACT_STEP_FWD_SEC)) {
		double dur = vp_engine_duration(vp->eng);
		double t = vp_engine_position(vp->eng) + 1.0;
		if (dur > 0.0 && t > dur) t = dur;
		vp_engine_seek(vp->eng, t, true);
	} else if (kb_pressed(ACT_STEP_BACK)) {
		vp_engine_step(vp->eng, -1);
	} else if (kb_pressed(ACT_STEP_FWD)) {
		vp_engine_step(vp->eng, 1);
	} else if (kb_pressed(ACT_SHUTTLE_BACK)) {
		double r = vp_engine_get_rate(vp->eng) - 0.5;
		if (r < 0.25) {
			vp_engine_pause(vp->eng);
			vp_engine_set_rate(vp->eng, 1.0);
		} else {
			vp_engine_set_rate(vp->eng, r);
			vp_engine_play(vp->eng);
		}
	} else if (kb_pressed(ACT_SHUTTLE_STOP)) {
		vp_engine_pause(vp->eng);
		vp_engine_set_rate(vp->eng, 1.0);
	} else if (kb_pressed(ACT_SHUTTLE_FWD)) {
		if (!vp_engine_is_playing(vp->eng)) {
			vp_engine_set_rate(vp->eng, 1.0);
			vp_engine_play(vp->eng);
		} else {
			double r = vp_engine_get_rate(vp->eng) + 0.5;
			if (r > 4.0) r = 4.0;
			vp_engine_set_rate(vp->eng, r);
		}
	} else if (kb_pressed(ACT_TRIM_IN)) {
		float pos = (float)vp_engine_position(vp->eng);
		float dur = (float)vp_engine_duration(vp->eng);
		if (dur <= 0.0f) dur = 1.0f;
		should_trim = true;
		if (pos >= 0.0f && pos < (g_trim_end > 0.0f ? g_trim_end : dur)) {
			g_trim_start = pos;
			undo_push_state();
		}
	} else if (kb_pressed(ACT_TRIM_OUT)) {
		float pos = (float)vp_engine_position(vp->eng);
		float dur = (float)vp_engine_duration(vp->eng);
		if (dur <= 0.0f) dur = 1.0f;
		should_trim = true;
		if (pos > g_trim_start && pos <= dur) {
			g_trim_end = pos;
			undo_push_state();
		}
	} else if (kb_pressed(ACT_TOGGLE_TRIM)) {
		should_trim = !should_trim;
		undo_push_state();
	} else if (kb_pressed(ACT_TOGGLE_CROP)) {
		crop_enabled = crop_enabled ? 0 : 1;
		undo_push_state();
	} else if (kb_pressed(ACT_ROTATE_CW)) {
		video_config.rotate = (video_config.rotate + 90) % 360;
		preview_dirty = 1;
		undo_push_state();
	}
}

#include "ui/ui_tabs.h"
#include "ui/ui_render_modal.h"

static void vpt_glfw_error_cb(int code, const char *desc)
{
	fprintf(stderr, "GLFW error %d: %s\n", code, desc ? desc : "(unknown)");
}

int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;
	ui_prefs_load(&g_prefs);
	kb_load();

	glfwSetErrorCallback(vpt_glfw_error_cb);
	if (!glfwInit()) {
		fprintf(stderr, "glfwInit failed!\n");
		return -1;
	}
#if __APPLE__
	const char *glsl_version = "#version 150";
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
#else
	const char *glsl_version = "#version 130";
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
#endif
	glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
	float main_scale = ImGui_ImplGlfw_GetContentScaleForMonitor(
	    glfwGetPrimaryMonitor());
	if (main_scale <= 0.0f) main_scale = 1.0f;

	window = glfwCreateWindow(g_prefs.win_w, g_prefs.win_h, APP_TITLE, NULL, NULL);
#if !defined(__APPLE__)
	if (!window) {
		/* Fallback for drivers/VMs that don't expose OpenGL 3.2 Core. */
		glfwDefaultWindowHints();
		glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
		glsl_version = "#version 120";
		window = glfwCreateWindow(g_prefs.win_w, g_prefs.win_h, APP_TITLE, NULL, NULL);
	}
#endif
	if (!window) {
		printf("Failed to create window! Terminating!\n");
		glfwTerminate();
		return -1;
	}

	/* Free-resize window with sensible minimum (no locked 16:9 ratio). */
	glfwSetWindowSizeLimits(window, 860, 580, GLFW_DONT_CARE, GLFW_DONT_CARE);
	glfwMakeContextCurrent(window);
	gladLoadGL(glfwGetProcAddress);

	glfwSwapInterval(1);
	igCreateContext(NULL);
	ImGuiIO *ioptr = igGetIO();
	static char g_imgui_ini_path[OS_PATHMAX];
	vpt_data_path(g_imgui_ini_path, sizeof(g_imgui_ini_path), "imgui.ini");
	ioptr->IniFilename = g_imgui_ini_path;
	/* Keyboard navigation takes priority over conflicting playback shortcuts. */
	ioptr->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	ImGuiStyle *style = igGetStyle();
	/* Single clean DPI scaling path (avoids mixed double-scaling on multi-monitor). */
	ImGuiStyle_ScaleAllSizes(style, main_scale);
	style->FontScaleDpi = main_scale;

	ImGui_ImplGlfw_InitForOpenGL(window, true);
	ImGui_ImplOpenGL3_Init(glsl_version);
	ui_apply_theme(g_prefs.dark_mode, window);

	char log_path[OS_PATHMAX];
	vpt_data_path(log_path, sizeof(log_path), "vpt_log.txt");
	logger_init(&logger, log_path);
	logger.min_level = g_prefs.log_level;
	log_info(&logger, "Starting %s v%s", APP_TITLE, APP_VERSION);

	const float ui_font_size = 16.0f;
	const float icon_font_size = ui_font_size * 0.78f;

	bool loaded_ui_font = false;
#if defined(_WIN32)
	const char *font_candidates[] = {
		"C:\\Windows\\Fonts\\segoeui.ttf",
		"C:\\Windows\\Fonts\\arial.ttf",
		NULL
	};
#elif defined(__APPLE__)
	const char *font_candidates[] = {
		"/System/Library/Fonts/SFNS.ttf",
		"/System/Library/Fonts/Helvetica.ttc",
		NULL
	};
#else
	const char *font_candidates[] = {
		"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
		"/usr/share/fonts/TTF/DejaVuSans.ttf",
		NULL
	};
#endif
	for (int fi = 0; font_candidates[fi]; fi++) {
		if (os_exists(font_candidates[fi])) {
			ImFontConfig *fc = ImFontConfig_ImFontConfig();
			fc->PixelSnapH = true;
			if (ImFontAtlas_AddFontFromFileTTF(ioptr->Fonts, font_candidates[fi],
							   ui_font_size, fc, NULL)) {
				loaded_ui_font = true;
				ImFontConfig_destroy(fc);
				break;
			}
			ImFontConfig_destroy(fc);
		}
	}
	if (!loaded_ui_font) {
		ImFontConfig *font_cfg = ImFontConfig_ImFontConfig();
		font_cfg->SizePixels = ui_font_size;
		ImFontAtlas_AddFontDefault(ioptr->Fonts, font_cfg);
		ImFontConfig_destroy(font_cfg);
	}

	ImFontConfig *icon_cfg = ImFontConfig_ImFontConfig();
	icon_cfg->MergeMode = true;
	icon_cfg->PixelSnapH = true;
	icon_cfg->GlyphOffset.y = 0.5f;
	icon_cfg->GlyphMinAdvanceX = icon_font_size;
	icon_cfg->FontDataOwnedByAtlas = false;
	icon_font = ImFontAtlas_AddFontFromMemoryTTF(ioptr->Fonts, icomoon_ttf,
						     icomoon_ttf_len, icon_font_size,
						     icon_cfg, NULL);
	ImFontConfig_destroy(icon_cfg);

	/* Standalone un-merged icon font for large square buttons so glyphs never
	   inherit Segoe UI's baseline/metrics or get clipped at top/bottom. */
	ImFontConfig *big_icon_cfg = ImFontConfig_ImFontConfig();
	big_icon_cfg->MergeMode = false;
	big_icon_cfg->PixelSnapH = true;
	big_icon_cfg->FontDataOwnedByAtlas = false;
	icon_font_big = ImFontAtlas_AddFontFromMemoryTTF(ioptr->Fonts, icomoon_ttf,
							 icomoon_ttf_len, 48.0f,
							 big_icon_cfg, NULL);
	ImFontConfig_destroy(big_icon_cfg);

	undo_push_state();
	ve_hw_probe_all();
	bq_init();
	glfwSetDropCallback(window, drop_callback);
	if (vp) {
		vp_engine_pause(vp->eng);
		vp_engine_seek(vp->eng, 0.0, true);
	}

	while (!glfwWindowShouldClose(window)) {
		glfwPollEvents();
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplGlfw_NewFrame();
		igNewFrame();
		export_poll();
		if (!ioptr->WantTextInput)
			handle_shortcut();

		ImGuiViewport *viewport = igGetMainViewport();
		igSetNextWindowPos(viewport->Pos, ImGuiCond_Always, (ImVec2){0, 0});
		igSetNextWindowSize(viewport->Size, ImGuiCond_Always);
		{
			igBegin("main_window", NULL,
				ImGuiWindowFlags_NoResize |
				    ImGuiWindowFlags_NoCollapse |
				    ImGuiWindowFlags_NoTitleBar);
			if (igBeginTabBar("Tabs", 0)) {
				if (igBeginTabItem("Editor", NULL, 0)) {
					/* Top action bar */
					if (igButton(i_folder_open " Open", (ImVec2){0, 0}))
						open_video_dialog();
					tooltip("Open video file (Ctrl+O)");
					igSameLine(0, 6);
					igBeginDisabled(!undo_can());
					if (igButton("Undo", (ImVec2){0, 0})) undo_step();
					igEndDisabled();
					tooltip("Undo last edit (Ctrl+Z)");
					igSameLine(0, 4);
					igBeginDisabled(!redo_can());
					if (igButton("Redo", (ImVec2){0, 0})) redo_step();
					igEndDisabled();
					tooltip("Redo edit (Ctrl+Y)");
					igSameLine(0, 6);
					igBeginDisabled(!vp);
					if (igButton("Reset All", (ImVec2){0, 0})) {
						reset_edit_state();
						undo_push_state();
					}
					igEndDisabled();
					tooltip("Reset all edit settings");

					if (vp && src_width > 0 && src_height > 0) {
						igSameLine(0, 14);
						int out_w = scale_enabled ? scale_w : src_width;
						int out_h = scale_enabled ? scale_h : src_height;
						if (out_w > src_width || out_h > src_height) {
							igTextColored(g_theme.warning,
								      "%dx%d -> %dx%d (upscaling)",
								      src_width, src_height, out_w, out_h);
						} else {
							igTextColored(g_theme.text_muted,
								      "%dx%d -> %dx%d",
								      src_width, src_height, out_w, out_h);
						}
					}

					float theme_btn_w = 88.0f;
					float avail_top = igGetWindowWidth() - style->WindowPadding.x - theme_btn_w;
					igSameLine(avail_top, 0.0f);
					if (igButton(g_prefs.dark_mode ? "Light" : "Dark", (ImVec2){theme_btn_w, 0})) {
						g_prefs.dark_mode = !g_prefs.dark_mode;
						ui_apply_theme(g_prefs.dark_mode, window);
					}
					tooltip("Toggle Light / Dark theme");
					igSeparator();

					igBeginChild_Str("##editor_content", (ImVec2){0, 0}, ImGuiChildFlags_None, 0);
					ImVec2 avail = igGetContentRegionAvail();
					if (!vp) {
						vp_render(NULL, avail.x, avail.y > 180.0f ? avail.y - 4.0f : 180.0f);
					} else {
					float side_w = avail.x * 0.25f;
					if (side_w < 260.0f) side_w = 260.0f;
					if (side_w > 460.0f) side_w = 460.0f;
					float prev_w = avail.x - side_w - style->ItemSpacing.x;
					if (prev_w < 260.0f) prev_w = 260.0f;

					/* Account for REAL height of player transport controls & attachment
					   chips when a video is loaded so the Render bar NEVER hides below
					   the window edge. */
					float player_ctrl_h = vp ? 72.0f : 0.0f;
					float tools_h = vpt_tools_row_h(viewport->WorkSize.y) + TOOLS_LABEL_H + 4.0f;
					int vis_audio = audio_track_count > 3 ? 3 : audio_track_count;
					float audio_h = (vis_audio > 0) ? (vis_audio * (AUDIO_TL_ROW_H + 8.0f) + 8.0f) : 28.0f;
					int n_attach = (add_thumbnail_path[0] ? 1 : 0)
						     + (add_subtitle_path[0] ? 1 : 0)
						     + (remove_sub_enabled ? 1 : 0);
					float attach_h = n_attach > 0 ? (n_attach * 32.0f + 8.0f) : 0.0f;
					float tl_h = 46.0f;
					float export_h = 44.0f;
					float bottom_h = player_ctrl_h + tl_h + audio_h + tools_h + attach_h + export_h + style->ItemSpacing.y * 6.0f + 12.0f;
					float prev_h = avail.y - bottom_h;
					if (prev_h < 180.0f) prev_h = 180.0f;

					igBeginGroup();
					vp_render(vp, prev_w, prev_h);
					igEndGroup();
					igSameLine(0.0f, -1.0f);
					igBeginDisabled(!vp);
					render_single_click_items((ImVec2){side_w, prev_h + player_ctrl_h});
					igEndDisabled();
					if (crop_enabled && g_preview_has_img) {
						ImVec2 save = igGetCursorScreenPos();
						crop_widget(
						    g_preview_img_min,
						    (ImVec2){g_preview_img_max.x - g_preview_img_min.x,
							     g_preview_img_max.y - g_preview_img_min.y},
						    g_preview_angle,
						    g_preview_box_min,
						    g_preview_box_max, false);
						igSetCursorScreenPos(save);
					}
					}
					igEndChild();
					igEndTabItem();
				}

				if (igBeginTabItem("Convert", NULL, 0)) {
					render_tab_convert();
					igEndTabItem();
				}
				if (igBeginTabItem("Repair", NULL, 0)) {
					render_tab_repair();
					igEndTabItem();
				}
				if (igBeginTabItem(i_vpu_icon_settings " Settings", NULL, 0)) {
					render_tab_settings();
					igEndTabItem();
				}
				if (igBeginTabItem(i_info " Info", NULL, 0)) {
					render_tab_info();
					igEndTabItem();
				}
				igEndTabBar();
			}
			render_remove_video_popup();
			render_modal_draw();
			error_dialog_render();
			igEnd();
		}
		igRender();
		glfwMakeContextCurrent(window);
		glViewport(0, 0, (int)ioptr->DisplaySize.x, (int)ioptr->DisplaySize.y);
		glClearColor(g_theme.clear_color.x, g_theme.clear_color.y,
			     g_theme.clear_color.z, g_theme.clear_color.w);
		glClear(GL_COLOR_BUFFER_BIT);
		ImGui_ImplOpenGL3_RenderDrawData(igGetDrawData());
		glfwSwapBuffers(window);
	}

	/* Clean shutdown: persist window size/prefs and cancel active export cleanly. */
	int ww = 0, wh = 0;
	glfwGetWindowSize(window, &ww, &wh);
	if (ww >= 800 && wh >= 560) {
		g_prefs.win_w = ww;
		g_prefs.win_h = wh;
	}
	ui_prefs_save(&g_prefs);
	kb_save();
	bq_shutdown();
	export_repair_shutdown();
	export_shutdown();
	ts_stop();
	aw_stop();
	if (vp) {
		vp_destroy(vp);
		vp = NULL;
	}
	logger_close(&logger);
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplGlfw_Shutdown();
	igDestroyContext(NULL);
	glfwDestroyWindow(window);
	glfwTerminate();
	return 0;
}
