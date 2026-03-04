#include "../include/Response.hpp"
#include "../include/Request.hpp"
#include "../include/Location.hpp"
#include <fstream>
#include <sstream>
#include <ctime>
#include <sys/stat.h>

// Declared in ErrorResponse.cpp
extern Response buildErrorResponse(int code, const std::string& text);

// Generate a unique filename using timestamp + counter.
static std::string generateFilename(const std::string& dir) {
    static int counter = 0;
    std::ostringstream oss;
    oss << dir;
    if (!dir.empty() && dir[dir.size()-1] != '/') oss << '/';
    oss << "upload_" << time(NULL) << "_" << ++counter;
    return oss.str();
}

// Try to extract "filename" from Content-Disposition header.
// "attachment; filename=\"foo.txt\"" -> "foo.txt"
static std::string extractFilename(const std::string& cd) {
    size_t pos = cd.find("filename=");
    if (pos == std::string::npos) return "";
    pos += 9;
    if (pos < cd.size() && cd[pos] == '"') pos++;
    size_t end = cd.find_first_of("\";\r\n", pos);
    if (end == std::string::npos) end = cd.size();
    return cd.substr(pos, end - pos);
}

// Handle file upload — stores req.getBody() into loc.getUploadDir().
// Returns 201 Created on success, or an error Response.
Response handleUpload(const Request& req, const Location& loc) {
    if (!loc.isUploadEnabled())
        return buildErrorResponse(403, "Uploads not allowed here");

    std::string uploadDir = loc.getUploadDir();
    if (uploadDir.empty())
        return buildErrorResponse(500, "Upload directory not configured");

    // Ensure target directory exists
    struct stat st;
    if (stat(uploadDir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
        return buildErrorResponse(500, "Upload directory does not exist");

    // Determine filename
    std::string cd       = req.getHeader("content-disposition");
    std::string filename = extractFilename(cd);
    std::string fullPath;

    if (!filename.empty()) {
        // Sanitise: strip directory traversal
        size_t slash = filename.rfind('/');
        if (slash != std::string::npos) filename = filename.substr(slash + 1);
        fullPath = uploadDir;
        if (!fullPath.empty() && fullPath[fullPath.size()-1] != '/')
            fullPath += '/';
        fullPath += filename;
    } else {
        fullPath = generateFilename(uploadDir);
    }

    // Write body to file
    std::ofstream out(fullPath.c_str(), std::ios::binary | std::ios::trunc);
    if (!out.is_open())
        return buildErrorResponse(500, "Cannot create upload file");

    const std::string& body = req.getBody();
    out.write(body.c_str(), (std::streamsize)body.size());
    out.close();

    Response resp;
    resp.setStatus(201, "Created");
    resp.setHeader("Content-Type", "text/plain");
    resp.setBody("File uploaded successfully.");
    return resp;
}
