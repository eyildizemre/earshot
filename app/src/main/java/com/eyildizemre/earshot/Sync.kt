package com.eyildizemre.earshot

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import androidx.core.content.edit
import android.content.Intent
import android.util.Log
import androidx.work.Constraints
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.ExistingWorkPolicy
import androidx.work.NetworkType
import androidx.work.OneTimeWorkRequestBuilder
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.Worker
import androidx.work.WorkerParameters
import java.time.Instant
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** The outcome of the last visit to the broker, shown on the main screen. */
data class SyncStatus(val at: Instant? = null, val error: String? = null)

/**
 * Visits the broker every 15 minutes (WorkManager's shortest period), and at
 * once when asked: on opening the app and when there is something to send. The
 * work survives the app being swiped away and the phone restarting.
 */
object Sync {
    private const val TAG = "Sync"
    private const val PERIODIC = "poll"
    private const val ONCE = "sync"
    private const val FILE = "sync"

    private val online = Constraints.Builder().setRequiredNetworkType(NetworkType.CONNECTED).build()
    private val state = MutableStateFlow(SyncStatus())
    val status: StateFlow<SyncStatus> = state

    fun load(context: Context) {
        val prefs = context.getSharedPreferences(FILE, Context.MODE_PRIVATE)
        state.value = SyncStatus(
            at = prefs.getString("at", null)?.let(Instant::parse),
            error = prefs.getString("error", null),
        )
    }

    /** Starts the periodic visits, unless they already run. */
    fun schedule(context: Context) {
        val request = PeriodicWorkRequestBuilder<SyncWorker>(15, TimeUnit.MINUTES).setConstraints(online).build()
        WorkManager.getInstance(context).enqueueUniquePeriodicWork(PERIODIC, ExistingPeriodicWorkPolicy.KEEP, request)
    }

    /** A visit as soon as the phone is online, after any that is already queued. */
    fun now(context: Context) {
        val request = OneTimeWorkRequestBuilder<SyncWorker>().setConstraints(online).build()
        WorkManager.getInstance(context).enqueueUniqueWork(ONCE, ExistingWorkPolicy.APPEND_OR_REPLACE, request)
    }

    /**
     * One visit: stores the questions that arrive, sends the answers and notices
     * not yet sent, drops old questions, and notifies if a new one came. One
     * visit at a time, since a second connection with the same client id would
     * end the first. False if the broker could not be reached.
     */
    fun run(context: Context): Boolean = synchronized(this) {
        val settings = BrokerSettings.load(context)
        if (!settings.complete) return true
        val answers = Questions.unsent().map { Message(it.lines()) { Questions.markSent(it) } }
        val notices = Notices.unsent(context).map { Message(Notices.line(it)) { Notices.markSent(context, it) } }
        val arrived = AtomicInteger()
        val error = try {
            Broker.visit(
                settings,
                answers + notices,
                onQuestion = { message ->
                    val question = Question.parse(message)
                    if (question == null) Log.w(TAG, "Not a question: $message")
                    else if (Questions.add(question)) arrived.incrementAndGet()
                },
            )
            null
        } catch (e: Exception) {
            Log.w(TAG, "Visit failed", e)
            e.message ?: e.javaClass.simpleName
        }
        record(context, SyncStatus(Instant.now(), error))
        val dropped = Questions.prune()
        val open = Questions.open().size
        // Questions stored before a connection broke are new all the same.
        if (arrived.get() > 0) Notifications.show(context, open)
        else if (dropped && open == 0) Notifications.cancel(context)
        return error == null
    }

    private fun record(context: Context, status: SyncStatus) {
        context.getSharedPreferences(FILE, Context.MODE_PRIVATE).edit {
            putString("at", status.at?.toString())
            putString("error", status.error)
        }
        state.value = status
    }
}

class SyncWorker(context: Context, params: WorkerParameters) : Worker(context, params) {
    override fun doWork(): Result = if (Sync.run(applicationContext)) Result.success() else Result.retry()
}

/** The one notification the app posts, silent at any hour: how many questions are open. */
object Notifications {
    private const val CHANNEL = "questions"
    private const val ID = 1

    fun createChannel(context: Context) {
        val channel = NotificationChannel(
            CHANNEL,
            context.getString(R.string.channel_questions),
            NotificationManager.IMPORTANCE_LOW, // no sound, no vibration
        )
        context.getSystemService(NotificationManager::class.java).createNotificationChannel(channel)
    }

    fun show(context: Context, open: Int) {
        if (open == 0) return cancel(context)
        val intent = PendingIntent.getActivity(
            context,
            0,
            Intent(context, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP),
            PendingIntent.FLAG_IMMUTABLE,
        )
        val notification = Notification.Builder(context, CHANNEL)
            .setSmallIcon(R.drawable.mark)
            .setContentTitle(context.resources.getQuantityString(R.plurals.questions_waiting, open, open))
            .setContentIntent(intent)
            .setAutoCancel(true)
            .build()
        context.getSystemService(NotificationManager::class.java).notify(ID, notification)
    }

    /** False while the user has not allowed them, or has turned them off. */
    fun allowed(context: Context) = context.getSystemService(NotificationManager::class.java).areNotificationsEnabled()

    fun cancel(context: Context) {
        context.getSystemService(NotificationManager::class.java).cancel(ID)
    }
}
