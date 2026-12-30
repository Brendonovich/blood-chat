// Configures the Windows unified titlebar: keeps the host-drawn caption buttons over the top
// strip and lets the app mark its interactive controls as client hit-test rects.
#include <stddef.h>
#include <stdint.h>

extern void *blood_win_hwnd_for_host(uint64_t host);
extern uint32_t blood_win_set_titlebar(
    void *hwnd, float height_pt, uint32_t flags,
    const float *client_rects_xywh, uint32_t rect_count
);

uint32_t bc_win_set_titlebar(uint64_t host, float height_pt, const float *rects, size_t rect_count) {
    if (host == 0u || rect_count > 256u) return 0u;
    if (rect_count > 0u && rects == NULL) return 0u;
    void *hwnd = blood_win_hwnd_for_host(host);
    if (hwnd == NULL) return 0u;
    return blood_win_set_titlebar(hwnd, height_pt, 0u, rects, (uint32_t)rect_count);
}
