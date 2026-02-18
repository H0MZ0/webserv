#include "../include/Router.hpp"
#include <sys/stat.h>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdlib>
#include <iostream>

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------
Router::Router(const Server& server) : _server(server) {}

// ---------------------------------------------------------------------------
// _matchLocation — longest prefix match
// ---------------------------------------------------------------------------
const Location* Router::_matchLocation(const std::string& uri) const {
    const Location* best = NULL;
    size_t bestLen = 0;

    const std::vector<Location>& locations = _server.getLocations();
    for (size_t i = 0; i < locations.size(); ++i) {
        const std::string& locPath = locations[i].getPath();
        if (uri.compare(0, locPath.size(), locPath) == 0) {
            if (locPath.size() > bestLen) {
                bestLen = locPath.size();
                best    = &locations[i];
            }
        }
    }
    return best;
}

// ---------------------------------------------------------------------------
// handleRequest — main decision tree
// ---------------------------------------------------------------------------
Response Router::handleRequest(const Request& req) {
    // Clean up expired sessions on every request
    SessionManager::cleanExpired();

    // Resolve session: read Cookie header, check if session_id is valid
    std::string sessionId;
    std::map<std::string, std::string>::const_iterator cookieIt =
        req.getHeaders().find("Cookie");
    if (cookieIt != req.getHeaders().end())
        sessionId = SessionManager::parseCookie(cookieIt->second, "session_id");

    bool isNewSession = false;
    if (sessionId.empty() || !SessionManager::sessionExists(sessionId)) {
        sessionId    = SessionManager::createSession();
        isNewSession = true;
    }

    const Location* loc = _matchLocation(req.getScriptPath());
    if (loc == NULL)
        return _errorResponse(404, _server);

    if (!_isMethodAllowed(req.getMethod(), *loc))
        return _errorResponse(405, _server);

    if (loc->hasRedirect())
        return _handleRedirect(*loc);

    Response resp(200, "", "text/html");
    if (_isCGI(req.getScriptPath(), *loc))
        resp = _handleCGI(req, *loc);
    else {
        std::string fsPath = _buildFilesystemPath(req.getScriptPath(), *loc);
        struct stat st;
        if (stat(fsPath.c_str(), &st) == 0) {
            if (S_ISDIR(st.st_mode))
                resp = _handleDirectory(req, *loc, fsPath);
            else if (S_ISREG(st.st_mode))
                resp = _handleStaticFile(req, *loc);
            else
                resp = _errorResponse(404, _server);
        } else {
            resp = _errorResponse(404, _server);
        }
    }

    // Attach session cookie to response if it's new
    if (isNewSession)
        resp.setHeader("Set-Cookie", SessionManager::buildSetCookie(sessionId));

    return resp;
}

// ---------------------------------------------------------------------------
// _buildFilesystemPath — strip location prefix, prepend root
// ---------------------------------------------------------------------------
std::string Router::_buildFilesystemPath(const std::string& uri, const Location& loc) const {
    std::string remainder = uri.substr(loc.getPath().size());
    std::string path = loc.getRoot() + "/" + remainder;
    // Collapse double slashes
    std::string result;
    bool prevSlash = false;
    for (size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '/' && prevSlash)
            continue;
        prevSlash = (path[i] == '/');
        result += path[i];
    }
    return result;
}

// ---------------------------------------------------------------------------
// _isCGI — check if URI maps to a CGI script by extension
// ---------------------------------------------------------------------------
bool Router::_isCGI(const std::string& uri, const Location& loc) const {
    size_t dotPos = uri.find_last_of('.');
    if (dotPos == std::string::npos)
        return false;
    std::string ext = uri.substr(dotPos);
    return !loc.getCgiPath(ext).empty();
}

// ---------------------------------------------------------------------------
// _getInterpreter — return interpreter path for script extension
// ---------------------------------------------------------------------------
std::string Router::_getInterpreter(const std::string& scriptPath, const Location& loc) const {
    size_t dotPos = scriptPath.find_last_of('.');
    if (dotPos == std::string::npos)
        return "";
    std::string ext = scriptPath.substr(dotPos);
    return loc.getCgiPath(ext);
}

