package dev.notaejung.tvremote

/**
 * 리모컨 키 표: 시계가 보내는 키 번호 → 셋탑에 보낼 블루투스 HID 신호.
 *
 * HID(Human Interface Device): 키보드·리모컨처럼 "버튼을 눌렀다"는 신호를 보내는 블루투스 규격.
 * 신호는 두 종류로 나눠 보냄
 *  - 보고서 1번(키보드): 방향키·엔터처럼 키보드에 있는 키. 8바이트 [조합키, 0, 키1..키6]
 *  - 보고서 2번(소비자 제어): 채널·볼륨·홈·뒤로처럼 리모컨·멀티미디어 키. 2바이트(번호, 낮은 바이트 먼저)
 *
 * 키 번호는 시계 앱(watch/src/c/main.c)의 K_ 목록과 같아야 함.
 */
object KeyMap {
    const val REPORT_KEYBOARD = 1
    const val REPORT_CONSUMER = 2
    const val REPORT_MOUSE = 3      // 마우스: 4바이트 [버튼, 가로 이동, 세로 이동, 스크롤]

    // 마우스 버튼 비트
    const val MOUSE_LEFT = 1
    const val MOUSE_RIGHT = 2

    /** 마우스 보고서 4바이트 만들기 (이동·스크롤은 −127~127로 잘림) */
    fun mouseReport(buttons: Int, dx: Int, dy: Int, wheel: Int): ByteArray {
        fun c(v: Int) = v.coerceIn(-127, 127).toByte()
        return byteArrayOf(buttons.toByte(), c(dx), c(dy), c(wheel))
    }

    // 시계↔폰 약속 키 번호
    const val CH_UP = 1
    const val CH_DOWN = 2
    const val VOL_UP = 3
    const val VOL_DOWN = 4
    const val OK = 5
    const val UP = 6
    const val DOWN = 7
    const val LEFT = 8
    const val RIGHT = 9
    const val BACK = 10
    const val HOME = 11
    const val MUTE = 12
    const val PLAY_PAUSE = 13
    const val MENU = 14
    const val POWER = 15

    /** 한 키의 신호: 어느 보고서로, 누를 때 바이트, 뗄 때 바이트, 화면 이름 */
    class Key(val reportId: Int, val press: ByteArray, val release: ByteArray, val label: String)

    // 키보드 키 (HID 키보드 사용 번호)
    private fun kb(code: Int, label: String) =
        Key(REPORT_KEYBOARD, byteArrayOf(0, 0, code.toByte(), 0, 0, 0, 0, 0), ByteArray(8), label)

    // 소비자 제어 키 (HID 소비자 페이지 사용 번호, 16비트 낮은 바이트 먼저)
    private fun cc(usage: Int, label: String) =
        Key(REPORT_CONSUMER, byteArrayOf((usage and 0xFF).toByte(), (usage shr 8).toByte()), ByteArray(2), label)

    private val table: Map<Int, Key> = mapOf(
        CH_UP to cc(0x09C, "채널 +"),       // Channel Increment → 안드로이드 CHANNEL_UP
        CH_DOWN to cc(0x09D, "채널 -"),     // Channel Decrement → CHANNEL_DOWN
        VOL_UP to cc(0x0E9, "볼륨 +"),      // Volume Increment → VOLUME_UP
        VOL_DOWN to cc(0x0EA, "볼륨 -"),    // Volume Decrement → VOLUME_DOWN
        MUTE to cc(0x0E2, "음소거"),        // Mute → VOLUME_MUTE
        PLAY_PAUSE to cc(0x0CD, "재생/정지"), // Play/Pause → MEDIA_PLAY_PAUSE
        MENU to cc(0x040, "메뉴"),          // Menu → MENU
        HOME to cc(0x223, "홈"),            // AC Home → HOME
        BACK to cc(0x224, "뒤로"),          // AC Back → BACK
        POWER to cc(0x030, "전원"),         // Power → POWER
        OK to kb(0x28, "확인"),             // Enter → 안드로이드는 확인 키로 처리
        UP to kb(0x52, "위"),
        DOWN to kb(0x51, "아래"),
        LEFT to kb(0x50, "왼쪽"),
        RIGHT to kb(0x4F, "오른쪽"),
    )

    fun of(id: Int): Key? = table[id]

    val allIds: Set<Int> get() = table.keys

