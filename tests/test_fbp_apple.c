#include "fbp_apple.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        failures++; \
    } \
} while (0)

static void test_cache_and_render(void)
{
    char text[] =
        "[n]@guidance_maneuver\n"
        "AfterManeuverRoadName::进入 甲路\n"
        "DistanceBetweenManeuver::120\n"
        "DrivingSide::0\n"
        "Index::2\n"
        "ManeuverDescription::左转进入甲路\n"
        "ManeuverType::1\n"
        "[n]@guidance_maneuver\n"
        "AfterManeuverRoadName::进入 乙路\n"
        "Index::3\n"
        "ManeuverType::2\n"
        "ManeuverDescription::右转进入乙路\n";
    fbp_apple_cache cache;
    const fbp_apple_maneuver *entry;
    char rendered[1024];
    size_t size;
    fbp_pps_object object;

    fbp_apple_cache_init(&cache);
    CHECK(fbp_apple_cache_ingest(&cache, text, strlen(text)) == FBP1_OK);
    entry = fbp_apple_cache_find(&cache, 2);
    CHECK(entry != NULL);
    CHECK(entry->has_type && entry->type == 1);
    CHECK(strcmp(entry->after_road, "进入 甲路") == 0);
    CHECK(strcmp(entry->instruction, "左转进入甲路") == 0);
    entry = fbp_apple_cache_find(&cache, 3);
    CHECK(entry != NULL);
    CHECK(entry->has_type && entry->type == 2);
    CHECK(strcmp(entry->after_road, "进入 乙路") == 0);

    size = fbp_apple_render_maneuver(
        fbp_apple_cache_find(&cache, 2), rendered, sizeof(rendered));
    CHECK(size != 0);
    CHECK(fbp_pps_parse(rendered, size, sizeof(rendered), &object) == FBP1_OK);
    CHECK(strcmp(fbp_pps_get_string(&object, "Index"), "2") == 0);
    CHECK(strcmp(fbp_pps_get_string(&object, "ManeuverType"), "1") == 0);
    CHECK(strcmp(fbp_pps_get_string(&object, "AfterManeuverRoadName"),
                 "进入 甲路") == 0);
}

static void test_current_list(void)
{
    char text[] =
        "[n]@guidance\n"
        "RouteGuidanceManeuverCurrentList:json:[2,3]\n";
    fbp_pps_object object;
    uint16_t index = 99;
    uint16_t indices[4] = {0};

    CHECK(fbp_pps_parse(text, strlen(text), sizeof(text), &object) == FBP1_OK);
    CHECK(fbp_apple_current_index(&object, &index));
    CHECK(index == 2);
    CHECK(fbp_apple_current_indices(&object, indices, 4u) == 2u);
    CHECK(indices[0] == 2 && indices[1] == 3);
}

static void test_object_delete(void)
{
    fbp_apple_cache cache;
    char add[] =
        "[n]@guidance_maneuver\n"
        "Index::7\n"
        "ManeuverType::3\n";
    char del[] =
        "-@guidance_maneuver\n";

    fbp_apple_cache_init(&cache);
    CHECK(fbp_apple_cache_ingest(&cache, add, strlen(add)) == FBP1_OK);
    CHECK(fbp_apple_cache_find(&cache, 7) != NULL);
    CHECK(fbp_apple_cache_ingest(&cache, del, strlen(del)) == FBP1_OK);
    CHECK(fbp_apple_cache_find(&cache, 7) != NULL);
    CHECK(fbp_apple_cache_take_reopen_request(&cache) == 1);
    CHECK(fbp_apple_cache_take_reopen_request(&cache) == 0);
}

