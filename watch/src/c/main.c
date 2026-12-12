// Pebble Time 2용 "TV 리모컨" 워치앱
// - 오른쪽 버튼 3개로 U+tv 셋탑을 조작. 신호는 폰 도우미(TV 리모컨 도우미)가 블루투스 리모컨인 척 셋탑에 전달
// - 채널·볼륨 모드: 위·아래 짧게 = 채널 +/−, 누르고 있으면 볼륨 +/− 반복, 가운데 = 확인, 가운데 길게 = 메뉴
// - 방향키 모드: 위·아래 = 위·아래, 길게 = 왼쪽·오른쪽(반복), 가운데 = 확인, 뒤로 버튼 = TV 뒤로
// - 메뉴: 모드 바꾸기, 홈, 뒤로, 음소거, 재생/정지, 셋탑 메뉴, 전원, 나가기
#include <pebble.h>

// ---- 폰과 주고받는 약속 (폰 도우미 KeyMap.kt·WatchBridge.kt 와 같아야 함) ----
// 시계→폰: CMD 1=인사(상태 달라), BTN=키 번호
// 폰→시계: STATUS 0=도우미 꺼짐, 1=셋탑 연결됨, 2=셋탑 연결 안 됨, 3=폰 블루투스 문제 / NAME=글
enum { CMD_HELLO = 1 };
enum { K_CH_UP = 1, K_CH_DOWN, K_VOL_UP, K_VOL_DOWN, K_OK, K_UP, K_DOWN, K_LEFT, K_RIGHT,
       K_BACK, K_HOME, K_MUTE, K_PLAY, K_MENU, K_POWER };
enum { ST_OFF = 0, ST_CONNECTED = 1, ST_NOT_CONNECTED = 2, ST_BT = 3, ST_CONNECTING = 9 };

enum { MODE_CH = 0, MODE_DPAD = 1 };
enum { ROW_UP = 0, ROW_SELECT = 1, ROW_DOWN = 2, ROW_NONE = -1 };

#define TOP_H 26          // 위쪽 막대 높이
#define ROW_Y0 34         // 첫 줄(위 버튼) 위치
#define ROW_GAP 62        // 줄 간격 (오른쪽 버튼 위치에 맞춤)
#define REPEAT_MS 260     // 누르고 있을 때 반복 간격
#define LONG_MS 450       // 이만큼 누르면 "길게"

// U+ 느낌 자주색 (흑백 시계에서는 검정)
#define ACCENT PBL_IF_COLOR_ELSE(GColorFashionMagenta, GColorBlack)

static Window *s_win;
static Layer *s_canvas;
static int s_mode = MODE_CH;
static int s_status = ST_CONNECTING;
static char s_name[32] = "폰 연결 중…";
static char s_last[24] = "";          // 마지막으로 보낸 키 이름
static int s_flash = ROW_NONE;        // 잠깐 강조할 줄
static AppTimer *s_flash_timer, *s_repeat_timer, *s_hello_timer, *s_phone_timer;
static int s_repeat_key;              // 누르고 있는 동안 반복할 키
static int s_hello_tries;
static bool s_phone_ok;

// ---------- 보내기 줄 (한 번에 하나씩 보냄, 0 = 인사) ----------
#define QMAX 6
static uint8_t s_q[QMAX];
static int s_qn;
static bool s_sending;

static void pump(void) {
  if (s_sending || s_qn == 0) return;
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
  if (s_q[0] == 0) dict_write_uint8(it, MESSAGE_KEY_CMD, CMD_HELLO);
  else dict_write_uint8(it, MESSAGE_KEY_BTN, s_q[0]);
  if (app_message_outbox_send() == APP_MSG_OK) {
    s_sending = true;
    s_qn--;
    memmove(s_q, s_q + 1, s_qn);
  }
}

static void enqueue(uint8_t v) {
  if (s_qn >= QMAX) return;   // 너무 밀리면 버림 (볼륨 반복 등)
  s_q[s_qn++] = v;
  pump();
}

// ---------- 키 이름 (화면 표시용) ----------
static const char *key_label(int k) {
  switch (k) {
    case K_CH_UP: return "채널 +";   case K_CH_DOWN: return "채널 -";
    case K_VOL_UP: return "볼륨 +";  case K_VOL_DOWN: return "볼륨 -";
    case K_OK: return "확인";        case K_UP: return "위";
    case K_DOWN: return "아래";      case K_LEFT: return "왼쪽";
    case K_RIGHT: return "오른쪽";   case K_BACK: return "뒤로";
    case K_HOME: return "홈";        case K_MUTE: return "음소거";
    case K_PLAY: return "재생/정지"; case K_MENU: return "셋탑 메뉴";
    case K_POWER: return "전원";     default: return "";
  }
}