// ---------------------------------------------------------------------------
// _handleCGI — build CGI object, execute, parse headers from output
// ---------------------------------------------------------------------------
Response Router::_handleCGI(const Request& req, const Location& loc) const {
    std::string interpreter = _getInterpreter(req.getScriptPath(), loc);
    if (interpreter.empty())
        return _errorResponse(500, _server);

    CGI cgi;
    cgi.setScriptPath(loc.getRoot() + "/" + req.getScriptPath().substr(loc.getPath().size()));
    cgi.setInterpreter(interpreter);
    cgi.setRequestBody(req.getBody());
    cgi.setTimeout(30);
    cgi.buildEnvironment(req, _server, loc);

    try {
        if (!cgi.execute())
            return _errorResponse(500, _server);

        std::map<std::string, std::string> cgiHeaders = cgi.getHeaders();
        std::string body = cgi.getOutput();

        // Parse Status header (default 200)
        int statusCode = 200;
        if (cgiHeaders.count("Status"))
            statusCode = std::atoi(cgiHeaders["Status"].c_str());

        // Parse Content-Type (default text/html)
        std::string contentType = "text/html";
        if (cgiHeaders.count("Content-Type"))
            contentType = cgiHeaders["Content-Type"];

        Response resp(statusCode, body, contentType);

        // Forward remaining CGI headers (Set-Cookie, Location, etc.)
        for (std::map<std::string, std::string>::const_iterator it = cgiHeaders.begin();
             it != cgiHeaders.end(); ++it) {
            if (it->first != "Status" && it->first != "Content-Type")
                resp.setHeader(it->first, it->second);
        }
        return resp;
    } catch (const std::exception& e) {
        std::cerr << "CGI execution error: " << e.what() << std::endl;
        return _errorResponse(500, _server);
    }
}

