#include "../include/Response.hpp"
#include "../include/Request.hpp"
#include "../include/Server.hpp"
#include "../include/Location.hpp"
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <cstdlib>   // realpath
#include <cstring>   // strncpy
#include <ctime>     // strftime

// Map file extension to MIME type
static std::string getMime(const std::string& path) {
    size_t dot = path.rfind('.');
    if (dot == std::string::npos) return "application/octet-stream";
    std::string ext = path.substr(dot);
    if (ext == ".html" || ext == ".htm") return "text/html";
    if (ext == ".css")                   return "text/css";
    if (ext == ".js")                    return "application/javascript";
    if (ext == ".json")                  return "application/json";
    if (ext == ".xml")                   return "application/xml";
    if (ext == ".txt")                   return "text/plain";
    if (ext == ".png")                   return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif")                   return "image/gif";
    if (ext == ".svg")                   return "image/svg+xml";
    if (ext == ".ico")                   return "image/x-icon";
    if (ext == ".pdf")                   return "application/pdf";
    if (ext == ".zip")                   return "application/zip";
    return "application/octet-stream";
}

// Load a file from disk and return its content. Returns empty string if unreadable.
static std::string readFile(const std::string& path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f.is_open()) return "";
    std::ostringstream oss;
    oss << f.rdbuf();
    return oss.str();
}

// Try each index file in order; return full path of the first that exists.
// Returns empty string if none found.
static std::string findIndex(const std::string& dirPath,
                              const std::vector<std::string>& indexFiles)
{
    for (size_t i = 0; i < indexFiles.size(); i++) {
        std::string full = dirPath + "/" + indexFiles[i];
        struct stat st;
        if (stat(full.c_str(), &st) == 0 && S_ISREG(st.st_mode))
            return full;
    }
    return "";
}

// Declared in AutoIndex.cpp
extern Response buildAutoIndex(const std::string& uri, const std::string& dirPath);
// Declared in ErrorResponse.cpp
extern Response buildErrorResponse(int code, const std::string& text, const Server& srv);

// Format time_t as RFC 1123 HTTP date (e.g. "Tue, 15 Oct 2024 12:00:00 GMT")
static std::string httpDate(time_t t) {
    char buf[64];
    struct tm* gmt = gmtime(&t);
    if (!gmt) return "";
    strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", gmt);
    return std::string(buf);
}

// Resolve path and verify it stays inside root (prevent directory traversal).
// Returns true and sets resolvedPath on success, false on traversal attempt.
static bool safePath(const std::string& root, const std::string& fsPath,
                     std::string& resolvedPath)
{
    // Resolve the root first (it may contain symlinks)
    char rootReal[4096];
    if (!realpath(root.c_str(), rootReal)) {
        // Root doesn't exist yet — fall back to lexical check
        std::strncpy(rootReal, root.c_str(), sizeof(rootReal) - 1);
        rootReal[sizeof(rootReal)-1] = '\0';
    }
    std::string rootStr(rootReal);
    if (!rootStr.empty() && rootStr[rootStr.size()-1] != '/')
        rootStr += '/';

    // Resolve the target path
    char pathReal[4096];
    if (realpath(fsPath.c_str(), pathReal)) {
        resolvedPath = std::string(pathReal);
    } else {
        // File doesn't exist yet (e.g. upload target) — use lexical path
        resolvedPath = fsPath;
    }

    // Ensure resolved path starts with the root
    return resolvedPath.substr(0, rootStr.size()) == rootStr ||
           resolvedPath == rootStr.substr(0, rootStr.size()-1);
}

// Main static file handler — called from Router::handleRequest()
Response serveStaticFile(const Request& req, const Server& srv, const Location& loc) {
    // Build filesystem path: root + URI
    std::string root = loc.getRoot();
    std::string uri  = req.getUri();

    // Remove a trailing slash duplication
    if (!root.empty() && root[root.size()-1] == '/')
        root.erase(root.size()-1);

    std::string fsPath = root + uri;

    // FIX: block directory traversal (../../etc/passwd etc.)
    std::string resolvedPath;
    if (!safePath(root, fsPath, resolvedPath))
        return buildErrorResponse(403, "Forbidden", srv);
    // Use the resolved path for all further operations
    fsPath = resolvedPath;

    // Handle DELETE
    if (req.getMethod() == "DELETE") {
        if (unlink(fsPath.c_str()) == 0) {
            Response resp;
            resp.setStatus(204, "No Content");
            return resp;
        }
        return buildErrorResponse(404, "Not Found", srv);
    }

    // FIX: HEAD — same as GET but body must be suppressed (RFC 7231 §4.3.2)
    bool headOnly = (req.getMethod() == "HEAD");

    struct stat st;
    if (stat(fsPath.c_str(), &st) != 0)
        return buildErrorResponse(404, "Not Found", srv);

    // ── Directory ─────────────────────────────────────────────────────────────
    if (S_ISDIR(st.st_mode)) {
        // Ensure URI ends with '/' (redirect if not)
        if (!uri.empty() && uri[uri.size()-1] != '/') {
            Response resp;
            resp.setStatus(301, "Moved Permanently");
            resp.setHeader("Location", uri + "/");
            return resp;
        }

        // Try index files
        std::vector<std::string> idx = loc.getIndexFiles();
        if (idx.empty()) idx = srv.getIndexFiles();
        std::string indexPath = findIndex(fsPath, idx);
        if (!indexPath.empty()) {
            std::string body = readFile(indexPath);
            if (body.empty())
                return buildErrorResponse(403, "Forbidden", srv);
            // FIX: respect HEAD — return headers only, body suppressed
            Response dr(200, headOnly ? "" : body, getMime(indexPath));
            if (headOnly) {
                std::ostringstream cl;
                cl << body.size();
                dr.setHeader("Content-Length", cl.str());
            }
            return dr;
        }

        // AutoIndex
        if (loc.isAutoIndexEnabled())
            return buildAutoIndex(uri, fsPath);

        return buildErrorResponse(403, "Forbidden", srv);
    }

    // ── Regular file ─────────────────────────────────────────────────────────
    if (!S_ISREG(st.st_mode))
        return buildErrorResponse(403, "Forbidden", srv);

    // Check read permission
    if (access(fsPath.c_str(), R_OK) != 0)
        return buildErrorResponse(403, "Forbidden", srv);

    std::string body = readFile(fsPath);
    if (body.empty() && st.st_size > 0)
        return buildErrorResponse(500, "Internal Server Error", srv);

    Response resp(200, headOnly ? "" : body, getMime(fsPath));
    // Keep the real Content-Length even for HEAD
    if (headOnly) {
        std::ostringstream closs;
        closs << body.size();
        resp.setHeader("Content-Length", closs.str());
    }
    // Add Last-Modified in RFC 1123 format (required by HTTP/1.1)
    resp.addHeader("Last-Modified", httpDate(st.st_mtime));
    return resp;
}
