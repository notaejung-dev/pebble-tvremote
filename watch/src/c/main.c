// Pebble Time 2용 "TV 리모컨" 워치앱
// - 오른쪽 버튼 3개로 U+tv 셋탑을 조작. 신호는 폰 도우미(TV 리모컨 도우미)가 블루투스 리모컨인 척 셋탑에 전달
// - 채널·볼륨 모드: 위·아래 짧게 = 채널 +/−, 누르고 있으면 볼륨 +/− 반복, 가운데 = 확인, 가운데 길게 = 메뉴
// - 방향키 모드: 위·아래 = 위·아래, 길게 = 왼쪽·오른쪽(반복), 가운데 = 확인, 뒤로 버튼 = TV 뒤로
// - 터치 마우스 모드: 화면 끌기 = 커서 이동, 톡 = 왼쪽 클릭, 위·아래 = 스크롤, 가운데 = 클릭,
//   가운데 길게 = 오른쪽 클릭, 뒤로 = 리모컨 모드로 (폰 도우미가 블루투스 마우스로 전달)
// - 메뉴: 모드 바꾸기, 커서 배속(1~3배, 시계에 저장), 홈, 뒤로, 음소거, 재생/정지, 셋탑 메뉴, 전원, 나가기
#include <pebble.h>

// ---- 폰과 주고받는 약속 (폰 도우미 KeyMap.kt·WatchBridge.kt 와 같아야 함) ----
// 시계→폰: CMD 1=인사(상태 달라), BTN=키 번호
// 폰→시계: STATUS 0=도우미 꺼짐, 1=셋탑 연결됨, 2=셋탑 연결 안 됨, 3=폰 블루투스 문제 / NAME=글
enum { CMD_HELLO = 1 };
enum { K_CH_UP = 1, K_CH_DOWN, K_VOL_UP, K_VOL_DOWN, K_OK, K_UP, K_DOWN, K_LEFT, K_RIGHT,
       K_BACK, K_HOME, K_MUTE, K_PLAY, K_MENU, K_POWER };
enum { ST_OFF = 0, ST_CONNECTED = 1, ST_NOT_CONNECTED = 2, ST_BT = 3, ST_CONNECTING = 9 };

enum { MODE_CH = 0, MODE_DPAD = 1, MODE_MOUSE = 2 };
// 마우스 동작 (폰으로는 키 번호 대신 MOUSE 바이트로 보냄): 100번대는 시계 안에서만 쓰는 번호
enum { A_WHEEL_UP = 101, A_WHEEL_DOWN, A_LCLICK, A_RCLICK };
// MOUSE 바이트의 클릭 값 (폰 도우미와 같은 약속): 0=없음, 1=왼쪽 클릭, 2=오른쪽 클릭
enum { M_NONE = 0, M_LEFT = 1, M_RIGHT = 2 };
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

// ---------- 터치 마우스: 아직 안 보낸 양 (보낼 차례가 오면 한꺼번에 보냄) ----------
static int s_mdx, s_mdy;     // 커서 이동량 (시계 화면 점 단위, 폰이 키워서 씀)
static int s_mclick;         // 보낼 클릭 (M_)
static int s_mwheel;         // 보낼 스크롤 (+ 위, − 아래)

// 커서 배속 (10 = 1배, 25 = 2.5배). 시계에 저장해 두고 앱을 다시 켜도 유지
#define PKEY_SPEED 1
static const int SPEEDS[] = { 10, 15, 20, 25, 30 };
#define SPEED_N 5
static int s_speed = 25;
static int s_remx, s_remy;   // 배속 계산하고 남은 나머지 (버리지 않고 다음 이동에 더함)

// 시계 화면에서 움직인 양에 배속을 곱해 보낼 이동량에 더함
static void add_move(int dx, int dy) {
  int sx = dx * s_speed + s_remx, sy = dy * s_speed + s_remy;
  s_mdx += sx / 10; s_remx = sx % 10;
  s_mdy += sy / 10; s_remy = sy % 10;
}

// "2.5배" 같은 글
static void speed_text(char *buf, size_t n) {
  if (s_speed % 10) snprintf(buf, n, "%d.%d배", s_speed / 10, s_speed % 10);
  else snprintf(buf, n, "%d배", s_speed / 10);
}

static bool mouse_pending(void) { return s_mdx || s_mdy || s_mclick || s_mwheel; }
static int clamp127(int v) { return v > 127 ? 127 : (v < -127 ? -127 : v); }

// ---------- 보내기 줄 (한 번에 하나씩 보냄, 0 = 인사) ----------
#define QMAX 6
static uint8_t s_q[QMAX];
static int s_qn;
static bool s_sending;

