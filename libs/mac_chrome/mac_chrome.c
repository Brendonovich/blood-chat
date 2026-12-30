// Nudges the native macOS traffic lights to the vertical center of the custom title strip.
#include <CoreGraphics/CGGeometry.h>
#include <math.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdint.h>
#include <stdbool.h>

typedef unsigned long bc_uintptr;
typedef long bc_intptr;

static SEL bc_sel(const char *name) { return sel_registerName(name); }

extern void *NSWindowDidResizeNotification;

void bc_mac_align_traffic_lights(float center_from_top);
static void bc_install_resize_observer(void);

static void bc_window_resized(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    bc_mac_align_traffic_lights(18.0f);
}

static void bc_install_resize_observer(void) {
    static int installed = 0;
    if (installed) return;
    installed = 1;
    Class base = (Class)objc_getClass("NSObject");
    Class cls = objc_allocateClassPair(base, "BcChatWindowObserver", 0);
    if (!cls) return;
    class_addMethod(cls, bc_sel("windowResized:"), (IMP)bc_window_resized, "v@:@");
    objc_registerClassPair(cls);
    id obs = ((id (*)(id, SEL))objc_msgSend)((id)cls, bc_sel("new"));
    id center = ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSNotificationCenter"), bc_sel("defaultCenter"));
    if (center) {
        ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(center, bc_sel("addObserver:selector:name:object:"), obs, bc_sel("windowResized:"), NSWindowDidResizeNotification, (id)0);
    }
}


// ---------------------------------------------------------------------------
// Edge resize tracking without AppKit's modal live-resize loop.
//
// Blood's UI runner rebuilds the frame when draw reads the viewport, so while the user drags a
// window edge we want each step to return to the normal app loop (ticks, worker events, layout
// and redraw) instead of blocking in AppKit's modal tracking loop. Intercepting resize-edge
// mouse events in -[NSWindow sendEvent:] and applying setFrame:display: lets the host emit
// ordinary EV_RESIZE events through the normal poll loop.
// ---------------------------------------------------------------------------

static id bc_resize_window = nil;
static unsigned long bc_resize_edges = 0u;
static CGPoint bc_resize_start_pt = { 0.0, 0.0 };
static CGRect bc_resize_start_frame = { { 0.0, 0.0 }, { 0.0, 0.0 } };
static CGRect bc_resize_last_frame = { { 0.0, 0.0 }, { 0.0, 0.0 } };
static void (*bc_prev_send_event)(id, SEL, id) = NULL;

static const unsigned long BC_EDGE_LEFT = 1u;
static const unsigned long BC_EDGE_RIGHT = 2u;
static const unsigned long BC_EDGE_BOTTOM = 4u;
static const unsigned long BC_EDGE_TOP = 8u;
static const double BC_RESIZE_BORDER = 4.0;
static const double BC_RESIZE_CORNER = 16.0;
static const double BC_RESIZE_TOP_CORNER = 10.0;
static const double BC_RESIZE_OUTSIDE = 2.0;

static void bc_finish_resize(void) {
    if (bc_resize_window) {
        ((void (*)(id, SEL))objc_msgSend)(bc_resize_window, bc_sel("release"));
        bc_resize_window = nil;
    }
    bc_resize_edges = 0u;
}

// Use global screen coordinates rather than converting event.locationInWindow: when dragging the
// left or bottom edge, win.frame.origin moves on every step, so queued events recorded against the
// previous origin would double-count the delta and oscillate.
static CGPoint bc_event_screen_point(id win, id ev) {
    id ev_cls = (id)objc_getClass("NSEvent");
    if (ev_cls) {
        return ((CGPoint (*)(id, SEL))objc_msgSend)(ev_cls, bc_sel("mouseLocation"));
    }
    CGPoint loc = ((CGPoint (*)(id, SEL))objc_msgSend)(ev, bc_sel("locationInWindow"));
    return ((CGPoint (*)(id, SEL, CGPoint))objc_msgSend)(win, bc_sel("convertPointToScreen:"), loc);
}