static void test_contextual_departure(void)
{
    fbp_apple_cache cache;
    const fbp_apple_maneuver *entry;
    char text[] =
        "@guidance_maneuver\n"
        "Index::0\n"
        "ManeuverType::11\n"
        "ManeuverDescription::从324省道出发\n"
        "@guidance_maneuver\n"
        "Index::1\n"
        "ManeuverType::1\n"
        "AfterManeuverRoadName::324省道\n";

    fbp_apple_cache_init(&cache);
    CHECK(fbp_apple_cache_ingest(&cache, text, strlen(text)) == FBP1_OK);
    entry = fbp_apple_cache_find(&cache, 0);
    CHECK(fbp_apple_is_contextual_maneuver(entry));
    entry = fbp_apple_cache_find(&cache, 1);
    CHECK(!fbp_apple_is_contextual_maneuver(entry));
}

static void test_delta_without_index(void)
{
    fbp_apple_cache cache;
    const fbp_apple_maneuver *entry;
    char full[] =
        "[n]@guidance_maneuver\n"
        "Index::4\n"
        "ManeuverType::1\n"
        "AfterManeuverRoadName::旧路名\n";
    char delta[] =
        "ManeuverType::2\n"
        "AfterManeuverRoadName::新路名\n";
    char partial_a[] = "ManeuverDescription::右转";
    char partial_b[] = "进入新路名\n";

    fbp_apple_cache_init(&cache);
    CHECK(fbp_apple_cache_ingest(&cache, full, strlen(full)) == FBP1_OK);
    CHECK(fbp_apple_cache_ingest(&cache, delta, strlen(delta)) == FBP1_OK);
    entry = fbp_apple_cache_find(&cache, 4);
    CHECK(entry != NULL);
    CHECK(entry->has_type && entry->type == 2);
    CHECK(strcmp(entry->after_road, "新路名") == 0);
    CHECK(fbp_apple_cache_ingest(
              &cache, partial_a, strlen(partial_a)) == FBP1_OK);
    CHECK(fbp_apple_cache_ingest(
              &cache, partial_b, strlen(partial_b)) == FBP1_OK);
    CHECK(strcmp(entry->instruction, "右转进入新路名") == 0);
}

static void test_long_route_ring(void)
{
    fbp_apple_cache cache;
    char text[160];
    int i;

    fbp_apple_cache_init(&cache);
    for (i = 0; i < 130; i++) {
        int size = snprintf(
            text, sizeof(text),
            "[n]@guidance_maneuver\n"
            "Index::%d\n"
            "ManeuverType::1\n"
            "AfterManeuverRoadName::路%d\n",
            i, i);
        CHECK(size > 0 && (size_t)size < sizeof(text));
        CHECK(fbp_apple_cache_ingest(
                  &cache, text, (size_t)size) == FBP1_OK);
    }
    CHECK(fbp_apple_cache_find(&cache, 129) != NULL);
    CHECK(fbp_apple_cache_find(&cache, 0) == NULL);
    CHECK(fbp_apple_cache_find(&cache, 2) != NULL);
}

static void test_route_generation_refresh(void)
{
    fbp_apple_cache cache;
    fbp_apple_maneuver selected;
    fbp_pps_object guidance;
    char guidance_text[] =
        "[n]@guidance\n"
        "RouteGuidanceManeuverCurrentList:json:[0,1]\n";
    char initial[] =
        "@guidance_maneuver\n"
        "Index::0\n"
        "ManeuverType::11\n"
        "@guidance_maneuver\n"
        "Index::1\n"
        "ManeuverType::2\n"
        "AfterManeuverRoadName::旧路\n";
    char refreshed[] =
        "@guidance_maneuver\n"
        "Index::1\n"
        "ManeuverType::47\n"
        "AfterManeuverRoadName::新路\n";
    uint16_t selected_index = 0xFFFFu;
    uint16_t missing_index = 0xFFFFu;

    fbp_apple_cache_init(&cache);
    CHECK(fbp_apple_cache_ingest(
              &cache, initial, strlen(initial)) == FBP1_OK);
    CHECK(fbp_pps_parse(
              guidance_text, strlen(guidance_text),
              sizeof(guidance_text), &guidance) == FBP1_OK);

    fbp_apple_cache_begin_route(&cache);
    CHECK(fbp_apple_cache_find_current(&cache, 0) == NULL);
    CHECK(fbp_apple_cache_find_current(&cache, 1) == NULL);
    CHECK(fbp_apple_is_contextual_maneuver(
              fbp_apple_cache_find(&cache, 0)));

    CHECK(fbp_apple_cache_ingest(
              &cache, refreshed, strlen(refreshed)) == FBP1_OK);
    CHECK(fbp_apple_select_current(
              &cache, &guidance, &selected_index, &missing_index,
              &selected) == 1);
    CHECK(selected_index == 1u);
    CHECK(selected.type == 47);
    CHECK(strcmp(selected.after_road, "新路") == 0);
}

