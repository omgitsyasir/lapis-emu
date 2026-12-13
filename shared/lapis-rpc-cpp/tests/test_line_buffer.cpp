#include <string>
#include <vector>

#include "line_buffer.hpp"
#include "test_framework.hpp"

using lapis::rpc::detail::kMaxLine;
using lapis::rpc::detail::LineBuffer;
using Lines = std::vector<std::string>;

TEST_CASE(split_and_merged_chunks) {
    LineBuffer buffer;
    Lines lines;
    CHECK(buffer.feed("ab", lines));
    CHECK(lines.empty());
    CHECK(buffer.feed("c\nde\n\nf", lines));
    CHECK((lines == Lines{"abc", "de", ""}));
    CHECK(buffer.feed("\n", lines));
    CHECK(lines.back() == "f");
}

TEST_CASE(crlf_is_accepted_even_when_split) {
    LineBuffer buffer;
    Lines lines;
    CHECK(buffer.feed("a\r\nb\r", lines));
    CHECK(buffer.feed("\n", lines));
    CHECK((lines == Lines{"a", "b"}));
}

TEST_CASE(the_longest_line_is_accepted) {
    LineBuffer buffer;
    Lines lines;
    CHECK(buffer.feed(std::string(kMaxLine, 'x'), lines));
    CHECK(buffer.feed("\n", lines));
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].size() == kMaxLine);
}

TEST_CASE(one_byte_more_is_refused_without_being_held) {
    LineBuffer buffer;
    Lines lines;
    CHECK(buffer.feed("ok\n" + std::string(kMaxLine, 'x'), lines));
    CHECK(buffer.buffered() == kMaxLine);
    CHECK(!buffer.feed("x", lines));
    CHECK(buffer.buffered() == 0);
    CHECK((lines == Lines{"ok"}));
    CHECK(!buffer.feed(std::string(kMaxLine + 1, 'x') + "\n", lines));
    CHECK(lines.size() == 1);
}

TEST_MAIN()