// Swallow the rest of a queued drag batch so Blood's poll loop can return to the app loop and
// draw instead of spending a whole batch resizing the window ahead of the rendered frame.
// Returns the current global pointer point after draining.
static CGPoint bc_drain_pending_drags(id win, id fallback_ev) {
    id app_cls = (id)objc_getClass("NSApplication");
    id app = app_cls ? ((id (*)(id, SEL))objc_msgSend)(app_cls, bc_sel("sharedApplication")) : nil;
    id date_cls = (id)objc_getClass("NSDate");
    id str_cls = (id)objc_getClass("NSString");
    if (app && date_cls && str_cls) {
        id date = ((id (*)(id, SEL))objc_msgSend)(date_cls, bc_sel("distantPast"));
        id mode = ((id (*)(id, SEL, const char *))objc_msgSend)(str_cls, bc_sel("stringWithUTF8String:"), "NSDefaultRunLoopMode");
        if (date && mode) {
            SEL next_sel = bc_sel("nextEventMatchingMask:untilDate:inMode:dequeue:");
            for (unsigned i = 0u; i < 4096u; i++) {
                id next = ((id (*)(id, SEL, unsigned long, id, id, unsigned long))objc_msgSend)(
                    app, next_sel, (1UL << 6u), date, mode, 1UL);
                if (!next) break;
                fallback_ev = next;
            }
        }
    }
    return bc_event_screen_point(win, fallback_ev);
}

static void bc_apply_resize_to(CGPoint cur) {
    if (!bc_resize_window || bc_resize_edges == 0u) return;
    // Round to whole points so every applied resize matches the host's integer-point
    // sync_next_present check and skips sub-point frame churn.
    double dx = round(cur.x - bc_resize_start_pt.x);
    double dy = round(cur.y - bc_resize_start_pt.y);
    CGSize min_sz = ((CGSize (*)(id, SEL))objc_msgSend)(bc_resize_window, bc_sel("minSize"));
    double min_w = min_sz.width > 0.0 ? min_sz.width : 160.0;
    double min_h = min_sz.height > 0.0 ? min_sz.height : 120.0;
    CGRect f = bc_resize_start_frame;
    if ((bc_resize_edges & BC_EDGE_LEFT) != 0u) {
        double w = bc_resize_start_frame.size.width - dx;
        if (w < min_w) { w = min_w; dx = bc_resize_start_frame.size.width - min_w; }
        f.origin.x = bc_resize_start_frame.origin.x + dx;
        f.size.width = w;
    } else if ((bc_resize_edges & BC_EDGE_RIGHT) != 0u) {
        double w = bc_resize_start_frame.size.width + dx;
        f.size.width = w < min_w ? min_w : w;
    }
    if ((bc_resize_edges & BC_EDGE_BOTTOM) != 0u) {
        double h = bc_resize_start_frame.size.height - dy;
        if (h < min_h) { h = min_h; dy = bc_resize_start_frame.size.height - min_h; }
        f.origin.y = bc_resize_start_frame.origin.y + dy;
        f.size.height = h;
    } else if ((bc_resize_edges & BC_EDGE_TOP) != 0u) {
        double h = bc_resize_start_frame.size.height + dy;
        f.size.height = h < min_h ? min_h : h;
    }
    if (f.origin.x == bc_resize_last_frame.origin.x && f.origin.y == bc_resize_last_frame.origin.y
        && f.size.width == bc_resize_last_frame.size.width && f.size.height == bc_resize_last_frame.size.height) {
        return;
    }
    bc_resize_last_frame = f;
    // Keep the resize inside the open implicit CATransaction with display:NO so the host's
    // sync_next_present Metal drawable commits atomically instead of flashing a stale frame.
    id tx_cls = (id)objc_getClass("CATransaction");
    if (tx_cls) {
        ((void (*)(id, SEL, bool))objc_msgSend)(tx_cls, bc_sel("setDisableActions:"), true);
    }
    ((void (*)(id, SEL, CGRect, unsigned long))objc_msgSend)(
        bc_resize_window, bc_sel("setFrame:display:"), f, 0u);
}

