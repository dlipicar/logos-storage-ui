.pragma library

// What a file pick gives an upload: the `fileId` the shell's answer carries (a decimal string, or a whole number),
// never a path or a token. `env` is the `logos.request("pickFile", …)` answer. Returns one of:
//   { id: "<decimal>" }  upload it;
//   { cancelled: true }  the person closed the dialog: nothing to say;
//   { error: "<why>" }   say so, in words: an upload that can't start is never silent.

// The shell's codes for a pick that did not give a file (logos-view-module-runtime `LogosIntent.h`: a
// provider's failure reaches the view as `failed`, `timeout` or `bad_request`; the shell itself says
// `unavailable` or `not_declared`), as a person reads them. Another answer is shown as it came.
const kPickWords = {
    "failed": "the file could not be picked",
    "timeout": "the file picker did not answer in time",
    "bad_request": "the file picker did not accept the request",
    "unavailable": "no file picker is available",
    "not_declared": "this app is not allowed to pick files"
}

function pickFailureWords(code) {
    const c = String(code || "")
    if (c.length === 0)
        return "the file pick failed"
    return Object.prototype.hasOwnProperty.call(kPickWords, c) ? kPickWords[c] : c
}

function pickedFileId(env) {
    if (!env)
        return { error: "the shell gave no answer to the file pick" }
    if (!env.ok) {
        const why = String(env.error || "")
        if (why.toLowerCase() === "cancelled" || why.toLowerCase() === "canceled")
            return { cancelled: true }
        return { error: pickFailureWords(why) }
    }
    const id = env.data ? env.data.fileId : undefined
    if (typeof id === "number" && Number.isSafeInteger(id) && id >= 0)
        return { id: String(id) }
    if (typeof id === "string" && /^[0-9]{1,20}$/.test(id.trim()))
        return { id: id.trim() }
    return { error: "the shell's answer has no file id" }
}
