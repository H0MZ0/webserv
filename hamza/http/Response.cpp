#include "../include/Response.hpp"
#include <sstream>

static std::string statusMessage(int code) {
    switch (code) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 307: return "Temporary Redirect";
        case 308: return "Permanent Redirect";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        default:  return "Unknown";
    }
}

Response::Response()
    : _statusCode(200), _body(""), _contentType("text/html") {}

Response::Response(int code, const std::string& body, const std::string& contentType)
    : _statusCode(code), _body(body), _contentType(contentType) {}

void Response::setHeader(const std::string& key, const std::string& val) {
    _headers[key] = val;
}

std::string Response::getHeader(const std::string& key) const {
    std::map<std::string, std::string>::const_iterator it = _headers.find(key);
    if (it != _headers.end())
        return it->second;
    return "";
}

int Response::getStatusCode() const {
    return _statusCode;
}

std::string Response::getBody() const {
    return _body;
}

std::string Response::getContentType() const {
    return _contentType;
}

std::string Response::build() const {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << _statusCode << " " << statusMessage(_statusCode) << "\r\n";
    oss << "Content-Type: "   << _contentType        << "\r\n";
    oss << "Content-Length: " << _body.size()         << "\r\n";
    // Extra headers (Location, Set-Cookie, etc.)
    for (std::map<std::string, std::string>::const_iterator it = _headers.begin();
         it != _headers.end(); ++it) {
        // Skip Content-Type/Content-Length — already written above
        if (it->first == "Content-Type" || it->first == "Content-Length")
            continue;
        oss << it->first << ": " << it->second << "\r\n";
    }
    oss << "\r\n";
    oss << _body;
    return oss.str();
}