// ---------------------------------------------------------------------------
// _handleDirectory — try index files, then autoindex, then 403
// ---------------------------------------------------------------------------
Response Router::_handleDirectory(const Request& req, const Location& loc, const std::string& fsPath) const {
    // 1. Try each index file
    const std::vector<std::string>& indexFiles = loc.getIndexFiles();
    for (size_t i = 0; i < indexFiles.size(); ++i) {
        std::string indexPath = fsPath;
        if (!indexPath.empty() && indexPath[indexPath.size() - 1] != '/')
            indexPath += '/';
        indexPath += indexFiles[i];

        struct stat st;
        if (stat(indexPath.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
            // Serve this index file as a static file
            std::ifstream file(indexPath.c_str(), std::ios::binary);
            if (file) {
                std::string body((std::istreambuf_iterator<char>(file)),
                                  std::istreambuf_iterator<char>());
                return Response(200, body, _getMimeType(indexFiles[i]));
            }
        }
    }

    // 2. AutoIndex
    if (loc.isAutoIndexEnabled()) {
        std::string requestPath = req.getScriptPath();
        std::string body =
            "<!DOCTYPE html><html><head><title>Index of " + requestPath + "</title>"
            "<style>body{font-family:monospace;} table{border-collapse:collapse;width:100%;}"
            "th,td{text-align:left;padding:4px 12px;} tr:hover{background:#f0f0f0;}"
            "a{text-decoration:none;color:#00e;}</style></head>"
            "<body><h1>Index of " + requestPath + "</h1><hr>"
            "<table><tr><th>Name</th><th>Size</th><th>Last Modified</th></tr>";

        // Parent directory link
        if (requestPath != "/")
            body += "<tr><td><a href=\"../\">../</a></td><td>-</td><td>-</td></tr>";

        DIR* dir = opendir(fsPath.c_str());
        if (dir) {
            struct dirent* entry;
            while ((entry = readdir(dir)) != NULL) {
                std::string name = entry->d_name;
                if (name == "." || name == "..")
                    continue;

                std::string fullPath = fsPath + "/" + name;
                struct stat st;
                std::string sizeStr = "-";
                std::string timeStr = "-";

                if (stat(fullPath.c_str(), &st) == 0) {
                    if (S_ISDIR(st.st_mode)) {
                        name += "/";
                    } else {
                        // Format size
                        std::ostringstream oss;
                        if (st.st_size < 1024)
                            oss << st.st_size << "B";
                        else if (st.st_size < 1024 * 1024)
                            oss << st.st_size / 1024 << "K";
                        else
                            oss << st.st_size / (1024 * 1024) << "M";
                        sizeStr = oss.str();
                    }
                    // Format time
                    char timeBuf[32];
                    struct tm* tm_info = localtime(&st.st_mtime);
                    strftime(timeBuf, sizeof(timeBuf), "%Y-%m-%d %H:%M", tm_info);
                    timeStr = timeBuf;
                }
                body += "<tr><td><a href=\"" + name + "\">" + name + "</a></td>"
                        "<td>" + sizeStr + "</td>"
                        "<td>" + timeStr + "</td></tr>";
            }
            closedir(dir);
        }
        body += "</table><hr><p>webserv/1.0</p></body></html>";
        return Response(200, body, "text/html");
    }

    // 3. No index, no autoindex → 403
    return _errorResponse(403, _server);
}

// ---------------------------------------------------------------------------
// _handleStaticFile — binary-safe read + MIME detection
// ---------------------------------------------------------------------------
Response Router::_handleStaticFile(const Request& req, const Location& loc) const {
    std::string fsPath = _buildFilesystemPath(req.getScriptPath(), loc);
    std::ifstream file(fsPath.c_str(), std::ios::binary);
    if (!file)
        return _errorResponse(404, _server);

    std::string body((std::istreambuf_iterator<char>(file)),
                      std::istreambuf_iterator<char>());
    return Response(200, body, _getMimeType(fsPath));
}

// ---------------------------------------------------------------------------
// _handleRedirect — use code from Location config
// ---------------------------------------------------------------------------
Response Router::_handleRedirect(const Location& loc) const {
    Response res(loc.getRedirectCode(), "", "text/html");
    res.setHeader("Location", loc.getRedirectUrl());
    return res;
}

// ---------------------------------------------------------------------------
// _errorResponse — simple HTML error page
// ---------------------------------------------------------------------------
Response Router::_errorResponse(int code, const Server& srv) const {
    // Check for custom error page in server config
    std::string customPath = srv.getErrorPage(code);
    if (!customPath.empty()) {
        std::ifstream file(customPath.c_str(), std::ios::binary);
        if (file) {
            std::string body((std::istreambuf_iterator<char>(file)),
                              std::istreambuf_iterator<char>());
            return Response(code, body, "text/html");
        }
    }
    // Default error page
    std::ostringstream body;
    body << "<!DOCTYPE html><html><head><title>" << code << "</title></head>"
         << "<body><h1>" << code << "</h1><hr><p>webserv/1.0</p></body></html>";
    return Response(code, body.str(), "text/html");
}

// ---------------------------------------------------------------------------
// _isMethodAllowed — empty list means all allowed
// ---------------------------------------------------------------------------
bool Router::_isMethodAllowed(const std::string& method, const Location& loc) const {
    const std::vector<std::string>& allowed = loc.getAllowedMethods();
    if (allowed.empty())
        return true;
    return std::find(allowed.begin(), allowed.end(), method) != allowed.end();
}

// ---------------------------------------------------------------------------
// _getMimeType — map file extension to MIME type
// ---------------------------------------------------------------------------
std::string Router::_getMimeType(const std::string& path) const {
    size_t dotPos = path.find_last_of('.');
    if (dotPos == std::string::npos)
        return "application/octet-stream";
    std::string ext = path.substr(dotPos);
    if (ext == ".html" || ext == ".htm") return "text/html";
    if (ext == ".css")                   return "text/css";
    if (ext == ".js")                    return "application/javascript";
    if (ext == ".json")                  return "application/json";
    if (ext == ".xml")                   return "application/xml";
    if (ext == ".txt")                   return "text/plain";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".png")                   return "image/png";
    if (ext == ".gif")                   return "image/gif";
    if (ext == ".ico")                   return "image/x-icon";
    if (ext == ".svg")                   return "image/svg+xml";
    if (ext == ".pdf")                   return "application/pdf";
    if (ext == ".zip")                   return "application/zip";
    if (ext == ".mp4")                   return "video/mp4";
    if (ext == ".mp3")                   return "audio/mpeg";
    return "application/octet-stream";
}