static void flash_end(void *d) { s_flash_timer = NULL; s_flash = ROW_NONE; layer_mark_dirty(s_canvas); }

// 키 하나 보내고 화면에 잠깐 표시
static void send_key(int key, int row) {
#ifndef DEMO
  enqueue((uint8_t)key);   // DEMO(화면 확인용)에서는 폰이 없으니 보내지 않음
#endif
  snprintf(s_last, sizeof(s_last), "%s", key_label(key));
  s_flash = row;
  if (s_flash_timer) app_timer_reschedule(s_flash_timer, 250);
  else s_flash_timer = app_timer_register(250, flash_end, NULL);
  if (s_canvas) layer_mark_dirty(s_canvas);
}

// ---------- 그리기 ----------

static const char *status_text(void) {
  switch (s_status) {
    case ST_CONNECTED: return s_name;                 // 셋탑 이름
    case ST_CONNECTING: return "폰 연결 중…";
    default: return s_name;                           // 폰이 보낸 안내 글
  }
}

// 버튼 한 줄: 큰 글(짧게) + 작은 글(길게) + 오른쪽 끝 버튼 표시
static void draw_row(GContext *ctx, GRect b, int row, const char *big, const char *small) {
  int y = ROW_Y0 + row * ROW_GAP;
  GRect r = GRect(4, y, b.size.w - 8, 54);
  bool hi = (s_flash == row);
  if (hi) {
    graphics_context_set_fill_color(ctx, ACCENT);
    graphics_fill_rect(ctx, r, 8, GCornersAll);
  }
  graphics_context_set_text_color(ctx, hi ? GColorWhite : GColorBlack);
  graphics_draw_text(ctx, big, fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                     GRect(r.origin.x + 4, y - 4, r.size.w - 22, 32),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentRight, NULL);
  graphics_context_set_text_color(ctx, hi ? GColorWhite : PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  graphics_draw_text(ctx, small, fonts_get_system_font(FONT_KEY_GOTHIC_18),
                     GRect(r.origin.x + 4, y + 28, r.size.w - 22, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentRight, NULL);
  // 오른쪽 끝: 버튼 쪽을 가리키는 작은 삼각형
  graphics_context_set_fill_color(ctx, hi ? GColorWhite : ACCENT);
  GPoint pts[3] = { GPoint(b.size.w - 6, y + 14), GPoint(b.size.w - 14, y + 8), GPoint(b.size.w - 14, y + 20) };
  GPathInfo info = { .num_points = 3, .points = pts };
  GPath *p = gpath_create(&info);
  if (p) { gpath_draw_filled(ctx, p); gpath_destroy(p); }
}

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  // 위쪽 막대: 앱 이름 + 연결 상태 (연결 안 됐으면 회색)
  graphics_context_set_fill_color(ctx, s_status == ST_CONNECTED ? ACCENT : GColorDarkGray);
  graphics_fill_rect(ctx, GRect(0, 0, b.size.w, TOP_H), 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "TV", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(6, 1, 30, 22), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_draw_text(ctx, status_text(), fonts_get_system_font(FONT_KEY_GOTHIC_18),
                     GRect(32, 1, b.size.w - 38, 22), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentRight, NULL);

  // 버튼 안내 세 줄
  if (s_mode == MODE_CH) {
    draw_row(ctx, b, ROW_UP, "채널 +", "길게: 볼륨 +");
    draw_row(ctx, b, ROW_SELECT, "확인", "길게: 메뉴");
    draw_row(ctx, b, ROW_DOWN, "채널 -", "길게: 볼륨 -");
  } else {
    draw_row(ctx, b, ROW_UP, "위", "길게: 왼쪽");
    draw_row(ctx, b, ROW_SELECT, "확인", "길게: 메뉴");
    draw_row(ctx, b, ROW_DOWN, "아래", "길게: 오른쪽");
  }

  // 맨 아래: 모드와 마지막 보낸 키
  char foot[48];
  snprintf(foot, sizeof(foot), "%s%s%s",
           s_mode == MODE_CH ? "채널·볼륨" : "방향키 · 뒤로=TV",
           s_last[0] ? " · " : "", s_last);
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  graphics_draw_text(ctx, foot, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(4, b.size.h - 18, b.size.w - 8, 18), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);
}

// ---------- 버튼 ----------

static void click_config(void *ctx);

// 누르고 있는 동안 반복
static void repeat_cb(void *d) {
  s_repeat_timer = NULL;
  if (!s_repeat_key) return;
  if (s_qn < 2) send_key(s_repeat_key, s_repeat_key == K_VOL_UP || s_repeat_key == K_LEFT ? ROW_UP : ROW_DOWN);
  s_repeat_timer = app_timer_register(REPEAT_MS, repeat_cb, NULL);
}

static void hold_start(int key, int row) {
  s_repeat_key = key;
  send_key(key, row);
  if (s_repeat_timer) app_timer_cancel(s_repeat_timer);
  s_repeat_timer = app_timer_register(REPEAT_MS, repeat_cb, NULL);
}

static void hold_stop(ClickRecognizerRef r, void *ctx) {
  s_repeat_key = 0;
  if (s_repeat_timer) { app_timer_cancel(s_repeat_timer); s_repeat_timer = NULL; }
}

// 위: 짧게 = 채널+ / 위
static void up_click(ClickRecognizerRef r, void *ctx) {
  send_key(s_mode == MODE_CH ? K_CH_UP : K_UP, ROW_UP);
}
// 위 길게 = 볼륨+ 반복 / 왼쪽 반복
static void up_long(ClickRecognizerRef r, void *ctx) {
  hold_start(s_mode == MODE_CH ? K_VOL_UP : K_LEFT, ROW_UP);
}
// 아래: 짧게 = 채널− / 아래
static void down_click(ClickRecognizerRef r, void *ctx) {
  send_key(s_mode == MODE_CH ? K_CH_DOWN : K_DOWN, ROW_DOWN);
}
// 아래 길게 = 볼륨− 반복 / 오른쪽 반복
static void down_long(ClickRecognizerRef r, void *ctx) {
  hold_start(s_mode == MODE_CH ? K_VOL_DOWN : K_RIGHT, ROW_DOWN);
}
// 가운데 짧게 = 확인
static void select_click(ClickRecognizerRef r, void *ctx) {
  send_key(K_OK, ROW_SELECT);
}
// 방향키 모드의 뒤로 버튼 = TV 뒤로
static void back_click(ClickRecognizerRef r, void *ctx) {
  send_key(K_BACK, ROW_NONE);
}

// ---------- 메뉴 (가운데 길게) ----------
static Window *s_menu_win;
static SimpleMenuLayer *s_menu;
static SimpleMenuSection s_menu_section;
static SimpleMenuItem s_menu_items[9];

static void set_mode(int m) {
  s_mode = m;
  window_set_click_config_provider(s_win, click_config);   // 뒤로 버튼 동작이 모드마다 다름
  layer_mark_dirty(s_canvas);
}

static void menu_pick(int index, void *ctx) {
  window_stack_remove(s_menu_win, true);
  switch (index) {
    case 0: set_mode(MODE_CH); break;
    case 1: set_mode(MODE_DPAD); break;
    case 2: send_key(K_HOME, ROW_NONE); break;
    case 3: send_key(K_BACK, ROW_NONE); break;
    case 4: send_key(K_MUTE, ROW_NONE); break;
    case 5: send_key(K_PLAY, ROW_NONE); break;
    case 6: send_key(K_MENU, ROW_NONE); break;
    case 7: send_key(K_POWER, ROW_NONE); break;
    case 8: window_stack_pop_all(true); break;   // 앱 나가기
  }
}

static void menu_load(Window *w) {
  const char *titles[9] = { "채널·볼륨 모드", "방향키 모드", "홈", "뒤로", "음소거",
                            "재생/일시정지", "셋탑 메뉴", "전원", "나가기" };
  for (int i = 0; i < 9; i++) {
    s_menu_items[i] = (SimpleMenuItem){ .title = titles[i], .callback = menu_pick };
  }
  s_menu_items[s_mode == MODE_CH ? 0 : 1].subtitle = "지금 모드";
  s_menu_items[s_mode == MODE_CH ? 1 : 0].subtitle = NULL;
  s_menu_section = (SimpleMenuSection){ .num_items = 9, .items = s_menu_items };
  Layer *root = window_get_root_layer(w);
  s_menu = simple_menu_layer_create(layer_get_bounds(root), w, &s_menu_section, 1, NULL);
  menu_layer_set_highlight_colors(simple_menu_layer_get_menu_layer(s_menu), ACCENT, GColorWhite);
  layer_add_child(root, simple_menu_layer_get_layer(s_menu));
}

static void menu_unload(Window *w) {
  simple_menu_layer_destroy(s_menu);
}

static void select_long(ClickRecognizerRef r, void *ctx) {
  if (!s_menu_win) {
    s_menu_win = window_create();
    window_set_window_handlers(s_menu_win, (WindowHandlers){ .load = menu_load, .unload = menu_unload });
  }
  window_stack_push(s_menu_win, true);
}

static void click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_UP, up_click);
  window_long_click_subscribe(BUTTON_ID_UP, LONG_MS, up_long, hold_stop);
  window_single_click_subscribe(BUTTON_ID_DOWN, down_click);
  window_long_click_subscribe(BUTTON_ID_DOWN, LONG_MS, down_long, hold_stop);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
  window_long_click_subscribe(BUTTON_ID_SELECT, LONG_MS, select_long, NULL);
  // 방향키 모드에서만 뒤로 버튼을 TV 뒤로로 씀 (채널·볼륨 모드에서는 앱 나가기)
  if (s_mode == MODE_DPAD) window_single_click_subscribe(BUTTON_ID_BACK, back_click);
}

