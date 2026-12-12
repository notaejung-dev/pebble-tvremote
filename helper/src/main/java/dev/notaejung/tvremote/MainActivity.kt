package dev.notaejung.tvremote

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.view.Gravity
import android.widget.Button
import android.widget.GridLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

/**
 * 첫 화면: 권한 → 리모컨 켜기 → 셋탑에서 찾게 하기 → 셋탑 고르기 → 시험 버튼.
 * 화면은 코드로 직접 만듦 (단순하게).
 */
@SuppressLint("MissingPermission", "SetTextI18n")
class MainActivity : Activity() {

    private lateinit var statusView: TextView
    private lateinit var logView: TextView
    private lateinit var toggleBtn: Button
    private val onChange: () -> Unit = { runOnUiThread { refresh() } }

    // 필요한 권한 (안드로이드 12 이상은 블루투스 연결·검색 허용 권한이 따로 있음)
    private fun neededPermissions(): Array<String> {
        val list = mutableListOf<String>()
        if (Build.VERSION.SDK_INT >= 31) {
            list += Manifest.permission.BLUETOOTH_CONNECT     // 셋탑과 연결
            list += Manifest.permission.BLUETOOTH_ADVERTISE   // 셋탑이 폰을 찾을 수 있게
        }
        if (Build.VERSION.SDK_INT >= 33) list += Manifest.permission.POST_NOTIFICATIONS   // "켜짐" 알림
        return list.filter { checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED }.toTypedArray()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val pad = (16 * resources.displayMetrics.density).toInt()
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(pad, pad * 2, pad, pad)
        }

        root.addView(TextView(this).apply { text = "TV 리모컨 도우미"; textSize = 24f })
        statusView = TextView(this).apply { textSize = 17f; setPadding(0, pad / 2, 0, pad / 2) }
        root.addView(statusView)

        // 1) 권한
        root.addView(button("1. 권한 허용하기") {
            val need = neededPermissions()
            if (need.isEmpty()) toast("권한은 이미 모두 허용됨") else requestPermissions(need, 1)
        })
        // 2) 리모컨 켜기/끄기
        toggleBtn = button("2. 리모컨 켜기") {
            if (neededPermissions().isNotEmpty()) { toast("먼저 1번 권한을 허용하세요"); return@button }
            if (RemoteService.running) RemoteService.stop(this) else RemoteService.start(this)
            statusView.postDelayed({ refresh() }, 500)
        }
        root.addView(toggleBtn)
        // 3) 셋탑이 폰을 찾을 수 있게 (2분)
        root.addView(button("3. 셋탑에서 이 폰 찾게 하기 (2분)") {
            if (!RemoteService.running) { toast("먼저 2번 '리모컨 켜기'를 누르세요"); return@button }
            startActivity(Intent(BluetoothAdapter.ACTION_REQUEST_DISCOVERABLE)
                .putExtra(BluetoothAdapter.EXTRA_DISCOVERABLE_DURATION, 120))
        })
        // 4) 이미 짝지은 셋탑 고르기 (다시 연결용)
        root.addView(button("4. 연결할 셋탑 고르기") { pickHost() })

        // 시험 버튼 (시계 없이 폰에서 바로 눌러 보기)
        root.addView(TextView(this).apply {
            text = "시험 버튼 (폰에서 바로 셋탑으로)"; textSize = 15f; setPadding(0, pad, 0, pad / 4)
        })
        val grid = GridLayout(this).apply { columnCount = 3 }
        listOf(
            KeyMap.CH_UP, KeyMap.UP, KeyMap.VOL_UP,
            KeyMap.LEFT, KeyMap.OK, KeyMap.RIGHT,
            KeyMap.CH_DOWN, KeyMap.DOWN, KeyMap.VOL_DOWN,
            KeyMap.BACK, KeyMap.HOME, KeyMap.MUTE,
            KeyMap.PLAY_PAUSE, KeyMap.MENU, KeyMap.POWER,
        ).forEach { id ->
            val k = KeyMap.of(id)!!
            grid.addView(Button(this).apply {
                text = k.label
                setOnClickListener { HidRemote.press(id) }
                layoutParams = GridLayout.LayoutParams(
                    GridLayout.spec(GridLayout.UNDEFINED, 1f), GridLayout.spec(GridLayout.UNDEFINED, 1f)
                ).apply { width = 0 }
            })
        }
        root.addView(grid)

        // 최근 기록 (길게 눌러 복사 가능)
        logView = TextView(this).apply { textSize = 13f; setPadding(0, pad, 0, 0); setTextIsSelectable(true) }
        root.addView(logView)

        setContentView(ScrollView(this).apply { addView(root) })
    }

    override fun onResume() {
        super.onResume()
        HidRemote.addListener(onChange)
        refresh()
    }

    override fun onPause() {
        HidRemote.removeListener(onChange)
        super.onPause()
    }

    private fun button(label: String, onClick: () -> Unit) = Button(this).apply {
        text = label
        gravity = Gravity.START or Gravity.CENTER_VERTICAL
        setOnClickListener { onClick() }
    }

    private fun toast(s: String) = android.widget.Toast.makeText(this, s, android.widget.Toast.LENGTH_SHORT).show()

    // 화면 상태 글 새로 고침
    private fun refresh() {
        val perm = if (neededPermissions().isEmpty()) "허용됨" else "필요함"
        val st = when (HidRemote.status) {
            HidRemote.Status.CONNECTED -> "셋탑 연결됨 (${HidRemote.hostName})"
            HidRemote.Status.WAITING -> "리모컨 켜짐 — 셋탑 연결 기다리는 중"
            HidRemote.Status.NOT_READY -> "준비 중 / 폰 블루투스를 켜 주세요"
            HidRemote.Status.OFF -> "리모컨 꺼짐"
        }
        val saved = HidRemote.savedHost(this) ?: "없음"
        statusView.text = "권한: $perm\n상태: $st\n저장된 셋탑: $saved"
        toggleBtn.text = if (RemoteService.running) "2. 리모컨 끄기" else "2. 리모컨 켜기"
        logView.text = "최근 기록 (새 것이 위):\n${HidRemote.historyText()}"
    }

    // 폰과 짝지어진 블루투스 기기 목록에서 셋탑 고르기
    private fun pickHost() {
        if (neededPermissions().isNotEmpty()) { toast("먼저 1번 권한을 허용하세요"); return }
        val ad = (getSystemService(BLUETOOTH_SERVICE) as BluetoothManager).adapter
        val devices = ad?.bondedDevices?.toList().orEmpty()
        if (devices.isEmpty()) { toast("짝지은 기기가 없어요. 셋탑에서 먼저 이 폰을 추가하세요"); return }
        val names = devices.map { "${it.name ?: "이름 없음"}\n${it.address}" }.toTypedArray()
        AlertDialog.Builder(this)
            .setTitle("연결할 셋탑")
            .setItems(names) { _, i -> HidRemote.connectTo(this, devices[i].address) }
            .show()
    }
}
