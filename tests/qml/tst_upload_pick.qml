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
}
