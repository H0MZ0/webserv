#include "../include/Response.hpp"
#include <ctime>

// Map of status code -> reason phrase
static std::string statusText(int code) {
    if (code == 200) return "OK";
    if (code == 201) return "Created";
    if (code == 204) return "No Content";
    if (code == 301) return "Moved Permanently";
    if (code == 302) return "Found";
    if (code == 400) return "Bad Request";
    if (code == 403) return "Forbidden";
    if (code == 404) return "Not Found";
    if (code == 405) return "Method Not Allowed";
    if (code == 413) return "Request Entity Too Large";
    if (code == 500) return "Internal Server Error";
    if (code == 502) return "Bad Gateway";
    return "Unknown";
}

Response::Response() : _statusCode(200), _statusText("OK") {}

Response::Response(int code, const std::string& body, const std::string& ct)
    : _statusCode(code), _statusText(statusText(code)), _body(body) {
    std::ostringstream oss;
    oss << body.size();
    _headers["Content-Type"]   = ct;
    _headers["Content-Length"] = oss.str();  // must be std::string, not size_t
}

void Response::setStatus(int code, const std::string& text) {
    _statusCode = code;
    _statusText = text.empty() ? statusText(code) : text;
}

void Response::setBody(const std::string& body) {
    // Update Content-Length automatically
    _body = body;
    std::ostringstream oss;
    oss << body.size();
    _headers["Content-Length"] = oss.str();
}

// Overwrites an existing header or adds a new one
void Response::setHeader(const std::string& key, const std::string& value) {
    _headers[key] = value;
}

// Same as setHeader — kept separate so caller intent is clear
void Response::addHeader(const std::string& key, const std::string& value) {
    _headers[key] = value;
}

int Response::getStatusCode() const {
    return _statusCode;
}

// Returns empty string if header not found
std::string Response::getHeader(const std::string& key) const {
    std::map<std::string, std::string>::const_iterator it = _headers.find(key);
    return it != _headers.end() ? it->second : "";
}

std::string Response::getBody() const {
    return _body;
}

// toString() produces:
// HTTP/1.1 200 OK\r\n
// Content-Type: text/html\r\n
// Content-Length: 42\r\n
// \r\n
// <body>
std::string Response::toString() const {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << _statusCode << " " << _statusText << "\r\n";

    // RFC 7231 §7.1.1.2 — Date header is mandatory in every response
    if (_headers.find("Date") == _headers.end()) {
        time_t now = time(NULL);
        char dateBuf[64];
        struct tm* gmt = gmtime(&now);
        strftime(dateBuf, sizeof(dateBuf), "%a, %d %b %Y %H:%M:%S GMT", gmt);
        oss << "Date: " << dateBuf << "\r\n";
    }

    // Server identification
    if (_headers.find("Server") == _headers.end())
        oss << "Server: webserv/1.0\r\n";

    for (std::map<std::string,std::string>::const_iterator it = _headers.begin();
         it != _headers.end(); ++it)
        oss << it->first << ": " << it->second << "\r\n";
    oss << "\r\n" << _body;
    return oss.str();
}