.pragma library

function formatBytes(bytes) {
    if (bytes <= 0)
        return "0 B"
    if (bytes < 1024)
        return bytes + " B"
    if (bytes < 1024 * 1024)
        return (bytes / 1024).toFixed(1) + " KB"
    if (bytes < 1024 * 1024 * 1024)
        return (bytes / (1024 * 1024)).toFixed(1) + " MB"
    return (bytes / (1024 * 1024 * 1024)).toFixed(2) + " GB"
}

function formatError(err) {
    if (!err)
        return "unknown error"
    if (typeof err === "string")
        return err
    if (err.failure)
        return formatError(err.failure)
    if (err.detail && typeof err.detail === "object")
        return err.detail.detail || err.detail.message || err.detail.code || err.message || err.code || "unknown error"
    if (typeof err.detail === "string" && err.detail.length > 0)
        return err.detail
    if (typeof err.message === "string" && err.message.length > 0)
        return err.message
    if (typeof err.code === "string" && err.code.length > 0)
        return err.code
    return "unknown error"
}
