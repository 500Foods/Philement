/*
 * Unity Test File: cors_policy_content_type_allowed
 */

#include <src/hydrogen.h>
#include <unity.h>

#include <string.h>

#include <src/api/cors/cors_policy.h>

void test_content_type_allows_images_and_pdf(void);
void test_content_type_rejects_svg_and_other(void);

static void assert_type(const char *input, const char *expect) {
    char normalized[64];

    memset(normalized, 'x', sizeof(normalized));
    normalized[sizeof(normalized) - 1] = '\0';
    TEST_ASSERT_TRUE(cors_policy_content_type_allowed(input, normalized, sizeof(normalized)));
    TEST_ASSERT_EQUAL_STRING(expect, normalized);
}

static void assert_rejected(const char *input) {
    char normalized[64];

    strcpy(normalized, "stale");
    TEST_ASSERT_FALSE(cors_policy_content_type_allowed(input, normalized, sizeof(normalized)));
    TEST_ASSERT_EQUAL_STRING("", normalized);
}

void setUp(void) {
}

void tearDown(void) {
}

void test_content_type_allows_images_and_pdf(void) {
    assert_type("image/png", "image/png");
    assert_type("image/JPEG", "image/jpeg");
    assert_type("Application/PDF", "application/pdf");
    assert_type("image/png; charset=binary", "image/png");
    assert_type("image/vnd.microsoft.icon", "image/vnd.microsoft.icon");
    TEST_ASSERT_TRUE(cors_policy_content_type_allowed("image/webp", NULL, 0));
}

void test_content_type_rejects_svg_and_other(void) {
    assert_rejected("image/svg+xml");
    assert_rejected("image/svg+XML");
    assert_rejected("image/svg");
    assert_rejected("text/html");
    assert_rejected("image/png, text/html");
    assert_rejected("text/html, image/png");
    assert_rejected(NULL);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_content_type_allows_images_and_pdf);
    RUN_TEST(test_content_type_rejects_svg_and_other);
    return UNITY_END();
}