    /**
     * 셋탑에 알려 줄 "나는 이런 신호를 보내는 장치" 설명서 (HID 보고서 설명자).
     * 보고서 1번 = 표준 키보드(조합키 8개 + 키 6개), 보고서 2번 = 소비자 제어 키 하나(16비트),
     * 보고서 3번 = 마우스(버튼 3개 + 가로·세로 이동 + 스크롤, 상대 이동)
     */
    val DESCRIPTOR: ByteArray = intArrayOf(
        // --- 보고서 1번: 키보드 ---
        0x05, 0x01,       // Usage Page (Generic Desktop)
        0x09, 0x06,       // Usage (Keyboard)
        0xA1, 0x01,       // Collection (Application)
        0x85, 0x01,       //   Report ID 1
        0x05, 0x07,       //   Usage Page (Keyboard)
        0x19, 0xE0,       //   Usage Minimum (Left Ctrl)
        0x29, 0xE7,       //   Usage Maximum (Right GUI)
        0x15, 0x00,       //   Logical Minimum 0
        0x25, 0x01,       //   Logical Maximum 1
        0x75, 0x01,       //   Report Size 1
        0x95, 0x08,       //   Report Count 8   → 조합키 1바이트
        0x81, 0x02,       //   Input (Data, Var, Abs)
        0x95, 0x01,       //   Report Count 1
        0x75, 0x08,       //   Report Size 8    → 예약 1바이트
        0x81, 0x01,       //   Input (Const)
        0x95, 0x06,       //   Report Count 6
        0x75, 0x08,       //   Report Size 8    → 키 6바이트
        0x15, 0x00,       //   Logical Minimum 0
        0x25, 0x65,       //   Logical Maximum 101
        0x05, 0x07,       //   Usage Page (Keyboard)
        0x19, 0x00,       //   Usage Minimum 0
        0x29, 0x65,       //   Usage Maximum 101
        0x81, 0x00,       //   Input (Data, Array)
        0xC0,             // End Collection
        // --- 보고서 2번: 소비자 제어(리모컨 키) ---
        0x05, 0x0C,       // Usage Page (Consumer)
        0x09, 0x01,       // Usage (Consumer Control)
        0xA1, 0x01,       // Collection (Application)
        0x85, 0x02,       //   Report ID 2
        0x15, 0x00,       //   Logical Minimum 0
        0x26, 0xFF, 0x03, //   Logical Maximum 0x3FF
        0x19, 0x00,       //   Usage Minimum 0
        0x2A, 0xFF, 0x03, //   Usage Maximum 0x3FF
        0x75, 0x10,       //   Report Size 16
        0x95, 0x01,       //   Report Count 1
        0x81, 0x00,       //   Input (Data, Array)
        0xC0,             // End Collection
        // --- 보고서 3번: 마우스 ---
        0x05, 0x01,       // Usage Page (Generic Desktop)
        0x09, 0x02,       // Usage (Mouse)
        0xA1, 0x01,       // Collection (Application)
        0x85, 0x03,       //   Report ID 3
        0x09, 0x01,       //   Usage (Pointer)
        0xA1, 0x00,       //   Collection (Physical)
        0x05, 0x09,       //     Usage Page (Button)
        0x19, 0x01,       //     Usage Minimum (1)
        0x29, 0x03,       //     Usage Maximum (3)
        0x15, 0x00,       //     Logical Minimum 0
        0x25, 0x01,       //     Logical Maximum 1
        0x95, 0x03,       //     Report Count 3
        0x75, 0x01,       //     Report Size 1   → 버튼 3비트
        0x81, 0x02,       //     Input (Data, Var, Abs)
        0x95, 0x01,       //     Report Count 1
        0x75, 0x05,       //     Report Size 5   → 나머지 5비트 채움
        0x81, 0x01,       //     Input (Const)
        0x05, 0x01,       //     Usage Page (Generic Desktop)
        0x09, 0x30,       //     Usage (X)
        0x09, 0x31,       //     Usage (Y)
        0x09, 0x38,       //     Usage (Wheel)
        0x15, 0x81,       //     Logical Minimum −127
        0x25, 0x7F,       //     Logical Maximum 127
        0x75, 0x08,       //     Report Size 8
        0x95, 0x03,       //     Report Count 3  → 가로·세로·스크롤 각 1바이트
        0x81, 0x06,       //     Input (Data, Var, Rel)
        0xC0,             //   End Collection
        0xC0,             // End Collection
    ).map { it.toByte() }.toByteArray()
}
