.pragma library

// What a file pick gives an upload: the `fileId` the shell's answer carries (a decimal string, or a whole number),
// never a path or a token. `env` is the `logos.request("pickFile", …)` answer. Returns one of:
//   { id: "<decimal>" }  upload it;
//   { cancelled: true }  the person closed the dialog: nothing to say;
//   { error: "<why>" }   say so: an upload that can't start is never silent.
function pickedFileId(env) {
    if (!env)
        return { error: "the shell gave no answer to the file pick" }
    if (!env.ok) {
        const why = String(env.error || "")
        if (why.toLowerCase() === "cancelled" || why.toLowerCase() === "canceled")
            return { cancelled: true }
        return { error: why.length > 0 ? why : "the file pick failed" }
    }
    const id = env.data ? env.data.fileId : undefined
    if (typeof id === "number" && Number.isSafeInteger(id) && id >= 0)
        return { id: String(id) }
    if (typeof id === "string" && /^[0-9]{1,20}$/.test(id.trim()))
        return { id: id.trim() }
    return { error: "the shell's answer has no file id" }
}
