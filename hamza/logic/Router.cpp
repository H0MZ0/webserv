#include "../include/CGI.hpp"
#include "../include/Server.hpp"
#include "../include/Location.hpp"
#include "../include/Router.hpp"
#include <unistd.h>   // access()
#include <cstdlib>    // atoi()
#include <sys/stat.h> // stat()

// Declared in StaticFile.cpp
extern Response serveStaticFile(const Request& req, const Server& srv, const Location& loc);
// Declared in Upload.cpp
extern Response handleUpload(const Request& req, const Location& loc);
// Declared in ErrorResponse.cpp
extern Response buildErrorResponse(int code, const std::string& text, const Server& srv);

// ─────────────────────────────────────────────────────────────
// Helper: extract file extension from a path
// "/cgi-bin/hello.py" → ".py"
// ─────────────────────────────────────────────────────────────
static std::string getExtension(const std::string& path) {
    size_t dot = path.rfind('.');
    if (dot == std::string::npos) return "";
    return path.substr(dot);   // includes the dot: ".py"
}

// ─────────────────────────────────────────────────────────────
// Main CGI handler — called from handleRequest() when CGI detected
// Returns a fully built Response ready to send to the client
// ─────────────────────────────────────────────────────────────
Response Router::runCGI(const Request& req, const Server& srv, const Location& loc)
{
    // ── Step 1: Build the full filesystem path to the script ──
    // loc.getRoot() = "/var/www"
    // req.getScriptPath() = "/cgi-bin/hello.py"
    // result: "/var/www/cgi-bin/hello.py"
    std::string scriptPath = loc.getRoot() + req.getScriptPath();

    // ── Step 2: Find which interpreter handles this extension ──
    // loc has a map: ".py" → "/usr/bin/python3"
    // added in config parsing: location.addCgiExtension(".py", "/usr/bin/python3")
    std::string ext         = getExtension(scriptPath);
    std::string interpreter = loc.getCgiInterpreter(ext);

    if (interpreter.empty())
        return Response(500, "No interpreter configured for: " + ext, "text/plain");

    // ── Step 3: Check the script file actually exists and is readable ──
    // For interpreted scripts (.py, .php, .pl) the interpreter is the executable;
    // the script only needs to exist and be readable — not have the execute bit.
    // Only check X_OK for scripts without a known interpreter extension.
    if (access(scriptPath.c_str(), F_OK) != 0)
        return Response(404, "CGI script not found: " + scriptPath, "text/plain");
    if (access(scriptPath.c_str(), R_OK) != 0)
        return Response(403, "CGI script not readable: " + scriptPath, "text/plain");

    // ── Step 4: Configure the CGI object ──
    CGI cgi;
    cgi.setScriptPath(scriptPath);           // "/var/www/cgi-bin/hello.py"
    cgi.setInterpreter(interpreter);         // "/usr/bin/python3"
    cgi.setRequestBody(req.getBody());       // POST data (empty string for GET)
    cgi.setTimeout(30);                      // kill script after 30 seconds

    // Fills all env vars: REQUEST_METHOD, QUERY_STRING, CONTENT_TYPE, etc.
    cgi.buildEnvironment(req, srv, loc);

    // ── Step 5: Run the script ──
    try {
        if (!cgi.execute())
            return Response(502, "CGI script exited with error", "text/plain");
    }
    catch (std::exception& e) {
        return Response(500, std::string("CGI error: ") + e.what(), "text/plain");
    }

    // ── Step 6: Build the HTTP Response from CGI output ──
    Response resp;

    // CGI scripts can output a "Status: 302 /redirect" header
    // to control the HTTP status code
    std::map<std::string, std::string> cgiHeaders = cgi.getHeaders();
    if (cgiHeaders.count("Status")) {
        int code = std::atoi(cgiHeaders["Status"].c_str());
        resp.setStatus(code, "");       // "" → looks up reason phrase automatically
        cgiHeaders.erase("Status");     // don't forward "Status" as an HTTP header
    } else {
        resp.setStatus(200, "");
    }

    // Copy all remaining CGI headers to the HTTP response
    // This includes: Content-Type, Set-Cookie, Location, Cache-Control, etc.
    for (std::map<std::string,std::string>::iterator it = cgiHeaders.begin();
         it != cgiHeaders.end(); ++it)
        resp.addHeader(it->first, it->second);

    // FIX: ensure Content-Type is always present (required by HTTP/1.1)
    // CGI scripts often output it themselves; add a safe default if they don't.
    if (cgiHeaders.find("Content-Type") == cgiHeaders.end())
        resp.addHeader("Content-Type", "text/html");

    // Set body — this also auto-sets Content-Length
    resp.setBody(cgi.getOutput());

    return resp;
}

// ─────────────────────────────────────────────────────────────
// Entry point — called by Client/Poller with a parsed request
// Returns the response to send back over the socket
// ─────────────────────────────────────────────────────────────
Response Router::handleRequest(const Request& req, const Server& srv)
{
    // 1. Find the best matching Location block for this URI
    Location loc = srv.getMatchingLocation(req.getUri());

    // FIX: return 400 for requests that failed to parse
    if (req.getMethod() == "BAD")
        return buildErrorResponse(400, "Bad Request", srv);

    // 2. Check method is allowed
    // FIX: HEAD is always valid where GET is — add it automatically
    std::vector<std::string> methods = loc.getAllowedMethods();
    bool headImplied = false;
    for (size_t i = 0; i < methods.size(); i++)
        if (methods[i] == "GET") { headImplied = true; break; }
    bool allowed = false;
    for (size_t i = 0; i < methods.size(); i++)
        if (methods[i] == req.getMethod()) { allowed = true; break; }
    if (!allowed && !(req.getMethod() == "HEAD" && headImplied))
        return buildErrorResponse(405, "Method Not Allowed", srv);

    // 2b. FIX: enforce client_max_body_size — return 413 if body is too large
    size_t maxBody = loc.getClientMaxBodySize();
    if (maxBody == 0) maxBody = srv.getClientMaxBodySize();
    if (req.getBody().size() > maxBody)
        return buildErrorResponse(413, "Request Entity Too Large", srv);

    // 3. Check for redirect
    if (loc.getRedirectCode() != 0) {
        Response resp;
        resp.setStatus(loc.getRedirectCode(), "");
        resp.setHeader("Location", loc.getRedirect());
        return resp;
    }

    // 4. Detect CGI by file extension
    std::string ext = getExtension(req.getScriptPath());
    if (!loc.getCgiInterpreter(ext).empty())
        return runCGI(req, srv, loc);       // ← the function above

    // 5. POST to an upload-enabled location
    if (req.getMethod() == "POST" && loc.isUploadEnabled())
        return handleUpload(req, loc);

    // 6. Static file / directory / autoindex
    return serveStaticFile(req, srv, loc);
}
