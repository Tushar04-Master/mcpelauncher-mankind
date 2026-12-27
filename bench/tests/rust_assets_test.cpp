// Verification for T3.3c (MAN Two): the Rust asset pipeline's C ABI.
//
// The launcher used to expect an already-extracted game directory - the user had
// to unpack the APK by hand.  mcpelauncher-assets extracts an APK (or an XAPK,
// which is a zip of split APKs plus the OBB files) in parallel with rayon, and
// serves an extracted file through an mmap instead of a heap buffer.
//
// The fixture is a real zip written by the test script (with python, so the
// reader is exercised against an independent writer), and the test drives the C
// ABI through the cbindgen header: list, extract (twice, to prove the second run
// skips), the mmap handle and the list handover that has to be freed.
//
// Build & run: bench/tests/run-rust-assets-test.sh

#include <mcpelauncher_assets.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check(bool condition, const char *what) {
    if (condition) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s\n", what);
        g_failures++;
    }
}

std::string g_outDir;

bool readWholeFile(const std::string &path, std::string &out) {
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    out.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return true;
}

}  // namespace

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("T3.3c Rust asset pipeline C ABI tests\n");
    if (argc < 2) {
        printf("  FAIL usage: rust_assets_test <fixture-dir>\n");
        return 1;
    }
    g_outDir = argv[1];
    std::string apk = g_outDir + "/test.apk";

    // --- the entry list and its handover ------------------------------------
    std::size_t count = 0;
    check(mcpelauncher_assets::mcpelauncher_assets_list_count(apk.c_str(), &count) ==
              mcpelauncher_assets::AssetStatus::Ok,
          "the entry count of an APK can be read");
    // 31 numbered assets + 29 nested assets + the manifest + the icon.
    check(count == 62, ("62 entries are listed (" + std::to_string(count) + ")").c_str());

    mcpelauncher_assets::AssetNameList list{};
    check(mcpelauncher_assets::mcpelauncher_assets_list(apk.c_str(), &list) ==
              mcpelauncher_assets::AssetStatus::Ok,
          "the entry list can be read");
    check(list.count == count, "the list count matches the counted entries");
    bool hasAssets = false;
    for (std::size_t i = 0; i < list.count; i++) {
        if (list.names[i] != nullptr && std::strstr(list.names[i], "assets/file") != nullptr)
            hasAssets = true;
    }
    check(hasAssets, "the list holds the asset entries");
    // The only memory this crate hands over, released with its own function.
    mcpelauncher_assets::mcpelauncher_assets_free_list(&list);
    check(list.names == nullptr && list.count == 0, "free_list releases the name list");

    // --- the extraction ----------------------------------------------------
    std::string outDir = g_outDir + "/out";
    mcpelauncher_assets::ExtractStats stats{};
    auto status = mcpelauncher_assets::mcpelauncher_assets_extract(apk.c_str(), outDir.c_str(), &stats);
    check(status == mcpelauncher_assets::AssetStatus::Ok, "the APK extracts");
    check(stats.extracted_files == 62,
          ("62 files were written (" + std::to_string(stats.extracted_files) + ")").c_str());
    check(stats.extracted_bytes > 0, "the extraction wrote bytes");
    check(stats.skipped_files == 0, "nothing was skipped on a fresh directory");

    std::string content;
    check(readWholeFile(outDir + "/assets/file01.bin", content), "an extracted file exists");
    check(content.size() == 4096, "the extracted file has the archived size");
    // Every byte of the fixture entry is the index it was written with.
    bool allOne = !content.empty() && content.find_first_not_of('\x01') == std::string::npos;
    check(allOne, "the extracted file has the archived content");
    check(readWholeFile(outDir + "/assets/nested/deep/f6.bin", content) && content.size() == 256,
          "nested directories are created by the extraction");
    check(readWholeFile(outDir + "/res/drawable/icon.png", content) && content.size() == 520,
          "non-asset entries are extracted too");

    // --- a second run skips everything --------------------------------------
    mcpelauncher_assets::ExtractStats second{};
    status = mcpelauncher_assets::mcpelauncher_assets_extract(apk.c_str(), outDir.c_str(), &second);
    check(status == mcpelauncher_assets::AssetStatus::Ok, "the APK extracts a second time");
    check(second.extracted_files == 0 && second.skipped_files == 62,
          ("the second run skips all 62 files (" + std::to_string(second.skipped_files) +
           " skipped, " + std::to_string(second.extracted_files) + " written)")
              .c_str());

    // --- the mmap handle ---------------------------------------------------
    mcpelauncher_assets::AssetFile *file = nullptr;
    check(mcpelauncher_assets::mcpelauncher_assets_open((outDir + "/assets/file31.bin").c_str(), &file) ==
              mcpelauncher_assets::AssetStatus::Ok,
          "an extracted file can be opened through an mmap");
    check(file != nullptr, "the mmap handle is not null");
    if (file != nullptr) {
        std::uint64_t size = mcpelauncher_assets::mcpelauncher_assets_size(file);
        check(size == 4096, ("the mmap reports the file size (" + std::to_string(size) + ")").c_str());
        // file31 was written as 4096 bytes of 0x1f.
        std::vector<unsigned char> buf(512);
        std::size_t n = mcpelauncher_assets::mcpelauncher_assets_read_at(file, 0, buf.data(), buf.size());
        check(n == 512, "reading at offset 0 fills the buffer");
        bool allPayload = true;
        for (std::size_t i = 0; i < n; i++)
            if (buf[i] != '\x1f')
                allPayload = false;
        check(allPayload, "the mmap serves the file's content");
        n = mcpelauncher_assets::mcpelauncher_assets_read_at(file, 4000, buf.data(), buf.size());
        check(n == 96, ("reading past the end is bounded (" + std::to_string(n) + " bytes)").c_str());
        n = mcpelauncher_assets::mcpelauncher_assets_read_at(file, 4096, buf.data(), buf.size());
        check(n == 0, "reading at the end of file returns nothing");
        mcpelauncher_assets::mcpelauncher_assets_close(file);
    }

    // --- an XAPK, extracted as one tree -------------------------------------
    std::string xapk = g_outDir + "/game.xapk";
    std::string xapkOut = g_outDir + "/xapk-out";
    mcpelauncher_assets::ExtractStats xstats{};
    status = mcpelauncher_assets::mcpelauncher_assets_extract(xapk.c_str(), xapkOut.c_str(), &xstats);
    check(status == mcpelauncher_assets::AssetStatus::Ok, "an XAPK extracts");
    check(readWholeFile(xapkOut + "/assets/base.txt", content) && content == "base",
          "the XAPK's base APK is extracted");
    check(readWholeFile(xapkOut + "/assets/split.txt", content) && content == "split",
          "the XAPK's split APK is extracted into the same tree");
    check(readWholeFile(xapkOut + "/lib/arm64-v8a/libnative.so", content) && content == "native",
          "the split APK's native library is extracted");
    check(readWholeFile(xapkOut + "/Android/obb/com.mojang/main.obb", content) && content == "obb payload",
          "the XAPK's OBB file is extracted to where the game looks for it");

    // --- bad arguments and a bad archive ------------------------------------
    check(mcpelauncher_assets::mcpelauncher_assets_extract(nullptr, outDir.c_str(), &stats) ==
              mcpelauncher_assets::AssetStatus::InvalidArgument,
          "a null APK path is rejected");
    check(mcpelauncher_assets::mcpelauncher_assets_extract(apk.c_str(), nullptr, &stats) ==
              mcpelauncher_assets::AssetStatus::InvalidArgument,
          "a null output directory is rejected");
    std::string notAZip = g_outDir + "/notazip.bin";
    { std::ofstream f(notAZip, std::ios::binary); f << "this is not a zip"; }
    check(mcpelauncher_assets::mcpelauncher_assets_extract(notAZip.c_str(), outDir.c_str(), &stats) !=
              mcpelauncher_assets::AssetStatus::Ok,
          "a file that is not a zip is rejected");
    mcpelauncher_assets::AssetFile *missing = nullptr;
    check(mcpelauncher_assets::mcpelauncher_assets_open((outDir + "/assets/missing.bin").c_str(), &missing) ==
              mcpelauncher_assets::AssetStatus::NotFound,
          "opening a file that does not exist is NotFound");

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("all checks passed\n");
    return 0;
}