#include "../include/Client.hpp"
#include "../include/Request.hpp"
#include <algorithm>
#include <sstream>
#include <cstdlib>

// Lowercase a string in-place
static std::string toLower(const std::string& s) {
    std::string r = s;
    for (size_t i = 0; i < r.size(); i++)
        r[i] = (char)std::tolower((unsigned char)r[i]);
    return r;
}

// Decode percent-encoding in a URI component
static std::string urlDecode(const std::string& s) {
    std::string result;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) {
            unsigned int val;
            std::istringstream iss(s.substr(i + 1, 2));
            iss >> std::hex >> val;
            result += (char)val;
            i += 2;
        } else if (s[i] == '+') {
            result += ' ';
        } else {
            result += s[i];
        }
    }
    return result;
}

// Split URI into path, query, and resolve PATH_INFO for CGI.
// Example: /cgi-bin/test.py/extra?foo=bar
//   scriptPath = /cgi-bin/test.py
//   pathInfo   = /extra
//   query      = foo=bar
static void parseUri(const std::string& rawUri, Request& req) {
    std::string uri = rawUri;

    // Split off query string
    std::string query;
    size_t qpos = uri.find('?');
    if (qpos != std::string::npos) {
        query = uri.substr(qpos + 1);
        uri   = uri.substr(0, qpos);
    }
    req.setQuery(query);
    req.setUri(uri);

    // Detect PATH_INFO: find a '.' to locate the script extension,
    // then find the next '/' after the extension.
    // "/cgi-bin/test.py/extra/path" → scriptPath="/cgi-bin/test.py", pathInfo="/extra/path"
    size_t dot = uri.rfind('.');
    if (dot != std::string::npos) {
        size_t slash = uri.find('/', dot);
        if (slash != std::string::npos) {
            req.setScriptPath(uri.substr(0, slash));
            req.setPathInfo(uri.substr(slash));
        } else {
            req.setScriptPath(uri);
            req.setPathInfo("");
        }
    } else {
        req.setScriptPath(uri);
        req.setPathInfo("");
    }
}

// Parse HTTP headers section (everything before the blank line).
// Returns true if the full header section has arrived, false if more data needed.
static bool parseHeaders(Client& c) {
    std::string& buf = c.readBuf;

    // Find end of headers (blank line)
    size_t sep = buf.find("\r\n\r\n");
    size_t skip = 4;
    if (sep == std::string::npos) {
        sep  = buf.find("\n\n");
        skip = 2;
    }
    if (sep == std::string::npos)
        return false;   // incomplete

    std::string headerSection = buf.substr(0, sep);
    buf.erase(0, sep + skip);   // leftover is the start of the body

    std::istringstream stream(headerSection);
    std::string line;

    // ── Request line ──────────────────────────────────────────────────────────
    if (!std::getline(stream, line)) return false;
    if (!line.empty() && line[line.size()-1] == '\r')
        line.erase(line.size()-1);

    std::istringstream rl(line);
    std::string method, rawUri, version;
    rl >> method >> rawUri >> version;

    // FIX: return 400 for malformed request lines
    if (method.empty() || rawUri.empty()) {
        c.state      = STATE_REQUEST_READY;   // cause Webserv to respond
        c.shouldClose = true;
        // Encode a sentinel: Webserv will call router which returns 400 below.
        // Simplest: mark method as "BAD" so Router can catch it.
        c.request.setMethod("BAD");
        c.request.setUri("/");
        c.request.setHttpVersion("HTTP/1.1");
        c.contentLength = 0;
        c.headersParsed = true;
        return true;
    }

    c.request.setMethod(method);
    c.request.setHttpVersion(version);
    parseUri(urlDecode(rawUri), c.request);

    // ── Header fields ─────────────────────────────────────────────────────────
    while (std::getline(stream, line)) {
        if (!line.empty() && line[line.size()-1] == '\r')
            line.erase(line.size()-1);
        if (line.empty()) break;

        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string key   = toLower(line.substr(0, colon));
        std::string value = line.substr(colon + 1);
        // trim leading whitespace from value
        size_t vs = value.find_first_not_of(" \t");
        if (vs != std::string::npos) value = value.substr(vs);
        c.request.setHeader(key, value);
    }

    // Determine expected body length
    std::string cl = c.request.getHeader("content-length");
    c.contentLength = cl.empty() ? 0 : (size_t)std::atol(cl.c_str());
    c.headersParsed = true;

    return true;
}

// Decode a chunked body from buf into dest.
// Returns true when the terminal chunk (0\r\n\r\n) has been fully received.
static bool decodeChunked(std::string& buf, std::string& dest) {
    while (true) {
        // find end of chunk-size line
        size_t crlf = buf.find("\r\n");
        if (crlf == std::string::npos) return false;  // need more data

        // parse hex chunk size (strip optional chunk extensions after ';')
        std::string hexLine = buf.substr(0, crlf);
        size_t semi = hexLine.find(';');
        if (semi != std::string::npos) hexLine = hexLine.substr(0, semi);

        unsigned long chunkSize = 0;
        std::istringstream iss(hexLine);
        iss >> std::hex >> chunkSize;

        if (chunkSize == 0) {
            // terminal chunk — consume "0\r\n" + trailing "\r\n"
            buf.erase(0, crlf + 2);
            if (buf.size() >= 2) buf.erase(0, 2);
            return true;
        }

        // ensure we have the full chunk data + trailing \r\n
        if (buf.size() < crlf + 2 + chunkSize + 2)
            return false;  // need more data

        dest.append(buf, crlf + 2, chunkSize);
        buf.erase(0, crlf + 2 + chunkSize + 2);
    }
}

// Decode chunked body into the request and update headers.
static bool handleChunked(Client& c) {
    std::string body;
    if (!decodeChunked(c.readBuf, body))
        return false;  // need more data
    c.request.setBody(body);
    std::ostringstream oss;
    oss << body.size();
    c.request.setHeader("content-length", oss.str());
    c.request.setHeader("transfer-encoding", "");
    return true;
}

// Main parser entry — called every time new data arrives on a client fd.
// Advances the client state machine when enough bytes have been received.
void parseRequest(Client& c) {
    if (c.state != STATE_READING_HEADERS && c.state != STATE_READING_BODY)
        return;

    // Parse headers if not yet done
    if (!c.headersParsed) {
        if (!parseHeaders(c))
            return;   // need more data
        c.state = STATE_READING_BODY;
    }

    // Chunked transfer encoding
    std::string te = c.request.getHeader("transfer-encoding");
    if (te == "chunked") {
        if (!handleChunked(c))
            return;   // need more data
        c.state = STATE_REQUEST_READY;
        return;
    }

    // Wait for full Content-Length body
    if (c.readBuf.size() < c.contentLength)
        return;

    // Body is ready
    c.request.setBody(c.readBuf.substr(0, c.contentLength));
    c.readBuf.erase(0, c.contentLength);
    c.state = STATE_REQUEST_READY;
}
