package dev.notaejung.tvremote

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder

/**
 * 리모컨을 켜 두는 서비스 (상단에 "TV 리모컨 켜짐" 알림이 계속 보임).
 * 폰이 리모컨으로 등록된 상태를 앱 화면이 닫혀도 유지하기 위해 필요함.
 */
class RemoteService : Service() {

    companion object {
        private const val CHANNEL = "remote"
        private const val NOTI_ID = 1
        @Volatile var running = false; private set

        fun start(ctx: Context) {
            ctx.startForegroundService(Intent(ctx, RemoteService::class.java))
        }

        fun stop(ctx: Context) {
            ctx.stopService(Intent(ctx, RemoteService::class.java))
        }
    }

    // 상태가 바뀌면 알림 글도 바꿈
    private val onChange: () -> Unit = { updateNotification() }

    override fun onCreate() {
        super.onCreate()
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(
            NotificationChannel(CHANNEL, "TV 리모컨 상태", NotificationManager.IMPORTANCE_LOW)
        )
        val n = buildNotification()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(NOTI_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
        } else {
            startForeground(NOTI_ID, n)
        }
        running = true
        HidRemote.addListener(onChange)
        HidRemote.start(this)
        WatchBridge.listenForStatus(this)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        HidRemote.start(this)   // 블루투스를 나중에 켠 경우 다시 시도
        return START_STICKY
    }

    override fun onDestroy() {
        HidRemote.removeListener(onChange)
        HidRemote.stop(this)
        running = false
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun statusText(): String = when (HidRemote.status) {
        HidRemote.Status.CONNECTED -> "셋탑 연결됨: ${HidRemote.hostName}"
        HidRemote.Status.WAITING -> "셋탑 연결 기다리는 중"
        HidRemote.Status.NOT_READY -> "준비 중 (블루투스 확인)"
        HidRemote.Status.OFF -> "꺼짐"
    }

    private fun buildNotification(): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE
        )
        return Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_remote_fg)
            .setContentTitle("TV 리모컨 켜짐")
            .setContentText(statusText())
            .setContentIntent(open)
            .setOngoing(true)
            .build()
    }

    private fun updateNotification() {
        if (!running) return
        getSystemService(NotificationManager::class.java).notify(NOTI_ID, buildNotification())
    }
}