// 보낼 것이 있으면 하나 보냄. 키(줄)가 먼저, 그다음 마우스 (보내는 중이면 끝난 뒤 다시 불림)
// → 손가락을 끄는 동안 쌓인 이동량은 앞 메시지가 끝날 때마다 한꺼번에 나감
static void pump(void) {
  if (s_sending) return;
  if (s_qn == 0 && !mouse_pending()) return;
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) != APP_MSG_OK) return;
  if (s_qn > 0) {
    if (s_q[0] == 0) dict_write_uint8(it, MESSAGE_KEY_CMD, CMD_HELLO);
    else dict_write_uint8(it, MESSAGE_KEY_BTN, s_q[0]);
    if (app_message_outbox_send() == APP_MSG_OK) {
      s_sending = true;
      s_qn--;
      memmove(s_q, s_q + 1, s_qn);
    }
    return;
  }
  // 마우스 4바이트: [가로 이동, 세로 이동, 클릭, 스크롤] (각각 −127~127)
  int dx = clamp127(s_mdx), dy = clamp127(s_mdy), wh = clamp127(s_mwheel);
  uint8_t buf[4] = { (uint8_t)(int8_t)dx, (uint8_t)(int8_t)dy, (uint8_t)s_mclick, (uint8_t)(int8_t)wh };
  dict_write_data(it, MESSAGE_KEY_MOUSE, buf, sizeof(buf));
  if (app_message_outbox_send() == APP_MSG_OK) {
    s_sending = true;
    s_mdx -= dx; s_mdy -= dy; s_mwheel -= wh; s_mclick = M_NONE;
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
    case K_POWER: return "전원";
    case A_WHEEL_UP: return "스크롤 위"; case A_WHEEL_DOWN: return "스크롤 아래";
    case A_LCLICK: return "클릭";    case A_RCLICK: return "오른쪽 클릭";
    default: return "";
  }
}

static void flash_end(void *d) { s_flash_timer = NULL; s_flash = ROW_NONE; layer_mark_dirty(s_canvas); }

// 키 하나 보내고 화면에 잠깐 표시
static void send_key(int key, int row) {
#ifndef DEMO
  // DEMO(화면 확인용)에서는 폰이 없으니 보내지 않음
  switch (key) {
    case A_WHEEL_UP: s_mwheel += 1; pump(); break;
    case A_WHEEL_DOWN: s_mwheel -= 1; pump(); break;
    case A_LCLICK: s_mclick = M_LEFT; pump(); break;
    case A_RCLICK: s_mclick = M_RIGHT; pump(); break;
    default: enqueue((uint8_t)key); break;
  }
#endif
  snprintf(s_last, sizeof(s_last), "%s", key_label(key));
  s_flash = row;
  if (s_flash_timer) app_timer_reschedule(s_flash_timer, 250);
  else s_flash_timer = app_timer_register(250, flash_end, NULL);
  if (s_canvas) layer_mark_dirty(s_canvas);
}

// ---------- 터치 ----------

// 시계에 터치가 있고 켜져 있는지 (설정 → Display → Touch 에서 끌 수 있음)
static bool touch_ok(void) {
#if defined(PBL_TOUCH)
  return touch_service_is_enabled();
#else
  return false;
#endif
}

#if defined(PBL_TOUCH)
#define ABS(v) ((v) < 0 ? -(v) : (v))
static int s_tx, s_ty, s_sx, s_sy;   // 마지막 위치, 처음 닿은 위치
static bool s_tmoved;                // 이번 터치가 "끌기"인지 (아니면 톡)
static uint32_t s_tdown_ms;

static uint32_t now_ms(void) {
  time_t sec; uint16_t ms;
  time_ms(&sec, &ms);
  return (uint32_t)sec * 1000 + ms;
}

// 화면 터치: 끌면 이동량을 모아 보내고, 짧게 톡 치면 왼쪽 클릭
static void touch_handler(const TouchEvent *e, void *context) {
  switch (e->type) {
    case TouchEvent_Touchdown:
      s_tx = s_sx = e->x; s_ty = s_sy = e->y;
      s_tmoved = false;
      s_tdown_ms = now_ms();
      break;
    case TouchEvent_PositionUpdate:
      add_move(e->x - s_tx, e->y - s_ty);   // 배속을 곱해서 모음
      s_tx = e->x; s_ty = e->y;
      if (!s_tmoved && ABS(e->x - s_sx) + ABS(e->y - s_sy) > 6) s_tmoved = true;
      if (s_tmoved) pump();          // 톡 칠 때 손가락 떨림으로 커서가 움직이지 않게, 끌기일 때만 보냄
      break;
    case TouchEvent_Liftoff:
      if (!s_tmoved) {
        s_mdx = s_mdy = 0;           // 떨림은 버림
        s_remx = s_remy = 0;
        if (now_ms() - s_tdown_ms < 350) send_key(A_LCLICK, ROW_NONE);
      } else {
        pump();
      }
      break;
    default:
      break;
  }
}
#endif

