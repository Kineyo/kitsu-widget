#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kitsu.h"

static void test_queue(void) {
    kitsu_queue_t q;
    assert(kitsu_queue_init(&q) == 0);

    kitsu_event_t ev1 = { .type = EVT_CLICK };
    ev1.data.click.button = 1;
    ev1.data.click.pressed = true;

    kitsu_event_t ev2 = { .type = EVT_WINDOW };
    snprintf(ev2.data.window.title, sizeof(ev2.data.window.title), "neovim");
    snprintf(ev2.data.window.app_id, sizeof(ev2.data.window.app_id), "foot");

    assert(kitsu_queue_push(&q, &ev1));
    assert(kitsu_queue_push(&q, &ev2));

    kitsu_event_t out = {0};
    assert(kitsu_queue_pop(&q, &out));
    assert(out.type == EVT_CLICK && out.data.click.button == 1 && out.data.click.pressed);

    memset(&out, 0, sizeof(out));
    assert(kitsu_queue_pop(&q, &out));
    assert(out.type == EVT_WINDOW && strcmp(out.data.window.title, "neovim") == 0);

    assert(!kitsu_queue_pop(&q, &out));

    /* Priority push must never drop EVT_AI_RESULT even when queue is completely full */
    for (int i = 0; i < KITSU_QUEUE_CAP; i++) {
        kitsu_event_t filler = { .type = EVT_WINDOW };
        snprintf(filler.data.window.title, sizeof(filler.data.window.title), "win-%d", i);
        assert(kitsu_queue_push(&q, &filler));
    }
    kitsu_event_t extra = { .type = EVT_WINDOW };
    assert(!kitsu_queue_push(&q, &extra));

    kitsu_event_t ai_ev = { .type = EVT_AI_RESULT };
    ai_ev.data.ai.job_id = 99;
    ai_ev.data.ai.ok = true;
    snprintf(ai_ev.data.ai.text, sizeof(ai_ev.data.ai.text), "respuesta prioritaria");
    assert(kitsu_queue_push_priority(&q, &ai_ev));

    bool found_ai = false;
    int popped = 0;
    while (kitsu_queue_pop(&q, &out)) {
        popped++;
        if (out.type == EVT_AI_RESULT && out.data.ai.job_id == 99) {
            assert(out.data.ai.ok);
            assert(strcmp(out.data.ai.text, "respuesta prioritaria") == 0);
            found_ai = true;
        }
    }
    assert(popped == KITSU_QUEUE_CAP);
    assert(found_ai);

    kitsu_queue_destroy(&q);
}

static void test_utf8_and_escape(void) {
    /* Valid UTF-8 preserved */
    char s1[64] = "Hola, Kitsu! \xc3\xb1\xc3\xa1\xc3\xa9\xc3\xad\xc3\xb3\xc3\xba";
    utf8_sanitize_inplace(s1, sizeof(s1) - 1);
    assert(strcmp(s1, "Hola, Kitsu! \xc3\xb1\xc3\xa1\xc3\xa9\xc3\xad\xc3\xb3\xc3\xba") == 0);

    /* Trailing truncated 2-byte Cyrillic 0xd0 stripped even when len <= max_bytes */
    char s2[32] = "hola\xd0";
    utf8_sanitize_inplace(s2, sizeof(s2) - 1);
    assert(strcmp(s2, "hola") == 0);

    /* Trailing truncated 3-byte and 4-byte sequences stripped */
    char s3[32] = "ok\xe3\x81";
    utf8_sanitize_inplace(s3, sizeof(s3) - 1);
    assert(strcmp(s3, "ok") == 0);

    char s4[32] = "ok\xf0\x9f\x9a";
    utf8_sanitize_inplace(s4, sizeof(s4) - 1);
    assert(strcmp(s4, "ok") == 0);

    /* Truncation at max_bytes inside multi-byte UTF-8 trims cleanly */
    char s5[32] = "a\xc3\xb1" "b";
    utf8_sanitize_inplace(s5, 2);
    assert(strcmp(s5, "a") == 0);

    /* Invalid interior bytes sanitized without leaving broken UTF-8 */
    char s6[32] = "ab\xff\x80" "cd";
    utf8_sanitize_inplace(s6, sizeof(s6) - 1);
    assert(strchr(s6, '\xff') == NULL);
    assert(strchr(s6, '\x80') == NULL);
    assert(strstr(s6, "ab") != NULL && strstr(s6, "cd") != NULL);

    /* json_escape UTF-8 boundary safety on tiny destination buffer */
    char esc_small[3] = {0};
    json_escape("a\xc3\xb1", esc_small, sizeof(esc_small));
    assert(strcmp(esc_small, "a") == 0);

    char esc_3b[4] = {0};
    json_escape("a\xe3\x81\x82", esc_3b, sizeof(esc_3b));
    assert(strcmp(esc_3b, "a") == 0);
}