static bool bc_begin_resize(id win, id ev) {
    if (!win || !ev) return false;
    unsigned long mask = ((unsigned long (*)(id, SEL))objc_msgSend)(win, bc_sel("styleMask"));
    if ((mask & 8u) == 0u) return false;
    if ((mask & 16384u) != 0u) return false;
    id sheet_parent = ((id (*)(id, SEL))objc_msgSend)(win, bc_sel("sheetParent"));
    if (sheet_parent) return false;
    CGRect f = ((CGRect (*)(id, SEL))objc_msgSend)(win, bc_sel("frame"));
    CGPoint p = bc_event_screen_point(win, ev);
    if (f.size.width < 10.0 || f.size.height < 10.0) return false;
    unsigned long edges = 0u;
    if (p.x >= f.origin.x - BC_RESIZE_OUTSIDE && p.x <= f.origin.x + BC_RESIZE_BORDER) edges |= BC_EDGE_LEFT;
    if (p.x >= f.origin.x + f.size.width - BC_RESIZE_BORDER && p.x <= f.origin.x + f.size.width + BC_RESIZE_OUTSIDE) edges |= BC_EDGE_RIGHT;
    if (p.y >= f.origin.y - BC_RESIZE_OUTSIDE && p.y <= f.origin.y + BC_RESIZE_BORDER) edges |= BC_EDGE_BOTTOM;
    if (p.y >= f.origin.y + f.size.height - BC_RESIZE_BORDER && p.y <= f.origin.y + f.size.height + BC_RESIZE_OUTSIDE) edges |= BC_EDGE_TOP;
    // Corners get a larger hit target because grabbing a window corner naturally lands a few
    // points inside the frame. Keep the top corners smaller so title-strip controls stay clickable.
    int near_l = p.x >= f.origin.x - BC_RESIZE_OUTSIDE && p.x <= f.origin.x + BC_RESIZE_CORNER;
    int near_r = p.x >= f.origin.x + f.size.width - BC_RESIZE_CORNER && p.x <= f.origin.x + f.size.width + BC_RESIZE_OUTSIDE;
    int near_b = p.y >= f.origin.y - BC_RESIZE_OUTSIDE && p.y <= f.origin.y + BC_RESIZE_CORNER;
    int near_tl = p.x >= f.origin.x - BC_RESIZE_OUTSIDE && p.x <= f.origin.x + BC_RESIZE_TOP_CORNER
        && p.y >= f.origin.y + f.size.height - BC_RESIZE_TOP_CORNER && p.y <= f.origin.y + f.size.height + BC_RESIZE_OUTSIDE;
    int near_tr = p.x >= f.origin.x + f.size.width - BC_RESIZE_TOP_CORNER && p.x <= f.origin.x + f.size.width + BC_RESIZE_OUTSIDE
        && p.y >= f.origin.y + f.size.height - BC_RESIZE_TOP_CORNER && p.y <= f.origin.y + f.size.height + BC_RESIZE_OUTSIDE;
    if (near_l && near_b) edges |= BC_EDGE_LEFT | BC_EDGE_BOTTOM;
    if (near_r && near_b) edges |= BC_EDGE_RIGHT | BC_EDGE_BOTTOM;
    if (near_tl) edges |= BC_EDGE_LEFT | BC_EDGE_TOP;
    if (near_tr) edges |= BC_EDGE_RIGHT | BC_EDGE_TOP;
    if (edges == 0u) return false;
    // Clicking an inactive edge should still bring the window forward.
    ((void (*)(id, SEL, id))objc_msgSend)(win, bc_sel("makeKeyAndOrderFront:"), (id)0);
    ((id (*)(id, SEL))objc_msgSend)(win, bc_sel("retain"));
    bc_resize_window = win;
    bc_resize_edges = edges;
    bc_resize_start_pt = p;
    bc_resize_start_frame = f;
    bc_resize_last_frame = f;
    return true;
}

static void bc_window_send_event(id self, SEL cmd, id ev) {
    if (ev) {
        unsigned long type = ((unsigned long (*)(id, SEL))objc_msgSend)(ev, bc_sel("type"));
        if (bc_resize_window == self && bc_resize_edges != 0u) {
            if (type == 6u) {
                CGPoint cur = bc_drain_pending_drags(self, ev);
                bc_apply_resize_to(cur);
                return;
            }
            if (type == 2u) {
                // Fast drags coalesce mouseDragged events; always apply the release point so the
                // final window size catches up with where the pointer was let go.
                bc_apply_resize_to(bc_event_screen_point(self, ev));
                bc_finish_resize();
                return;
            }
        }
        if (type == 1u && bc_resize_window == nil && bc_begin_resize(self, ev)) {
            return;
        }
    }
    if (bc_prev_send_event) bc_prev_send_event(self, cmd, ev);
}

static void bc_install_resize_handler(void) {
    static int installed = 0;
    if (installed) return;
    installed = 1;
    Class cls = (Class)objc_getClass("NSWindow");
    if (!cls) return;
    SEL sel = bc_sel("sendEvent:");
    Method m = class_getInstanceMethod(cls, sel);
    if (!m) return;
    bc_prev_send_event = (void (*)(id, SEL, id))method_getImplementation(m);
    method_setImplementation(m, (IMP)bc_window_send_event);
}