// 마우스 모드일 때만 터치를 켬 (켜 두면 배터리를 씀)
static void touch_on(bool on) {
#if defined(PBL_TOUCH)
  static bool subscribed;
  if (on && !subscribed) { touch_service_subscribe(touch_handler, NULL); subscribed = true; }
  else if (!on && subscribed) { touch_service_unsubscribe(); subscribed = false; }
#endif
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

// 마우스 모드 화면: 위 막대에 "MOUSE", 나머지는 터치패드처럼 격자무늬
#define GRID 20   // 격자 간격 (점)
static void draw_mouse_view(GContext *ctx, GRect b) {
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  // 격자: 연회색 가로·세로 줄
  graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorLightGray, GColorBlack));
  for (int x = GRID; x < b.size.w; x += GRID) {
    graphics_draw_line(ctx, GPoint(x, TOP_H), GPoint(x, b.size.h - 1));
  }
  for (int y = TOP_H + GRID; y < b.size.h; y += GRID) {
    graphics_draw_line(ctx, GPoint(0, y), GPoint(b.size.w - 1, y));
  }

  // 위 막대: 연결되면 자주색, 아니면 회색 + 가운데 "MOUSE"
  graphics_context_set_fill_color(ctx, s_status == ST_CONNECTED ? ACCENT : GColorDarkGray);
  graphics_fill_rect(ctx, GRect(0, 0, b.size.w, TOP_H), 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "MOUSE", fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(0, 1, b.size.w, 22), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  // 시계 터치가 꺼져 있으면 가운데에 안내 (없으면 만져도 왜 반응이 없는지 알 수 없음)
  if (!touch_ok()) {
    GRect box = GRect(10, b.size.h / 2 - 30, b.size.w - 20, 60);
    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, box, 8, GCornersAll);
    graphics_context_set_text_color(ctx, GColorBlack);
    graphics_draw_text(ctx, "시계 설정에서\n터치를 켜세요", fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                       box, GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  }
}

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  if (s_mode == MODE_MOUSE) { draw_mouse_view(ctx, b); return; }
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
  bool up = s_repeat_key == K_VOL_UP || s_repeat_key == K_LEFT || s_repeat_key == A_WHEEL_UP;
  if (s_qn < 2) send_key(s_repeat_key, up ? ROW_UP : ROW_DOWN);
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
  send_key(s_mode == MODE_MOUSE ? A_WHEEL_UP : s_mode == MODE_CH ? K_CH_UP : K_UP, ROW_UP);
}
// 위 길게 = 볼륨+ 반복 / 왼쪽 반복
static void up_long(ClickRecognizerRef r, void *ctx) {
  hold_start(s_mode == MODE_MOUSE ? A_WHEEL_UP : s_mode == MODE_CH ? K_VOL_UP : K_LEFT, ROW_UP);
}
// 아래: 짧게 = 채널− / 아래
static void down_click(ClickRecognizerRef r, void *ctx) {
  send_key(s_mode == MODE_MOUSE ? A_WHEEL_DOWN : s_mode == MODE_CH ? K_CH_DOWN : K_DOWN, ROW_DOWN);
}
// 아래 길게 = 볼륨− 반복 / 오른쪽 반복
static void down_long(ClickRecognizerRef r, void *ctx) {
  hold_start(s_mode == MODE_MOUSE ? A_WHEEL_DOWN : s_mode == MODE_CH ? K_VOL_DOWN : K_RIGHT, ROW_DOWN);
}
// 가운데 짧게 = 확인 / 마우스 클릭
static void select_click(ClickRecognizerRef r, void *ctx) {
  send_key(s_mode == MODE_MOUSE ? A_LCLICK : K_OK, ROW_SELECT);
}
static void set_mode(int m);
// 뒤로 버튼: 방향키 모드 = TV 뒤로, 마우스 모드 = 리모컨(채널·볼륨) 모드로 돌아가기
static void back_click(ClickRecognizerRef r, void *ctx) {
  if (s_mode == MODE_MOUSE) set_mode(MODE_CH);
  else send_key(K_BACK, ROW_NONE);
}

// ---------- 메뉴 (가운데 길게) ----------
static Window *s_menu_win;
static SimpleMenuLayer *s_menu;
static SimpleMenuSection s_menu_section;
#define MENU_N 11
static char s_speed_sub[12];   // 메뉴에 보이는 "2.5배"
static SimpleMenuItem s_menu_items[MENU_N];