// ---------- 폰과 통신 ----------

static void hello_timer_cb(void *d) { s_hello_timer = NULL; enqueue(0); }

static void phone_timer_cb(void *d) {
  s_phone_timer = NULL;
  if (!s_phone_ok) {
    s_status = ST_OFF;
    snprintf(s_name, sizeof(s_name), "폰 도우미 응답 없음");
    layer_mark_dirty(s_canvas);
  }
}

static int tuple_int(const Tuple *t) {
  if (!t) return 0;
  switch (t->length) {
    case 1: return t->value->uint8;
    case 2: return t->value->uint16;
    default: return (int)t->value->uint32;
  }
}

// 폰에서 상태가 옴
static void inbox_received(DictionaryIterator *iter, void *context) {
  Tuple *st = dict_find(iter, MESSAGE_KEY_STATUS);
  if (!st) return;
  s_phone_ok = true;
  int prev = s_status;
  s_status = tuple_int(st);
  Tuple *nm = dict_find(iter, MESSAGE_KEY_NAME);
  if (nm && nm->type == TUPLE_CSTRING) snprintf(s_name, sizeof(s_name), "%s", nm->value->cstring);
  if (prev == ST_CONNECTED && s_status != ST_CONNECTED) vibes_short_pulse();   // 연결이 끊기면 알려 줌
  layer_mark_dirty(s_canvas);
}