void bc_mac_align_traffic_lights(float center_from_top) {
    bc_install_resize_observer();
    bc_install_resize_handler();
    id app_cls = (id)objc_getClass("NSApplication");
    if (!app_cls) return;
    id app = ((id (*)(id, SEL))objc_msgSend)(app_cls, bc_sel("sharedApplication"));
    if (!app) return;
    id windows = ((id (*)(id, SEL))objc_msgSend)(app, bc_sel("windows"));
    if (!windows) return;
    bc_uintptr count = ((bc_uintptr (*)(id, SEL))objc_msgSend)(windows, bc_sel("count"));
    for (bc_uintptr wi = 0u; wi < count; wi++) {
        id win = ((id (*)(id, SEL, bc_uintptr))objc_msgSend)(windows, bc_sel("objectAtIndex:"), wi);
        if (!win) continue;
        for (bc_intptr bi = 0; bi < 3; bi++) {
            id btn = ((id (*)(id, SEL, bc_intptr))objc_msgSend)(win, bc_sel("standardWindowButton:"), bi);
            if (!btn) continue;
            id bar = ((id (*)(id, SEL))objc_msgSend)(btn, bc_sel("superview"));
            if (!bar) continue;
            CGRect bar_bounds = ((CGRect (*)(id, SEL))objc_msgSend)(bar, bc_sel("bounds"));
            CGRect frame = ((CGRect (*)(id, SEL))objc_msgSend)(btn, bc_sel("frame"));
            CGFloat y = bar_bounds.size.height - (CGFloat)center_from_top - frame.size.height * 0.5;
            if (y < 0.0) y = 0.0;
            if (y > frame.origin.y + 0.01 || y < frame.origin.y - 0.01) {
                frame.origin.y = y;
                ((void (*)(id, SEL, CGRect))objc_msgSend)(btn, bc_sel("setFrame:"), frame);
            }
        }
    }
}


static bool bc_is_panel(id win) {
    if (!win) return true;
    Class panel_cls = (Class)objc_getClass("NSPanel");
    if (panel_cls && ((bool (*)(id, SEL, Class))objc_msgSend)(win, bc_sel("isKindOfClass:"), panel_cls)) {
        return true;
    }
    return false;
}

// Finds the primary titled chat window, skipping auxiliary NSPanels (such as the tooltip HUD).
static id bc_find_main_window(id app) {
    if (!app) return nil;
    id win = ((id (*)(id, SEL))objc_msgSend)(app, bc_sel("mainWindow"));
    if (win && !bc_is_panel(win)) return win;
    win = ((id (*)(id, SEL))objc_msgSend)(app, bc_sel("keyWindow"));
    if (win && !bc_is_panel(win)) return win;
    id windows = ((id (*)(id, SEL))objc_msgSend)(app, bc_sel("windows"));
    if (!windows) return nil;
    bc_uintptr count = ((bc_uintptr (*)(id, SEL))objc_msgSend)(windows, bc_sel("count"));
    for (bc_uintptr i = 0u; i < count; i++) {
        id cand = ((id (*)(id, SEL, bc_uintptr))objc_msgSend)(windows, bc_sel("objectAtIndex:"), i);
        if (!cand || bc_is_panel(cand)) continue;
        unsigned long mask = ((unsigned long (*)(id, SEL))objc_msgSend)(cand, bc_sel("styleMask"));
        if ((mask & 1u) != 0u) return cand;
    }
    return nil;
}

static id bc_shared_app(void) {
    id app_cls = (id)objc_getClass("NSApplication");
    if (!app_cls) return nil;
    return ((id (*)(id, SEL))objc_msgSend)(app_cls, bc_sel("sharedApplication"));
}

static bool bc_main_content_screen_rect(CGRect *out) {
    id win = bc_find_main_window(bc_shared_app());
    if (!win) return false;
    id cv = ((id (*)(id, SEL))objc_msgSend)(win, bc_sel("contentView"));
    if (cv) {
        CGRect bounds = ((CGRect (*)(id, SEL))objc_msgSend)(cv, bc_sel("bounds"));
        CGRect in_win = ((CGRect (*)(id, SEL, CGRect, id))objc_msgSend)(cv, bc_sel("convertRect:toView:"), bounds, (id)0);
        *out = ((CGRect (*)(id, SEL, CGRect))objc_msgSend)(win, bc_sel("convertRectToScreen:"), in_win);
        return true;
    }
    *out = ((CGRect (*)(id, SEL))objc_msgSend)(win, bc_sel("frame"));
    return true;
}