static void set_mode(int m) {
  s_mode = m;
  touch_on(m == MODE_MOUSE);
  window_set_click_config_provider(s_win, click_config);   // 뒤로 버튼 동작이 모드마다 다름
  layer_mark_dirty(s_canvas);
}

static void menu_pick(int index, void *ctx) {
  if (index == 3) {
    // 커서 배속: 누를 때마다 다음 값으로, 메뉴는 그대로 열어 둠
    int i = 0;
    while (i < SPEED_N && SPEEDS[i] != s_speed) i++;
    s_speed = SPEEDS[(i + 1) % SPEED_N];
    persist_write_int(PKEY_SPEED, s_speed);
    s_remx = s_remy = 0;
    speed_text(s_speed_sub, sizeof(s_speed_sub));
    layer_mark_dirty(simple_menu_layer_get_layer(s_menu));
    return;
  }
  window_stack_remove(s_menu_win, true);
  switch (index) {
    case 0: set_mode(MODE_CH); break;
    case 1: set_mode(MODE_DPAD); break;
    case 2: set_mode(MODE_MOUSE); break;
    case 4: send_key(K_HOME, ROW_NONE); break;
    case 5: send_key(K_BACK, ROW_NONE); break;
    case 6: send_key(K_MUTE, ROW_NONE); break;
    case 7: send_key(K_PLAY, ROW_NONE); break;
    case 8: send_key(K_MENU, ROW_NONE); break;
    case 9: send_key(K_POWER, ROW_NONE); break;
    case 10: window_stack_pop_all(true); break;   // 앱 나가기
  }
}

static void menu_load(Window *w) {
  const char *titles[MENU_N] = { "채널·볼륨 모드", "방향키 모드", "터치 마우스 모드", "커서 배속",
                                 "홈", "뒤로", "음소거", "재생/일시정지", "셋탑 메뉴", "전원", "나가기" };
  for (int i = 0; i < MENU_N; i++) {
    s_menu_items[i] = (SimpleMenuItem){ .title = titles[i], .callback = menu_pick };
  }
  s_menu_items[s_mode].subtitle = "지금 모드";   // 모드 번호 = 메뉴 0~2번
  speed_text(s_speed_sub, sizeof(s_speed_sub));
  s_menu_items[3].subtitle = s_speed_sub;        // 커서 배속: 누를 때마다 바뀜
  s_menu_section = (SimpleMenuSection){ .num_items = MENU_N, .items = s_menu_items };
  Layer *root = window_get_root_layer(w);
  s_menu = simple_menu_layer_create(layer_get_bounds(root), w, &s_menu_section, 1, NULL);
  menu_layer_set_highlight_colors(simple_menu_layer_get_menu_layer(s_menu), ACCENT, GColorWhite);
  layer_add_child(root, simple_menu_layer_get_layer(s_menu));
}

static void menu_unload(Window *w) {
  simple_menu_layer_destroy(s_menu);
}

static void select_long(ClickRecognizerRef r, void *ctx) {
  if (s_mode == MODE_MOUSE) { send_key(A_RCLICK, ROW_SELECT); return; }   // 마우스 모드: 오른쪽 클릭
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
  // 방향키·마우스 모드에서만 뒤로 버튼을 가로챔 (채널·볼륨 모드에서는 앱 나가기)
  if (s_mode != MODE_CH) window_single_click_subscribe(BUTTON_ID_BACK, back_click);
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

  // 저장된 커서 배속 (없거나 이상한 값이면 2.5배)
  if (persist_exists(PKEY_SPEED)) {
    int v = persist_read_int(PKEY_SPEED);
    for (int i = 0; i < SPEED_N; i++) if (SPEEDS[i] == v) s_speed = v;
  }

  s_win = window_create();
  window_set_window_handlers(s_win, (WindowHandlers){ .load = win_load, .unload = win_unload });
  window_stack_push(s_win, true);

#ifdef DEMO
  // 화면 확인용 (에뮬레이터에는 폰이 없음): 연결된 것처럼 보이게
  s_status = ST_CONNECTED;
  snprintf(s_name, sizeof(s_name), "U+tv UHD4");
  s_phone_ok = true;
#if DEMO == 2
  s_mode = MODE_MOUSE;   // 마우스 모드 화면 확인용
#endif
#else
  s_hello_timer = app_timer_register(300, hello_timer_cb, NULL);
  s_phone_timer = app_timer_register(10000, phone_timer_cb, NULL);
#endif
}

static void deinit(void) {
  touch_on(false);
  if (s_menu_win) window_destroy(s_menu_win);
  window_destroy(s_win);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
