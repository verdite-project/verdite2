// Unit tests for what is made of GitHub's answer (port/include/kf/platform/update_news.h).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <kf/platform/update_news.h>

using namespace kf;

namespace {
const Release v090{"v0.9.0", "https://github.com/verdite-project/verdite2/releases/tag/v0.9.0"};

UpdateNotes knowing(const Release &latest, std::string skipped = "") { return {0, latest, std::move(skipped)}; }
bool announced(const std::string &tag, const std::string &version) {
    return release_to_announce(knowing({tag, v090.page}), version).has_value();
}
} // namespace

TEST_CASE("the release in GitHub's answer") {
    CHECK(release_in_answer(R"({"tag_name":"v0.9.0","draft":false,"html_url":")" + v090.page + "\"}") == v090);
    CHECK_FALSE(release_in_answer(R"({"message":"Not Found"})"));
    CHECK_FALSE(release_in_answer("<html>a hotel's sign-in page</html>"));
    CHECK_FALSE(release_in_answer(""));
    CHECK_FALSE(release_in_answer(R"({"tag_name":9,"html_url":[]})"));
}

TEST_CASE("only a plain tag and a page on GitHub are passed on") {
    CHECK_FALSE(release_in_answer(R"({"tag_name":"v0.9.0","html_url":"file:///etc/passwd"})"));
    CHECK_FALSE(release_in_answer(R"({"tag_name":"v0.9.0","html_url":"https://github.com.example.org/x"})"));
    CHECK_FALSE(release_in_answer(R"({"tag_name":"v0.9.0","html_url":"https://github.com/a b"})"));
    CHECK_FALSE(release_in_answer(R"({"tag_name":"v0.9.0\n","html_url":"https://github.com/a"})"));
    CHECK_FALSE(
        release_in_answer(R"({"tag_name":")" + std::string(200, '9') + R"(","html_url":"https://github.com/a"})"));
}

TEST_CASE("the notes are a cache anyone can edit") {
    const UpdateNotes notes =
        read_update_notes(R"({"checked":1766400000,"tag":"v0.9.0","page":")" + v090.page + R"(","skipped":"v0.8.9"})");
    CHECK(notes.checked_s == 1766400000);
    CHECK(notes.latest == v090);
    CHECK(notes.skipped == "v0.8.9");
    const UpdateNotes broken = read_update_notes(R"({"checked":"yesterday","tag":null,"skipped":{}})");
    CHECK_FALSE(broken.checked_s);
    CHECK_FALSE(broken.latest);
    CHECK(broken.skipped.empty());
    CHECK_FALSE(read_update_notes(R"({"checked":1e300})").checked_s);
    CHECK_FALSE(read_update_notes("not json").latest);
}

TEST_CASE("GitHub is asked once an hour") {
    CHECK(update_check_due({}, 100));
    CHECK_FALSE(update_check_due({1000, {}, ""}, 1000 + 3599));
    CHECK(update_check_due({1000, {}, ""}, 1000 + 3600));
    CHECK(update_check_due({5000, {}, ""}, 1000)); // the clock was wrong
}

TEST_CASE("a newer release is announced, unless it was skipped") {
    CHECK(announced("v0.9.0", "0.8.1+3f4c5d"));
    CHECK(announced("v0.10.0", "0.9.9"));
    CHECK(announced("1.0", "0.9.9"));
    CHECK_FALSE(announced("v0.9.0", "0.9.0+3f4c5d"));
    CHECK_FALSE(announced("v0.9.0-hotfix", "0.9.0"));
    CHECK_FALSE(announced("v0.8.9", "0.9.0"));
    CHECK_FALSE(announced("decomp-preview", "0.8.1"));
    CHECK_FALSE(announced("v9", "0.8.1"));
    CHECK_FALSE(announced("v99999999999.0.0", "0.8.1"));
    CHECK_FALSE(release_to_announce(knowing(v090, "v0.9.0"), "0.8.1"));
    CHECK(release_to_announce(knowing(v090, "v0.8.9"), "0.8.1") == v090);
    CHECK_FALSE(release_to_announce({}, "0.8.1"));
}

TEST_CASE("a build from no release has nothing to compare") {
    CHECK(is_a_release("0.8.1+3f4c5d"));
    CHECK_FALSE(is_a_release("0.0.0+3f4c5d"));
    CHECK_FALSE(is_a_release(""));
}
