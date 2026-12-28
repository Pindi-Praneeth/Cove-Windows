#pragma once
#include "clip_stage.h"

// Runs in the isolated native verification profile; no real media/user data.
inline int ClipStageChecks() {
    const auto base = std::filesystem::path(verification::root) / L"clip-stage-fixture";
    std::filesystem::create_directory(base);
    const auto original = (base / L"example.mp4").wstring(), edit = (base / L"example edit.mp4").wstring();
    const auto backup = (base / L"example (original).mp4").wstring();
    auto write = [](const std::wstring& path, const char* bytes) {
        std::ofstream out(std::filesystem::path(path), std::ios::binary);
        out << bytes;
        return out.good();
    };
    auto read = [](const std::wstring& path) {
        std::ifstream in(std::filesystem::path(path), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    CHECK(write(original, "original") && write(original + L".part", "legacy-over") &&
          write(edit + L".part", "legacy-copy"));
    std::wstring why;
    // Both Save and Save as copy share Make(): fail before a renderer opens its path.
    for (const auto& target : {original, edit}) {
        std::wstring folder;
        {
            clipstage::Output output;
            CHECK(!clipstage::Make(output, target, [&](const std::wstring& staged) {
                folder = std::filesystem::path(staged).parent_path().wstring();
                return false;
            }, why));
            CHECK(!folder.empty() && output.Path() != target + L".part");
        }
        CHECK(!std::filesystem::exists(folder));
        CHECK(read(original + L".part") == "legacy-over" && read(edit + L".part") == "legacy-copy");
    }
    // A partial write followed by failure is removed from our directory only.
    {
        clipstage::Output output;
        bool written = false;
        CHECK(!clipstage::Make(output, edit, [&](const std::wstring& staged) {
            written = write(staged, "partial");
            return false;
        }, why));
        CHECK(written && output.Path().empty() && read(edit + L".part") == "legacy-copy");
    }
    // Destination appeared during encoding: refuse overwrite, retain finished stage,
    // then publish to another name.
    {
        clipstage::Output output;
        CHECK(clipstage::Make(output, edit, [&](const std::wstring& staged) { return write(staged, "new"); }, why));
        CHECK(write(edit,"conflict"));
        CHECK(!output.Publish(edit) && read(edit) == "conflict" && read(output.Path()) == "new");
        const auto alternate = (base / L"example edit 2.mp4").wstring();
        CHECK(output.Publish(alternate) && read(alternate) == "new");
    }
    // A previous small clipboard copy may still be referenced by another app.
    // The compressed output uses the same isolated staging and no-replace publish.
    {
        const auto compressedTarget = (base / L"example (small).mp4").wstring();
        const auto next = (base / L"example (small) 2.mp4").wstring();
        CHECK(write(compressedTarget, "earlier clipboard copy"));
        clipstage::Output compressed;
        CHECK(clipstage::Make(compressed, compressedTarget, [&](const std::wstring& staged) { return write(staged, "new compressed"); }, why));
        CHECK(!compressed.Publish(compressedTarget) && read(compressedTarget) == "earlier clipboard copy");
        CHECK(compressed.Publish(next) && read(next) == "new compressed");
    }
    // Save-over only operates on the identified original. A taken backup path
    // must not be overwritten; a successful save retains the original data.
    {
        clipstage::Output output;
        BY_HANDLE_FILE_INFORMATION before{};
        CHECK(clipstage::Snapshot(original, before));
        CHECK(clipstage::Make(output, original, [&](const std::wstring& staged) { return write(staged, "edited"); }, why));
        CHECK(write(backup,"reserved"));
        CHECK(!clipstage::Replace(output, original, backup, before));
        CHECK(read(original) == "original" && read(backup) == "reserved");
        CHECK(DeleteFileW(backup.c_str()));
        CHECK(clipstage::Replace(output, original, backup, before));
        CHECK(read(original) == "edited" && read(backup) == "original");
    }
    // If publication itself fails after the original was renamed, restore it
    // without ever overwriting some new occupant of the original path.
    {
        clipstage::Output missing;
        BY_HANDLE_FILE_INFORMATION before{};
        CHECK(clipstage::Snapshot(original, before));
        CHECK(missing.Begin(original)); // no output yet: force publication failure
        const auto rollback = (base / L"rollback.mp4").wstring();
        CHECK(!clipstage::Replace(missing, original, rollback, before));
        CHECK(read(original) == "edited" && !std::filesystem::exists(rollback));
    }
    // A modification between snapshot and publication cannot be silently replaced.
    {
        clipstage::Output output;
        BY_HANDLE_FILE_INFORMATION before{};
        CHECK(clipstage::Snapshot(original, before));
        CHECK(clipstage::Make(output, original, [&](const std::wstring& staged) { return write(staged, "another edit"); }, why));
        CHECK(write(original,"changed after snapshot"));
        CHECK(!clipstage::Replace(output, original, (base / L"backup2.mp4").wstring(), before));
        CHECK(read(original) == "changed after snapshot" && read(output.Path()) == "another edit");
        output.Discard();
    }
    CHECK(read(original + L".part") == "legacy-over" && read(edit + L".part") == "legacy-copy");
    puts("Clip staging ownership, cancelled rendering, no-overwrite and save-over identity checks passed");
    return 0;
}