static void test_actual_guidance(const char *path, uint16_t expected)
{
    FILE *file = fopen(path, "rb");
    char text[4096];
    size_t size;
    fbp_pps_object object;
    uint16_t index = 0xFFFF;

    CHECK(file != NULL);
    if (file == NULL) {
        return;
    }
    size = fread(text, 1, sizeof(text) - 1u, file);
    fclose(file);
    CHECK(size != 0);
    CHECK(fbp_pps_parse(text, size, sizeof(text), &object) == FBP1_OK);
    CHECK(fbp_apple_current_index(&object, &index));
    CHECK(index == expected);
}

static void test_actual_apple_departure(
    const char *guidance_path,
    const char *delta_path
)
{
    FILE *file;
    char guidance[4096];
    char delta[8192];
    size_t guidance_size;
    size_t delta_size;
    fbp_pps_object object;
    fbp_apple_cache cache;
    fbp_apple_maneuver selected;
    const fbp_apple_maneuver *entry;
    uint16_t selected_index = 0xFFFFu;
    uint16_t missing_index = 0xFFFFu;
    uint16_t indices[4] = {0};

    file = fopen(guidance_path, "rb");
    CHECK(file != NULL);
    if (file == NULL) {
        return;
    }
    guidance_size = fread(
        guidance, 1, sizeof(guidance) - 1u, file);
    fclose(file);
    file = fopen(delta_path, "rb");
    CHECK(file != NULL);
    if (file == NULL) {
        return;
    }
    delta_size = fread(delta, 1, sizeof(delta) - 1u, file);
    fclose(file);

    CHECK(fbp_pps_parse(
              guidance, guidance_size, sizeof(guidance), &object) == FBP1_OK);
    CHECK(fbp_apple_current_indices(&object, indices, 4u) == 2u);
    CHECK(indices[0] == 0 && indices[1] == 1);

    fbp_apple_cache_init(&cache);
    CHECK(fbp_apple_cache_ingest(&cache, delta, delta_size) == FBP1_OK);
    CHECK(fbp_apple_is_contextual_maneuver(
              fbp_apple_cache_find(&cache, indices[0])));
    entry = fbp_apple_cache_find(&cache, indices[1]);
    CHECK(!fbp_apple_is_contextual_maneuver(entry));
    CHECK(entry != NULL && entry->has_type && entry->type == 1);
    CHECK(fbp_apple_select_current(
              &cache, &object, &selected_index, &missing_index,
              &selected) == 1);
    CHECK(selected_index == 1u);
    CHECK(selected.has_type && selected.type == 1);
}

int main(int argc, char **argv)
{
    int i;

    test_cache_and_render();
    test_current_list();
    test_object_delete();
    test_contextual_departure();
    test_delta_without_index();
    test_long_route_ring();
    test_route_generation_refresh();
    i = 1;
    while (i + 1 < argc && strcmp(argv[i], "--departure") != 0) {
        test_actual_guidance(argv[i], (uint16_t)atoi(argv[i + 1]));
        i += 2;
    }
    if (i < argc && strcmp(argv[i], "--departure") == 0) {
        CHECK(i + 2 < argc);
        if (i + 2 < argc) {
            test_actual_apple_departure(argv[i + 1], argv[i + 2]);
        }
    }
    if (failures != 0) {
        fprintf(stderr, "%d Apple cache test(s) failed\n", failures);
        return 1;
    }
    puts("FBP Apple cache tests: PASS");
    return 0;
}