static void test_json_mini(void) {
    char esc[128];
    json_escape("hola \"kitsu\"\nlinea2\t\\x", esc, sizeof(esc));
    assert(strstr(esc, "\\\"kitsu\\\"") != NULL);
    assert(strstr(esc, "\\n") != NULL);
    assert(strstr(esc, "\\t") != NULL);
    assert(strstr(esc, "\\\\x") != NULL);

    /* Ensure top-level vs nested key precedence & control escapes decode properly */
    const char *nested =
        "{\"meta\":{\"name\":\"wrong\",\"only_inner\":\"hidden\"},\"name\":\"kitsu\\tok\\b\\f\",\"count\":3}";
    char val[64] = {0};
    assert(json_extract_string(nested, "name", val, sizeof(val)));
    assert(strcmp(val, "kitsu\tok\b\f") == 0);

    /* Cross-object key isolation: lookup in one JSON object must not bleed into a following object */
    const char *two_objs = "{\"first\":\"ok\"},{\"secret\":\"leaked\"}";
    char leaked[64] = {0};
    assert(!json_extract_string(two_objs, "secret", leaked, sizeof(leaked)));

    /* Strict integer delimiter validation */
    int cnt = 0;
    assert(json_extract_int(nested, "count", &cnt));
    assert(cnt == 3);
    assert(json_extract_int("{\"neg\": -42}", "neg", &cnt) && cnt == -42);
    assert(!json_extract_int("{\"bad\": 123abc}", "bad", &cnt));
    assert(!json_extract_int("{\"flt\": 12.5}", "flt", &cnt));

    /* LLM reply extraction: normal + <think>...</think> */
    const char *llm_normal =
        "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"Buen dia\"}}]}";
    char reply[128] = {0};
    assert(json_extract_nested_content(llm_normal, reply, sizeof(reply)));
    assert(strcmp(reply, "Buen dia") == 0);

    const char *llm_json =
        "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"<think>oculto</think>Hola\\nKitsu\"}}]}";
    memset(reply, 0, sizeof(reply));
    assert(json_extract_nested_content(llm_json, reply, sizeof(reply)));
    assert(strcmp(reply, "Hola Kitsu") == 0);

    /* Unclosed <think> must not wipe the whole output */
    const char *llm_unclosed =
        "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"<think>pensamiento util\"}}]}";
    memset(reply, 0, sizeof(reply));
    assert(json_extract_nested_content(llm_unclosed, reply, sizeof(reply)));
    assert(strlen(reply) > 0);
    assert(strstr(reply, "<think>") == NULL);

    /* Orphan </think> keeps content after closing tag */
    const char *llm_orphan =
        "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"borrador</think>Respuesta final\"}}]}";
    memset(reply, 0, sizeof(reply));
    assert(json_extract_nested_content(llm_orphan, reply, sizeof(reply)));
    assert(strcmp(reply, "Respuesta final") == 0);

    /* reasoning_content fallback when content is empty or null */
    const char *llm_rc_empty =
        "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"\",\"reasoning_content\":\"Fallback razonado\"}}]}";
    memset(reply, 0, sizeof(reply));
    assert(json_extract_nested_content(llm_rc_empty, reply, sizeof(reply)));
    assert(strcmp(reply, "Fallback razonado") == 0);

    const char *llm_rc_null =
        "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":null,\"reasoning_content\":\"Fallback nulo\"}}]}";
    memset(reply, 0, sizeof(reply));
    assert(json_extract_nested_content(llm_rc_null, reply, sizeof(reply)));
    assert(strcmp(reply, "Fallback nulo") == 0);

    /* Cross-object isolation inside choices/message: empty message must not steal sibling content */
    const char *llm_sibling =
        "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"\"},\"extra\":{\"content\":\"wrong\"}}]}";
    memset(reply, 0, sizeof(reply));
    assert(!json_extract_nested_content(llm_sibling, reply, sizeof(reply)));
}

static void test_text_helpers(void) {
    char enc[128];
    url_encode("LFM3 1.7B/test?a=1", enc, sizeof(enc));
    assert(strstr(enc, "%20") != NULL);
    assert(strstr(enc, "%2F") != NULL);

    char html_out[128];
    strip_html_tags("<b>Hola</b> &amp; <i>Adios</i>", html_out, sizeof(html_out));
    assert(strcmp(html_out, "Hola & Adios") == 0);

    char lrc_out[128];
    const char *lrc = "[00:10.50]Primera linea\n[00:20.00]Segunda linea";
    lrc_strip_timestamps(lrc, lrc_out, sizeof(lrc_out), 10);
    assert(strstr(lrc_out, "Primera linea") != NULL);
    assert(strstr(lrc_out, "Segunda linea") != NULL);
    assert(strstr(lrc_out, "[00:") == NULL);

    assert(kitsu_state_from_name("music_coding") == STATE_MUSIC_CODING);
    assert(kitsu_mode_from_name("widget") == MODE_WIDGET);
    assert(strcmp(kitsu_mode_name(MODE_ASSISTANT), "assistant") == 0);
}

static void test_config_defaults(void) {
    kitsu_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    kitsu_config_default(&cfg);

    assert(cfg.mode == MODE_ASSISTANT);
    assert(cfg.assistant_fps == 20);
    assert(cfg.assistant_max_h == 220);
}

int main(void) {
    test_queue();
    test_utf8_and_escape();
    test_json_mini();
    test_text_helpers();
    test_config_defaults();
    printf("[test_c11] ALL C11 TESTS PASSED\n");
    return 0;
}
