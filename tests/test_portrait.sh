#!/bin/bash
# CE #68. Exercise the mouse arm of the native message filter without
# constructing a renderer. Stand in for the window hit test and menu.
set -eu
cd "$(dirname "$0")"
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
{
    printf '%s\n' '
enum { TIG_OK, TIG_MESSAGE_MOUSE, TIG_MESSAGE_MOUSE_RIGHT_BUTTON_UP, FOLLOWER_UI_SLOTS = 1 };
typedef int tig_window_handle_t;
typedef struct { int x, y, width, height; } Rect;
static Rect follower_ui_button_rects[] = {{5, 5, 10, 10}};
static int follower_ui_windows[] = {7}, follower_ui_visible = 1;
static int follower_ui_top_index, follower_ui_followers_count = 1, opened;
static int tig_window_get_at_position(int x, int y, int* handle) { *handle = 7; return TIG_OK; }
static void follower_ui_drop_down_menu_create(int index) { opened++; }
typedef struct { struct { struct { int event, x, y; } mouse; } data; } Message;
static int filter(Message* msg) {
    int index;
    switch (TIG_MESSAGE_MOUSE) {
    case TIG_MESSAGE_MOUSE:'
    awk '/if \(msg->data.mouse.event == TIG_MESSAGE_MOUSE_RIGHT_BUTTON_UP && follower_ui_visible\)/ { body=1 }
         body { print; if (/^        return false;/) exit }' ../src/ui/follower_ui.c
    printf '%s\n' '
    }
    return 0;
}
int main(void) {
    Message msg = { .data.mouse = { TIG_MESSAGE_MOUSE_RIGHT_BUTTON_UP, 3, 6 } };
    if (filter(&msg) || opened) return 1;
    msg.data.mouse.x = 6;
    return !filter(&msg) || opened != 1;
}'
} | cc -include stdbool.h -x c -o "$dir/portrait" -
"$dir/portrait"
