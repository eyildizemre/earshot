package com.eyildizemre.earshot

import android.content.Context
import android.util.AtomicFile
import java.io.File
import java.time.Instant
import java.time.format.DateTimeParseException
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject

/** The answers to "did you make sound in this interval?", with the name each is stored under. */
enum class Answer(val key: String) {
    ME("me"),
    NOT_ME("not_me"),
    UNSURE("unsure"),
    ROOMMATE("roommate");

    companion object {
        fun of(key: String): Answer? = entries.firstOrNull { it.key == key }
    }
}

/**
 * A question about one detected event: its id (the event's, through which the
 * answer later joins the event's features), the window it covers, a note from
 * the server, and the latest answer given. [sent] stays false until that answer
 * has reached the broker.
 */
data class Question(
    val id: String,
    val start: Instant,
    val end: Instant,
    val note: String = "",
    val answer: Answer? = null,
    val answeredAt: Instant? = null,
    val sent: Boolean = false,
) {
    /**
     * The answer as one line of InfluxDB line protocol, stamped with the time it
     * was given: a corrected answer is a new point, and the latest one counts.
     */
    fun line(): String {
        val answer = checkNotNull(answer)
        val at = checkNotNull(answeredAt)
        val nanos = at.epochSecond * 1_000_000_000 + at.nano
        return "selfreport question=${quoted(id)},answer=${quoted(answer.key)} $nanos"
    }

    fun toJson(): JSONObject = JSONObject()
        .put("id", id)
        .put("start", start.toString())
        .put("end", end.toString())
        .put("note", note)
        .put("answer", answer?.key)
        .put("answeredAt", answeredAt?.toString())
        .put("sent", sent)

    companion object {
        /**
         * The question in a message from the broker:
         * `{"id": "...", "start": "<ISO-8601>", "end": "<ISO-8601>", "note": "..."}`,
         * with the note optional. Null if the message is not one.
         */
        fun parse(message: String): Question? = try {
            val json = JSONObject(message)
            Question(
                id = json.getString("id"),
                start = Instant.parse(json.getString("start")),
                end = Instant.parse(json.getString("end")),
                note = if (json.isNull("note")) "" else json.getString("note"),
            ).takeIf { it.id.isNotBlank() && it.start <= it.end }
        } catch (_: JSONException) {
            null
        } catch (_: DateTimeParseException) {
            null
        }

        fun fromJson(json: JSONObject) = Question(
            id = json.getString("id"),
            start = Instant.parse(json.getString("start")),
            end = Instant.parse(json.getString("end")),
            note = json.getString("note"),
            answer = json.optString("answer").let(Answer::of),
            answeredAt = json.optString("answeredAt").takeIf { it.isNotEmpty() }?.let(Instant::parse),
            sent = json.getBoolean("sent"),
        )
    }
}

/** A string field value in line protocol: quoted, with `"` and `\` escaped. */
private fun quoted(value: String) = "\"" + value.replace("\\", "\\\\").replace("\"", "\\\"") + "\""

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

/** The questions on this phone, kept in one JSON file in the app's private storage. */
object Questions {
    private lateinit var file: AtomicFile
    private val questions = MutableStateFlow<List<Question>>(emptyList())
    val all: StateFlow<List<Question>> = questions

    fun load(context: Context) = synchronized(this) {
        file = AtomicFile(File(context.filesDir, "questions.json"))
        if (file.baseFile.exists()) {
            val array = JSONArray(String(file.readFully(), Charsets.UTF_8))
            questions.value = List(array.length()) { Question.fromJson(array.getJSONObject(it)) }
        }
    }

    /** Adds [question]; true if it was new. */
    fun add(question: Question) = update { added(it, question) }

    fun answer(id: String, answer: Answer) = update { answered(it, id, answer, Instant.now()) }

    fun markSent(question: Question) = update { sent(it, question) }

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
