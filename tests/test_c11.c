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
    kitsu_queue_destroy(&q);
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
        "{\"meta\":{\"name\":\"wrong\"},\"name\":\"kitsu\\tok\\b\\f\",\"count\":3}";
    char val[64] = {0};
    assert(json_extract_string(nested, "name", val, sizeof(val)));
    assert(strcmp(val, "kitsu\tok\b\f") == 0);

    int cnt = 0;
    assert(json_extract_int(nested, "count", &cnt));
    assert(cnt == 3);

    const char *llm_json =
        "{\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"<think>oculto</think>Hola\\nKitsu\"}}]}";
    char reply[64] = {0};
    assert(json_extract_nested_content(llm_json, reply, sizeof(reply)));
    assert(strcmp(reply, "Hola Kitsu") == 0);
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
    test_json_mini();
    test_text_helpers();
    test_config_defaults();
    printf("[test_c11] ALL C11 TESTS PASSED\n");
    return 0;
}
