import QtQuick
import QtTest
import "../../src/qml/UploadPick.js" as UploadPick

// The shell's pick answer is `{fileId, filename, totalBytes}` (basecamp-ui's `PICKED` frame; Basecamp's
// architecture doc §6). An upload reads `fileId` and nothing else; without one it fails, and says so.
TestCase {
    name: "UploadPick"

    function test_file_id_as_the_shell_gives_it() {
        compare(UploadPick.pickedFileId({ ok: true, data: { fileId: "42", filename: "a.txt", totalBytes: 3 } }).id, "42")
        compare(UploadPick.pickedFileId({ ok: true, data: { fileId: 7 } }).id, "7")
    }

    // Control: the old names (`fileToken`, `token`) are not an id. Before the fix the upload read them, and
    // with the shell's answer it read nothing and did nothing.
    function test_old_field_names_are_no_id() {
        // Numeric, so that code reading them would take them for an id and fail here.
        const old = UploadPick.pickedFileId({ ok: true, data: { fileToken: "17", token: "17" } })
        compare(old.id, undefined)
        verify(old.error && old.error.length > 0, "an answer with no fileId is an error")
    }

    function test_no_id_is_an_error() {
        verify(UploadPick.pickedFileId({ ok: true, data: {} }).error.length > 0)
        verify(UploadPick.pickedFileId({ ok: true }).error.length > 0)
        verify(UploadPick.pickedFileId({ ok: true, data: { fileId: "" } }).error.length > 0)
        verify(UploadPick.pickedFileId({ ok: true, data: { fileId: "-1" } }).error.length > 0)
        verify(UploadPick.pickedFileId({ ok: true, data: { fileId: "/home/a.txt" } }).error.length > 0)
        verify(UploadPick.pickedFileId({ ok: true, data: { fileId: 1.5 } }).error.length > 0)
        verify(UploadPick.pickedFileId(null).error.length > 0)
    }

    function test_cancel_is_silent_and_a_failure_is_not() {
        compare(UploadPick.pickedFileId({ ok: false, error: "cancelled" }).cancelled, true)
        compare(UploadPick.pickedFileId({ ok: false, error: "no file picker" }).error, "no file picker")
        verify(UploadPick.pickedFileId({ ok: false }).error.length > 0)
    }

    // The shell's codes reach the person in words, never as the bare code (planning, from Fable's read of
    // 7f5a460: `unavailable` arrives as `failed`, and "Upload failed: failed" says nothing).
    function test_pick_codes_are_said_in_words() {
        const codes = ["failed", "timeout", "bad_request", "unavailable", "not_declared"]
        const seen = {}
        for (let i = 0; i < codes.length; ++i) {
            const why = UploadPick.pickedFileId({ ok: false, error: codes[i] }).error
            verify(why.length > 0 && why !== codes[i], codes[i] + " is said in words")
            verify(why.indexOf(codes[i]) < 0, codes[i] + " is not shown as a code")
            verify(!seen[why], "each code has its own words")
            seen[why] = true
        }
        compare(UploadPick.pickedFileId({ ok: false, error: "failed" }).error, "the file could not be picked")
    }
}
