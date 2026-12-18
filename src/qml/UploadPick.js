.pragma library

// What `Host.pickFile()` (`Logos.View 1.0`, PRESENTATION-PROFILE.md §8.2) gives an upload:
//   - On resolve: a `ViewFile` object `{ id, name, size, close() }`, never a path.
//   - On reject: `{ kind, code, message? }`.
//
// `pickedFile(file)` validates the resolved `ViewFile` and returns:
//   { file: <ViewFile>, size: <number> }  upload it via `Backend.upload(file, params)`;
//   { error: "<why>" }                    say so, in words: an upload that can't start is never silent.
//
// `pickError(err)` maps a `Host.pickFile()` rejection to:
//   { cancelled: true }  the person closed the dialog: nothing to say;
//   { error: "<why>" }   say so, in words.

const kPickWords = {
    "not_active": "bring Storage to the front before picking a file",
    "busy": "a file picker is already open",
    "bad_file": "the chosen file cannot be read",
    "failed": "the file could not be picked",
    "timeout": "the file picker did not answer in time",
    "invalid_params": "the file picker did not accept the request",
    "bad_request": "the file picker did not accept the request",
    "unavailable": "no file picker is available",
    "not_declared": "this app is not allowed to pick files"
}

function normalizeCode(code) {
    return String(code || "").trim().toLowerCase().replace(/-/g, "_")
}

function pickFailureWords(code) {
    const raw = String(code || "").trim()
    if (raw.length === 0)
        return "the file pick failed"
    const norm = normalizeCode(raw)
    return Object.prototype.hasOwnProperty.call(kPickWords, norm) ? kPickWords[norm] : raw
}

function pickedFile(file) {
    if (!file || typeof file !== "object")
        return { error: "the host gave no file to upload" }
    const id = file.id
    const validId =
        (typeof id === "number" && Number.isSafeInteger(id) && id >= 0)
        || (typeof id === "string" && /^(0|[1-9][0-9]{0,19})$/.test(id.trim()))
    if (!validId)
        return { error: "the host's picked file has no valid id" }
    const size = file.size === undefined ? 0 : Number(file.size)
    if (!Number.isFinite(size) || size < 0)
        return { error: "the host's picked file has an invalid size" }
    return { file: file, size: size }
}

function pickError(err) {
    if (!err)
        return { error: "the file pick failed" }
    if (typeof err === "string") {
        const norm = normalizeCode(err)
        if (norm === "cancelled" || norm === "canceled")
            return { cancelled: true }
        return { error: pickFailureWords(err) }
    }
    const code = err.code !== undefined ? String(err.code) : ""
    const norm = normalizeCode(code)
    if (norm === "cancelled" || norm === "canceled")
        return { cancelled: true }
    if (norm.length > 0 && Object.prototype.hasOwnProperty.call(kPickWords, norm))
        return { error: kPickWords[norm] }
    if (typeof err.message === "string" && err.message.trim().length > 0)
        return { error: err.message.trim() }
    if (code.trim().length > 0)
        return { error: pickFailureWords(code) }
    return { error: "the file pick failed" }
}