static void outbox_sent(DictionaryIterator *iter, void *context) {
  s_sending = false;
  pump();
}

// 폰에 못 보냄: 처음 인사는 도우미가 아직 준비 전일 수 있어서 2초 뒤 다시 (5번까지)
static void outbox_failed(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  s_sending = false;
  if (!s_phone_ok && s_hello_tries < 5) {
    s_hello_tries++;
    if (!s_hello_timer) s_hello_timer = app_timer_register(2000, hello_timer_cb, NULL);
  } else if (s_phone_ok) {
    snprintf(s_last, sizeof(s_last), "폰에 못 보냄");
    layer_mark_dirty(s_canvas);
  }
  pump();
}

// ---------- 창 ----------

static void win_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);
  window_set_click_config_provider(w, click_config);
}

static void win_unload(Window *w) {
  layer_destroy(s_canvas);
  s_canvas = NULL;
}

static void init(void) {
  app_message_register_inbox_received(inbox_received);
  app_message_register_outbox_sent(outbox_sent);
  app_message_register_outbox_failed(outbox_failed);
  app_message_open(128, 64);

  s_win = window_create();
  window_set_window_handlers(s_win, (WindowHandlers){ .load = win_load, .unload = win_unload });
  window_stack_push(s_win, true);

#ifdef DEMO
  // 화면 확인용 (에뮬레이터에는 폰이 없음): 연결된 것처럼 보이게
  s_status = ST_CONNECTED;
  snprintf(s_name, sizeof(s_name), "U+tv UHD4");
  s_phone_ok = true;
#else
  s_hello_timer = app_timer_register(300, hello_timer_cb, NULL);
  s_phone_timer = app_timer_register(10000, phone_timer_cb, NULL);
#endif
}

static void deinit(void) {
  if (s_menu_win) window_destroy(s_menu_win);
  window_destroy(s_win);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
