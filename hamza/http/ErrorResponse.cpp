#include "../include/Response.hpp"
#include "../include/Server.hpp"
#include <fstream>
#include <sstream>

// Build a default HTML error page body
static std::string defaultErrorPage(int code, const std::string& text) {
    std::ostringstream oss;
    oss << "<!DOCTYPE html>\r\n"
        << "<html><head><title>" << code << " " << text << "</title></head>\r\n"
        << "<body><h1>" << code << " " << text << "</h1>"
        << "<hr><p>webserv/1.0</p></body></html>\r\n";
    return oss.str();
}

// Load a custom error page from the filesystem.
// Returns empty string if the file cannot be opened.
static std::string loadFile(const std::string& path) {
    std::ifstream f(path.c_str());
    if (!f.is_open()) return "";
    std::ostringstream oss;
    oss << f.rdbuf();
    return oss.str();
}

// Build a complete error Response.
// Checks srv.getErrorPage(code) for a custom page; falls back to built-in HTML.
Response buildErrorResponse(int code, const std::string& text, const Server& srv) {
    std::string body;
    std::string customPath = srv.getErrorPage(code);

    if (!customPath.empty()) {
        // Custom page path is relative to server root
        std::string fullPath = srv.getRoot() + customPath;
        body = loadFile(fullPath);
    }

    if (body.empty())
        body = defaultErrorPage(code, text);

    Response resp(code, body, "text/html");
    return resp;
}

// Convenience overload without a Server (generates default HTML only)
Response buildErrorResponse(int code, const std::string& text) {
    return Response(code, defaultErrorPage(code, text), "text/html");
}
