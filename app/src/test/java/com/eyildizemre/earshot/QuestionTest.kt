package com.eyildizemre.earshot

import java.time.Instant
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class QuestionTest {
    private val question = Question("ev-1", Instant.parse("2026-12-06T18:10:00Z"), Instant.parse("2026-12-06T18:25:00Z"))
    private val noon = Instant.parse("2026-12-06T12:00:00Z")

    @Test
    fun parsesAQuestion() {
        val parsed = Question.parse(
            """{"id": "ev-1", "start": "2026-12-06T18:10:00Z", "end": "2026-12-06T18:25:00Z", "note": "kitchen"}""",
        )
        assertEquals(question.copy(note = "kitchen"), parsed)
    }

    @Test
    fun theNoteIsOptional() {
        val message = """{"id": "ev-1", "start": "2026-12-06T18:10:00Z", "end": "2026-12-06T18:25:00Z"}"""
        assertEquals(question, Question.parse(message))
        assertEquals(question, Question.parse(message.replace("}", ", \"note\": null}")))
    }

    @Test
    fun refusesWhatIsNotAQuestion() {
        assertNull(Question.parse("hello"))
        assertNull(Question.parse("""{"id": "ev-1", "start": "6 Dec", "end": "2026-12-06T18:25:00Z"}"""))
        assertNull(Question.parse("""{"start": "2026-12-06T18:10:00Z", "end": "2026-12-06T18:25:00Z"}"""))
        assertNull(Question.parse("""{"id": " ", "start": "2026-12-06T18:10:00Z", "end": "2026-12-06T18:25:00Z"}"""))
        assertNull(Question.parse("""{"id": "ev-1", "start": "2026-12-06T18:25:00Z", "end": "2026-12-06T18:10:00Z"}"""))
    }

    @Test
    fun theAnswerIsOneLineStampedWhenGiven() {
        val at = Instant.parse("2026-12-06T19:00:00.123456789Z")
        val line = question.copy(id = "a\"b\\c", answer = Answer.NOT_ME, answeredAt = at).line()
        assertEquals("""selfreport question="a\"b\\c",answer="not_me" 1796583600123456789""", line)
    }

    @Test
    fun keepsWhatItStoresAcrossJson() {
        val answered = question.copy(note = "n", answer = Answer.ROOMMATE, answeredAt = noon, sent = true)
        assertEquals(answered, Question.fromJson(answered.toJson()))
        assertEquals(question, Question.fromJson(question.toJson()))
    }

    @Test
    fun aQuestionArrivesOnce() {
        val list = added(emptyList(), question)!!
        assertNull(added(list, question.copy(note = "again")))
    }

    @Test
    fun theSameAnswerTwiceIsOneAnswer() {
        val list = answered(listOf(question), "ev-1", Answer.ME, noon)!!
        assertNull(answered(list, "ev-1", Answer.ME, noon.plusSeconds(1)))
    }

    @Test
    fun aCorrectionIsANewAnswerToSend() {
        val first = answered(listOf(question), "ev-1", Answer.ME, noon)!!
        val sentOnce = sent(first, first.single())!!
        val corrected = answered(sentOnce, "ev-1", Answer.UNSURE, noon.plusSeconds(60))!!.single()
        assertEquals(Answer.UNSURE, corrected.answer)
        assertEquals(noon.plusSeconds(60), corrected.answeredAt)
        assertEquals(false, corrected.sent)
    }

    @Test
    fun anAnswerChangedOnItsWayStaysUnsent() {
        val first = answered(listOf(question), "ev-1", Answer.ME, noon)!!
        val corrected = answered(first, "ev-1", Answer.NOT_ME, noon.plusSeconds(5))!!
        assertNull(sent(corrected, first.single()))
    }
}
