// SPDX-License-Identifier: GPL-3.0-or-later
// Updates: which version comes after which, what each channel gets out of
// GitHub's list, and the checksum.
#include <cstdio>
#include <string>
#include <vector>

#include "dh/port/updates.hpp"

using namespace dh::port;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what.c_str());
    }
}

const std::string kSum(64, 'a');

struct Release {
    std::string version;
    bool prerelease = false, draft = false;
    std::string tag = "unreal-v", url = std::string(kDownloads), digest = "sha256:" + kSum, size = "578749604", ending = std::string(kInstaller);
};
std::string listed(const std::vector<Release>& all) {
    std::string out = "[";
    for (const Release& it : all) {
        const std::string name = "DemolitionHill-Unreal-" + it.version;
        out += std::string(out.size() > 1 ? "," : "") + R"({"tag_name":")" + it.tag + it.version + R"(","draft":)" + (it.draft ? "true" : "false") + R"(,"prerelease":)" + (it.prerelease ? "true" : "false") +
               R"(,"assets":[{"name":")" + name + R"(-Windows-SteamDeck-Linux.zip","size":1},{"name":")" + name + it.ending + R"(","size":)" + it.size + R"(,"digest":")" + it.digest + R"(","browser_download_url":")" + it.url + it.tag + it.version + "/" + name + it.ending + R"("}]})";
    }
    return out + "]";
}
std::string offered(const std::vector<Release>& all, bool betas, const std::string& running) {
    const std::optional<Channels> found = pick_channels(listed(all));
    const std::optional<Download> it = found ? offer(*found, betas, running) : std::nullopt;
    return it ? it->version : "";
}

void test_is_newer_versions_come_in_order() {
    const std::vector<std::string> order = {"0.3.0", "0.4.0-beta.1", "0.4.0-beta.2", "0.4.0-beta.10", "0.4.0", "0.4.1", "0.10.0", "1.0.0-beta.1", "1.0.0"};
    for (std::size_t a = 0; a < order.size(); ++a) {
        for (std::size_t b = 0; b < order.size(); ++b) {
            check(is_newer(order[a], order[b]) == (a > b), order[a] + " against " + order[b]);
        }
    }
}

void test_is_version_anything_else_is_refused() {
    for (const char* bad : {"", "1", "1.2", "1.2.3.4", "v1.2.3", "1.2.3-beta", "1.2.3-beta.", "1.2.3-rc.1", "1.2.3 ", "1..3", "1.2.3-beta.1x", "-1.2.3", "1.2.9999999", "../../x"}) {
        check(!is_version(bad) && !is_newer(bad, "0.0.1"), std::string("takes \"") + bad + "\" for a version");
    }
    check(is_beta("0.4.0-beta.1") && !is_beta("0.4.0"), "can't tell a beta");
}

void test_offer_each_channel_gets_its_own() {
    const std::vector<Release> all = {{.version = "0.5.0-beta.2", .prerelease = true}, {.version = "0.4.0"}, {.version = "0.5.0-beta.1", .prerelease = true}, {.version = "0.3.0"}};

    check(offered(all, false, "0.3.0") == "0.4.0", "the release channel doesn't get the newest release");
    check(offered(all, true, "0.3.0") == "0.5.0-beta.2", "the beta channel doesn't get the newest beta");
    check(offered(all, false, "0.4.0").empty() && offered(all, true, "0.5.0-beta.2").empty(), "offers what's running already");
    check(offered(all, false, "0.5.0-beta.2") == "0.4.0", "there's no way back from the betas");
    check(offered(all, false, "0.6.0").empty() && offered(all, true, "0.6.0").empty(), "offers something older");
}

void test_offer_finished_version_ends_its_betas() {
    const std::vector<Release> all = {{.version = "0.5.0"}, {.version = "0.5.0-beta.3", .prerelease = true}};

    check(offered(all, true, "0.5.0-beta.3") == "0.5.0" && offered(all, false, "0.4.0") == "0.5.0", "the finished version isn't for everybody");
}

void test_offer_no_release_yet_leaves_only_betas() {
    const std::vector<Release> all = {{.version = "0.3.0", .prerelease = true}, {.version = "0.2.0", .prerelease = true}};

    check(offered(all, true, "0.2.0") == "0.3.0", "what GitHub calls a pre-release isn't a beta");
    check(offered(all, false, "0.2.0").empty(), "a pre-release goes to everybody");
}

void test_pick_untrusted_downloads_are_left_out() {
    const std::string running = "0.1.0";
    check(offered({{.version = "0.4.0"}}, false, running) == "0.4.0", "a good one is refused");
    check(offered({{.version = "0.4.0", .draft = true}}, false, running).empty(), "takes a draft");
    check(offered({{.version = "0.4.0", .tag = "v"}}, false, running).empty(), "takes the other game's");
    check(offered({{.version = "0.4.0", .url = "https://github.com/somebody/else/releases/download/"}}, false, running).empty(), "takes it from anywhere");
    check(offered({{.version = "0.4.0", .url = "http://github.com/xerxeszh3/demolition-hill/releases/download/"}}, false, running).empty(), "takes it unencrypted");
    for (const char* digest : {"", "md5:abc", "sha256:", "sha256:abc"}) {
        check(offered({{.version = "0.4.0", .digest = digest}}, false, running).empty(), std::string("takes the checksum \"") + digest + "\"");
    }
    for (const char* size : {"0", "-5", "1e30", "\"big\"", "null"}) {
        check(offered({{.version = "0.4.0", .size = size}}, false, running).empty(), std::string("takes the size ") + size);
    }
    check(offered({{.version = "0.4.0", .ending = ".zip"}}, false, running).empty(), "takes something else than the installer");
}

void test_pick_no_list_is_no_answer() {
    for (const char* bad : {"", "{}", "[", R"({"message":"API rate limit exceeded"})", "null"}) {
        check(!pick_channels(bad), std::string("takes for a list: ") + bad);
    }
    const std::optional<Channels> odd = pick_channels(R"([1, null, {}, {"tag_name": 5}, {"tag_name": "unreal-v1.0.0", "assets": 3}, {"tag_name": "unreal-v1.0.0", "assets": [7, {}]}])");
    check(odd && !odd->stable && !odd->beta, "odd entries come to something");
}

std::string sum_of(const std::string& all, std::size_t piece) {
    Sha256 sum;
    for (std::size_t at = 0; at < all.size(); at += piece) {
        sum.add(reinterpret_cast<const std::uint8_t*>(all.data()) + at, std::min(piece, all.size() - at));
    }
    return sum.hex();
}
// The examples of FIPS 180-4.
void test_sha256_known_messages_match() {
    check(sum_of("", 1) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "nothing");
    check(sum_of("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "abc");
    check(sum_of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 5) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "two blocks");
    const std::string million(1000000, 'a');
    for (const std::size_t piece : {std::size_t{1}, std::size_t{63}, std::size_t{64}, std::size_t{65}, std::size_t{100000}}) {
        check(sum_of(million, piece) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "a million, by " + std::to_string(piece));
    }
}

}  // namespace

int main() {
    test_is_newer_versions_come_in_order();
    test_is_version_anything_else_is_refused();
    test_offer_each_channel_gets_its_own();
    test_offer_finished_version_ends_its_betas();
    test_offer_no_release_yet_leaves_only_betas();
    test_pick_untrusted_downloads_are_left_out();
    test_pick_no_list_is_no_answer();
    test_sha256_known_messages_match();
    std::printf(failures == 0 ? "all update checks passed\n" : "%d update checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
