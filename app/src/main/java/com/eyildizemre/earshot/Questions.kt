// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot

import android.content.Context
import android.util.AtomicFile
import java.io.File
import java.time.Duration
import java.time.Instant
import java.time.format.DateTimeParseException
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject

/** The answers to either question, with the name each is stored under. */
enum class Answer(val key: String) {
    YES("yes"),
    NO("no"),
    ME("me"),
    NOT_ME("not_me"),

    /** Not the user, but probably from the room all the same. */
    ROOMMATE("roommate"),

    /** Could have known, but is not sure. */
    UNSURE("unsure"),

    /** Had no way to know: asleep or away. */
    NO_IDEA("no_idea");

    companion object {
        fun of(key: String): Answer? = entries.firstOrNull { it.key == key }
    }
}

/** What a question asks, which follows from the direction of the sound, and the answers it takes. */
enum class Asked(val key: String, val answers: List<Answer>) {
    /** The kitchen's sound reached the room: "did you hear it?" */
    HEARD("heard", listOf(Answer.YES, Answer.NO, Answer.UNSURE, Answer.NO_IDEA)),

    /** The room's sound reached the kitchen: "was it you?" */
    MINE("mine", listOf(Answer.ME, Answer.NOT_ME, Answer.ROOMMATE, Answer.UNSURE, Answer.NO_IDEA));

    companion object {
        fun of(key: String): Asked? = entries.firstOrNull { it.key == key }
    }
}

/**
 * A question about one episode, that is one or more detected events close
 * together: the ids of those [events], the window they cover, and the latest
 * answer given. [sent] stays false until that answer has reached the broker.
 */
data class Question(
    val id: String,
    val asked: Asked,
    val events: List<String>,
    val start: Instant,
    val end: Instant,
    val answer: Answer? = null,
    val answeredAt: Instant? = null,
    val sent: Boolean = false,
) {
    /**
     * The answer in InfluxDB line protocol, one line for each event, stamped
     * with the time it was given: a corrected answer is a new point, and the
     * latest one counts. The event is a tag, since lines that differ only in
     * their fields would overwrite each other.
     */
    fun lines(): String {
        val answer = checkNotNull(answer)
        val nanos = checkNotNull(answeredAt).nanos()
        return events.joinToString("\n") { "selfreport,asked=${asked.key},event=$it answer=\"${answer.key}\" $nanos" }
    }

    fun toJson(): JSONObject = JSONObject()
        .put("id", id)
        .put("asked", asked.key)
        .put("events", JSONArray(events))
        .put("start", start.toString())
        .put("end", end.toString())
        .put("answer", answer?.key)
        .put("answeredAt", answeredAt?.toString())
        .put("sent", sent)

    companion object {
        /** Event ids go into the lines as tags, where other characters would need escaping. */
        private val EVENT_ID = Regex("[A-Za-z0-9_-]+")

        /**
         * The question in a message from the broker, or null if it is not one:
         * `{"id": "...", "asked": "heard", "events": ["..."], "start": "<ISO-8601>", "end": "<ISO-8601>"}`
         */
        fun parse(message: String): Question? = try {
            fromJson(JSONObject(message))
        } catch (_: JSONException) {
            null
        }

        /** A message's question, or a stored one with its answer; null if a field is missing or wrong. */
        fun fromJson(json: JSONObject): Question? = try {
            val events = json.getJSONArray("events")
            Asked.of(json.getString("asked"))?.let { asked ->
                Question(
                    id = json.getString("id"),
                    asked = asked,
                    events = List(events.length()) { events.getString(it) },
                    start = Instant.parse(json.getString("start")),
                    end = Instant.parse(json.getString("end")),
                    answer = json.optString("answer").let(Answer::of),
                    answeredAt = json.optString("answeredAt").takeIf { it.isNotEmpty() }?.let(Instant::parse),
                    sent = json.optBoolean("sent"),
                )
            }?.takeIf {
                it.id.isNotBlank() && it.start <= it.end && it.events.isNotEmpty() && it.events.all(EVENT_ID::matches)
            }
        } catch (_: JSONException) {
            null
        } catch (_: DateTimeParseException) {
            null
        }
    }
}

/** A time as line protocol writes it: nanoseconds since 1970. */
fun Instant.nanos(): Long = epochSecond * 1_000_000_000 + nano

/** How long after its window a question stays on the phone. */
private val KEPT: Duration = Duration.ofHours(24)

/** [questions] with [question] added, or null if one with its id is already there. */
fun added(questions: List<Question>, question: Question): List<Question>? =
    if (questions.any { it.id == question.id }) null else questions + question

/**
 * [questions] with [answer] given to the question [id] at [at], or null if
 * nothing changes: the same answer twice is one answer.
 */
fun answered(questions: List<Question>, id: String, answer: Answer, at: Instant): List<Question>? {
    val question = questions.firstOrNull { it.id == id } ?: return null
    if (question.answer == answer) return null
    return questions.map { if (it.id == id) it.copy(answer = answer, answeredAt = at, sent = false) else it }
}

/**
 * [questions] with [question]'s answer marked as sent, or null if the answer
 * changed while it was on its way: the new one still has to go.
 */
fun sent(questions: List<Question>, question: Question): List<Question>? =
    if (questions.none { it.id == question.id && it.answeredAt == question.answeredAt }) {
        null
    } else {
        questions.map { if (it.id == question.id) it.copy(sent = true) else it }
    }

/** [questions] without those too old at [now], or null if none is; an answer not yet sent stays until it is. */
fun kept(questions: List<Question>, now: Instant): List<Question>? =
    questions.filter { now < it.end + KEPT || (it.answer != null && !it.sent) }.takeIf { it.size < questions.size }

/** The questions on this phone, kept in one JSON file in the app's private storage. */
object Questions {
    private lateinit var file: AtomicFile
    private val questions = MutableStateFlow<List<Question>>(emptyList())
    val all: StateFlow<List<Question>> = questions

    /** Reads the stored questions; one that an older version wrote in another form is left out. */
    fun load(context: Context) = synchronized(this) {
        file = AtomicFile(File(context.filesDir, "questions.json"))
        if (file.baseFile.exists()) {
            val array = JSONArray(String(file.readFully(), Charsets.UTF_8))
            questions.value = List(array.length()) { Question.fromJson(array.getJSONObject(it)) }.filterNotNull()
        }
    }

    /** Adds [question]; true if it was new. */
    fun add(question: Question) = update { added(it, question) }

    fun answer(id: String, answer: Answer) = update { answered(it, id, answer, Instant.now()) }

    fun markSent(question: Question) = update { sent(it, question) }

    /** Drops the questions that are too old; true if there were any. */
    fun prune() = update { kept(it, Instant.now()) }

    fun unsent(): List<Question> = questions.value.filter { it.answer != null && !it.sent }

    fun open(): List<Question> = questions.value.filter { it.answer == null }

    private fun update(change: (List<Question>) -> List<Question>?): Boolean = synchronized(this) {
        val next = change(questions.value) ?: return false
        val out = file.startWrite()
        try {
            out.write(JSONArray(next.map(Question::toJson)).toString().toByteArray(Charsets.UTF_8))
            file.finishWrite(out)
        } catch (e: Exception) {
            file.failWrite(out)
            throw e
        }
        questions.value = next
        true
    }
}
