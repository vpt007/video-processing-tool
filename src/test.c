#ifndef VPT_CROP_WIDGET_C
#define VPT_CROP_WIDGET_C

/* Interactive crop rectangle overlay drawn over the video preview image.
 * Mutates global normalized bounds crop_l, crop_t, crop_r, crop_b in [0, 1]. */
static void crop_widget(ImVec2 img_min, ImVec2 img_size, float angle,
                        ImVec2 box_min, ImVec2 box_max, bool allow_rotate)
{
    (void)angle;
    (void)allow_rotate;

    if (img_size.x <= 2.0f || img_size.y <= 2.0f)
        return;

    ImDrawList *dl = igGetWindowDrawList();
    ImVec2 mouse = igGetMousePos();
    const float hr = 8.0f;
    const float min_frac = 0.05f;

    static int drag_mode = 0; /* 1=L, 2=R, 4=T, 8=B, 16=move */
    static ImVec2 drag_start_mouse = {0, 0};
    static float s_l = 0, s_t = 0, s_r = 1, s_b = 1;

    float x0 = img_min.x + crop_l * img_size.x;
    float y0 = img_min.y + crop_t * img_size.y;
    float x1 = img_min.x + crop_r * img_size.x;
    float y1 = img_min.y + crop_b * img_size.y;

    bool in_x = mouse.x >= x0 - hr && mouse.x <= x1 + hr;
    bool in_y = mouse.y >= y0 - hr && mouse.y <= y1 + hr;
    bool near_l = fabsf(mouse.x - x0) <= hr && in_y;
    bool near_r = fabsf(mouse.x - x1) <= hr && in_y;
    bool near_t = fabsf(mouse.y - y0) <= hr && in_x;
    bool near_b = fabsf(mouse.y - y1) <= hr && in_x;
    bool inside = mouse.x > x0 + hr && mouse.x < x1 - hr &&
                  mouse.y > y0 + hr && mouse.y < y1 - hr;

    int hover_mask = (near_l ? 1 : 0) | (near_r ? 2 : 0) |
                     (near_t ? 4 : 0) | (near_b ? 8 : 0);

    if (igIsMouseClicked_Bool(0, false)) {
        if (hover_mask) {
            drag_mode = hover_mask;
        } else if (inside) {
            drag_mode = 16;
        } else {
            drag_mode = 0;
        }
        if (drag_mode) {
            drag_start_mouse = mouse;
            s_l = crop_l; s_t = crop_t; s_r = crop_r; s_b = crop_b;
        }
    }
    if (igIsMouseReleased_Nil(0))
        drag_mode = 0;

    if (drag_mode && igIsMouseDown_Nil(0)) {
        float dx = (mouse.x - drag_start_mouse.x) / img_size.x;
        float dy = (mouse.y - drag_start_mouse.y) / img_size.y;
        if (drag_mode == 16) {
            float w = s_r - s_l;
            float h = s_b - s_t;
            float nl = fmaxf(0.0f, fminf(1.0f - w, s_l + dx));
            float nt = fmaxf(0.0f, fminf(1.0f - h, s_t + dy));
            crop_l = nl; crop_r = nl + w;
            crop_t = nt; crop_b = nt + h;
        } else {
            if (drag_mode & 1) crop_l = fmaxf(0.0f, fminf(s_r - min_frac, s_l + dx));
            if (drag_mode & 2) crop_r = fminf(1.0f, fmaxf(s_l + min_frac, s_r + dx));
            if (drag_mode & 4) crop_t = fmaxf(0.0f, fminf(s_b - min_frac, s_t + dy));
            if (drag_mode & 8) crop_b = fminf(1.0f, fmaxf(s_t + min_frac, s_b + dy));
        }
    }

    int cursor_mask = drag_mode ? drag_mode : hover_mask;
    if (cursor_mask == 1 || cursor_mask == 2)
        igSetMouseCursor(ImGuiMouseCursor_ResizeEW);
    else if (cursor_mask == 4 || cursor_mask == 8)
        igSetMouseCursor(ImGuiMouseCursor_ResizeNS);
    else if (cursor_mask == (1 | 4) || cursor_mask == (2 | 8))
        igSetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
    else if (cursor_mask == (2 | 4) || cursor_mask == (1 | 8))
        igSetMouseCursor(ImGuiMouseCursor_ResizeNESW);
    else if (cursor_mask == 16 || (drag_mode == 0 && inside))
        igSetMouseCursor(ImGuiMouseCursor_ResizeAll);

    x0 = img_min.x + crop_l * img_size.x;
    y0 = img_min.y + crop_t * img_size.y;
    x1 = img_min.x + crop_r * img_size.x;
    y1 = img_min.y + crop_b * img_size.y;

    ImDrawList_PushClipRect(dl, box_min, box_max, true);
    /* Dim outside crop region */
    ImU32 shade = IM_COL32(0, 0, 0, 140);
    ImDrawList_AddRectFilled(dl, img_min, (ImVec2){img_min.x + img_size.x, y0}, shade, 0, 0);
    ImDrawList_AddRectFilled(dl, (ImVec2){img_min.x, y1}, (ImVec2){img_min.x + img_size.x, img_min.y + img_size.y}, shade, 0, 0);
    ImDrawList_AddRectFilled(dl, (ImVec2){img_min.x, y0}, (ImVec2){x0, y1}, shade, 0, 0);
    ImDrawList_AddRectFilled(dl, (ImVec2){x1, y0}, (ImVec2){img_min.x + img_size.x, y1}, shade, 0, 0);

    /* Border + corner handles */
    ImDrawList_AddRect(dl, (ImVec2){x0, y0}, (ImVec2){x1, y1}, IM_COL32(66, 150, 250, 255), 0.0f, 2.0f, 0);
    ImVec2 corners[4] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
    for (int i = 0; i < 4; i++) {
        ImDrawList_AddRectFilled(dl, (ImVec2){corners[i].x - 5.0f, corners[i].y - 5.0f},
                                 (ImVec2){corners[i].x + 5.0f, corners[i].y + 5.0f},
                                 IM_COL32(255, 255, 255, 255), 2.0f, 0);
    }
    ImDrawList_PopClipRect(dl);
}

#endif /* VPT_CROP_WIDGET_C */
