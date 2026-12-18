import QtQuick
import QtTest
import "../../src/qml/UploadPick.js" as UploadPick
import "../../src/qml/Utils.js" as Utils

// `Host.pickFile()` (`Logos.View 1.0`, PRESENTATION-PROFILE.md §8.2) resolves with a `ViewFile`
// `{ id, name, size, close() }` (never a path) and rejects with `{ kind, code, message? }`.
TestCase {
    name: "UploadPick"

    function test_picked_view_file_is_accepted() {
        const f1 = { id: "42", name: "a.txt", size: 3 }
        const r1 = UploadPick.pickedFile(f1)
        compare(r1.file, f1)
        compare(r1.size, 3)
        compare(r1.error, undefined)

        const f2 = { id: 7, name: "empty.bin", size: 0 }
        const r2 = UploadPick.pickedFile(f2)
        compare(r2.file, f2)
        compare(r2.size, 0)
    }

    function test_invalid_picked_file_is_an_error() {
        verify(UploadPick.pickedFile(null).error.length > 0)
        verify(UploadPick.pickedFile(undefined).error.length > 0)
        verify(UploadPick.pickedFile({}).error.length > 0)
        verify(UploadPick.pickedFile({ id: "" }).error.length > 0)
        verify(UploadPick.pickedFile({ id: "-1" }).error.length > 0)
        verify(UploadPick.pickedFile({ id: "/home/a.txt" }).error.length > 0)
        verify(UploadPick.pickedFile({ id: 1.5 }).error.length > 0)
        verify(UploadPick.pickedFile({ id: "01" }).error.length > 0)
        verify(UploadPick.pickedFile({ id: "42", size: -5 }).error.length > 0)
        verify(UploadPick.pickedFile({ fileId: "42" }).error.length > 0)
    }

    function test_cancel_is_silent_and_a_failure_is_not() {
        compare(UploadPick.pickError({ kind: "runtime", code: "CANCELLED" }).cancelled, true)
        compare(UploadPick.pickError({ kind: "runtime", code: "cancelled" }).cancelled, true)
        compare(UploadPick.pickError("canceled").cancelled, true)
        compare(UploadPick.pickError({ kind: "runtime", code: "CUSTOM", message: "disk full" }).error, "disk full")
        verify(UploadPick.pickError(null).error.length > 0)
        verify(UploadPick.pickError({}).error.length > 0)
    }

    function test_pick_codes_are_said_in_words() {
        const codes = [
            "NOT_ACTIVE",
            "BUSY",
            "BAD_FILE",
            "FAILED",
            "TIMEOUT",
            "INVALID_PARAMS",
            "UNAVAILABLE",
            "NOT_DECLARED"
        ]
        const seen = {}
        for (let i = 0; i < codes.length; ++i) {
            const why = UploadPick.pickError({ kind: "runtime", code: codes[i] }).error
            verify(why.length > 0 && why !== codes[i], codes[i] + " is said in words")
            verify(why.toUpperCase().indexOf(codes[i]) < 0, codes[i] + " is not shown as a raw code")
            verify(!seen[why], "each code has its own words: " + codes[i])
            seen[why] = true
        }
        compare(UploadPick.pickError({ kind: "runtime", code: "not-active" }).error,
                "bring Storage to the front before picking a file")
        compare(UploadPick.pickError({ kind: "runtime", code: "FAILED" }).error,
                "the file could not be picked")
    }

    function test_format_error_handles_domain_and_runtime_shapes() {
        compare(Utils.formatError({ kind: "domain", code: "NOT_FOUND", detail: { code: "NOT_FOUND", detail: "CID missing" } }),
                "CID missing")
        compare(Utils.formatError({ kind: "domain", code: "BAD_STATE", detail: { code: "BAD_STATE" } }),
                "BAD_STATE")
        compare(Utils.formatError({ kind: "runtime", code: "NOT_READY", message: "backend offline" }),
                "backend offline")
        compare(Utils.formatError({ kind: "runtime", code: "NOT_READY" }),
                "NOT_READY")
        compare(Utils.formatError("plain failure"), "plain failure")
    }
}