// Packed logical content size (16.16 fixed width in high 32 bits, height in low 32 bits) of the
// app's main window. Used to resync layout before the queued EV_RESIZE is routed.
uint64_t bc_mac_window_size(void) {
    id win = bc_find_main_window(bc_shared_app());
    if (!win) return 0ULL;
    CGRect size = { { 0.0, 0.0 }, { 0.0, 0.0 } };
    id cv = ((id (*)(id, SEL))objc_msgSend)(win, bc_sel("contentView"));
    if (cv) size = ((CGRect (*)(id, SEL))objc_msgSend)(cv, bc_sel("bounds"));
    if (size.size.width < 10.0 || size.size.height < 10.0) {
        size = ((CGRect (*)(id, SEL))objc_msgSend)(win, bc_sel("frame"));
    }
    if (size.size.width < 1.0 || size.size.height < 1.0) return 0ULL;
    uint32_t w16 = (uint32_t)(size.size.width * 16.0 + 0.5);
    uint32_t h16 = (uint32_t)(size.size.height * 16.0 + 0.5);
    return ((uint64_t)w16 << 32) | (uint64_t)h16;
}

// Bottom-left origin of the main window's native frame in AppKit global screen coordinates,
// matching the coordinates accepted by blood_ui_set_panel_origin.
float bc_mac_window_frame_x(void) {
    id win = bc_find_main_window(bc_shared_app());
    if (!win) return 0.0f;
    CGRect f = ((CGRect (*)(id, SEL))objc_msgSend)(win, bc_sel("frame"));
    return (float)f.origin.x;
}

float bc_mac_window_frame_y(void) {
    id win = bc_find_main_window(bc_shared_app());
    if (!win) return 0.0f;
    CGRect f = ((CGRect (*)(id, SEL))objc_msgSend)(win, bc_sel("frame"));
    return (float)f.origin.y;
}

// Top-left corner of the main window's content view in AppKit global screen coordinates
// (bottom-left origin, Y increasing upward).
float bc_mac_window_top_left_x(void) {
    CGRect r = { { 0.0, 0.0 }, { 0.0, 0.0 } };
    if (!bc_main_content_screen_rect(&r)) return 0.0f;
    return (float)r.origin.x;
}

float bc_mac_window_top_left_y(void) {
    CGRect r = { { 0.0, 0.0 }, { 0.0, 0.0 } };
    if (!bc_main_content_screen_rect(&r)) return 0.0f;
    return (float)(r.origin.y + r.size.height);
}

// Main-window hover state for the floating tooltip HUD:
//   0 = window missing, hidden, minimized, or on another Space (hide immediately)
//   1 = window visible on the active Space and pointer is inside it (uncovered when inactive)
//   2 = window visible on the active Space, but pointer is outside it or covered (animate out)
uint32_t bc_mac_window_hover_ok(void) {
    id app = bc_shared_app();
    id win = bc_find_main_window(app);
    if (!win) return 0u;
    if (!((bool (*)(id, SEL))objc_msgSend)(win, bc_sel("isVisible"))) return 0u;
    if (((bool (*)(id, SEL))objc_msgSend)(win, bc_sel("isMiniaturized"))) return 0u;
    if (!((bool (*)(id, SEL))objc_msgSend)(win, bc_sel("isOnActiveSpace"))) return 0u;
    id ev_cls = (id)objc_getClass("NSEvent");
    if (!ev_cls) return 2u;
    CGPoint mouse = ((CGPoint (*)(id, SEL))objc_msgSend)(ev_cls, bc_sel("mouseLocation"));
    CGRect frame = ((CGRect (*)(id, SEL))objc_msgSend)(win, bc_sel("frame"));
    if (!CGRectContainsPoint(frame, mouse)) return 2u;
    bool active = ((bool (*)(id, SEL))objc_msgSend)(app, bc_sel("isActive"));
    if (!active) {
        id win_cls = (id)objc_getClass("NSWindow");
        if (!win_cls) return 2u;
        bc_intptr top_num = ((bc_intptr (*)(id, SEL, CGPoint, bc_intptr))objc_msgSend)(
            win_cls, bc_sel("windowNumberAtPoint:belowWindowWithWindowNumber:"), mouse, (bc_intptr)0);
        bc_intptr win_num = ((bc_intptr (*)(id, SEL))objc_msgSend)(win, bc_sel("windowNumber"));
        if (top_num != win_num) return 2u;
    }
    return 1u;
}

void bc_mac_focus_app(void) {
    id app = bc_shared_app();
    if (!app) return;
    ((void (*)(id, SEL, bc_uintptr))objc_msgSend)(app, bc_sel("activateIgnoringOtherApps:"), (bc_uintptr)1);
    id win = bc_find_main_window(app);
    if (win) {
        ((void (*)(id, SEL, bc_uintptr))objc_msgSend)(win, bc_sel("makeKeyAndOrderFront:"), (bc_uintptr)0);
    }
}
